// See LICENSE file in the project root for license information.

#include "inventory.hpp"

#include <random>

#include <boost/asio/io_context.hpp>
#include <boost/asio/strand.hpp>
#include <boost/asio/use_future.hpp>

#include "detail/inventory_http.hpp"
#include "detail/inventory_wire.hpp"
#include "error.hpp"

namespace rstream::io_rstrm {
namespace asio = boost::asio;
using boost::system::system_error;
using namespace std::chrono_literals;

namespace detail {

struct inventory_cursor {
  inventory_cursor(std::shared_ptr<inventory_owner> owner, inventory_filter filter)
      : m_owner(std::move(owner)),
        m_filter(std::move(filter))
  {
  }
  std::shared_ptr<inventory_owner> m_owner;
  inventory_filter m_filter;
  std::stop_source m_stop;
  std::shared_ptr<inventory_http> m_io;
  std::string m_buffer;
  inventory_snapshot m_snapshot;
  std::chrono::milliseconds m_backoff{250};
  std::chrono::steady_clock::time_point m_opened{};
  bool m_reading = false;
  bool m_ready   = false;
  bool m_retry   = false;

  void check() const
  {
    if (m_owner->m_stop.stop_requested() || m_stop.stop_requested()) throw system_error(asio::error::operation_aborted);
  }

  asio::awaitable<void> connect()
  {
    check();
    const auto executor = co_await asio::this_coro::executor;
    auto target         = co_await inventory_target(m_owner, m_stop.get_token());
    m_io                = inventory_http::make(executor, m_owner->m_stop.get_token(), m_stop.get_token());
    m_opened            = std::chrono::steady_clock::now();
    m_io->arm(15s);
    co_await m_io->open(std::move(target), inventory_path("/api/sse", inventory_params(m_filter)), m_owner->m_options.m_token, true);
    m_io->disarm();
  }

  asio::awaitable<std::optional<inventory_event>> read_frame()
  {
    constexpr std::size_t limit = 1024 * 1024;
    std::string data;
    std::size_t frame_size = 0;
    for (;;) {
      const auto newline = m_buffer.find('\n');
      if (newline == std::string::npos) {
        if (m_buffer.size() + frame_size > limit) throw system_error(error::code::protocol_error);
        auto timeout = 75s;
        if (!m_ready) {
          const auto remaining = m_opened + 15s - std::chrono::steady_clock::now();
          if (remaining <= std::chrono::steady_clock::duration::zero()) throw system_error(asio::error::timed_out);
          timeout = std::chrono::ceil<std::chrono::seconds>(remaining);
        }
        m_io->arm(timeout);
        auto block = co_await m_io->chunk();
        m_io->disarm();
        if (block.empty()) throw system_error(asio::error::eof);
        m_buffer += block;
        continue;
      }
      frame_size += newline + 1;
      if (frame_size > limit) throw system_error(error::code::protocol_error);
      auto line = m_buffer.substr(0, newline);
      m_buffer.erase(0, newline + 1);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.empty()) {
        if (data.empty()) co_return std::nullopt;
        co_return inventory_message(nlohmann::json::parse(data), m_filter);
      }
      if (line.starts_with("data:")) {
        if (!data.empty()) data += '\n';
        data.append(line, line.size() > 5 && line[5] == ' ' ? 6 : 5);
      }
    }
  }

  asio::awaitable<inventory_event> read()
  {
    check();
    if (!m_io) co_await connect();
    for (;;) {
      auto event = co_await read_frame();
      if (!event) continue;
      if (std::holds_alternative<inventory_initial>(event->m_value))
        m_ready = true;
      else if (!m_ready)
        throw system_error(error::code::protocol_error);
      co_return std::move(*event);
    }
  }

  asio::awaitable<void> wait_retry()
  {
    const auto executor = co_await asio::this_coro::executor;
    auto timer          = std::make_shared<asio::steady_timer>(executor);
    auto stop           = [weak = std::weak_ptr(timer), executor] { asio::dispatch(executor, [weak] { if (auto t = weak.lock()) t->cancel(); }); };
    std::stop_callback stop_owner(m_owner->m_stop.get_token(), stop);
    std::stop_callback stop_watch(m_stop.get_token(), stop);
    check();
    std::uniform_int_distribution<long> jitter(0, static_cast<long>(m_backoff.count() / 2));
    static thread_local std::mt19937 random{std::random_device{}()};
    timer->expires_after(3 * m_backoff / 4 + std::chrono::milliseconds(jitter(random)));
    m_backoff = std::min(m_backoff * 2, 10000ms);
    co_await timer->async_wait(asio::use_awaitable);
    check();
    m_retry = false;
  }
};

struct reading_guard {
  explicit reading_guard(inventory_cursor& cursor)
      : m_cursor(cursor)
  {
    if (m_cursor.m_reading) throw system_error(error::code::operation_in_progress);
    m_cursor.m_reading = true;
  }
  ~reading_guard() { m_cursor.m_reading = false; }
  inventory_cursor& m_cursor;
};

static asio::awaitable<nlohmann::json> list(std::shared_ptr<inventory_owner> owner, std::string path)
{
  const auto executor = co_await asio::this_coro::executor;
  auto target         = co_await inventory_target(owner);
  auto io             = inventory_http::make(executor, owner->m_stop.get_token());
  io->arm(15s);
  co_await io->open(std::move(target), std::move(path), owner->m_options.m_token, false);
  co_return co_await io->json(16 * 1024 * 1024);
}

template <typename Result>
Result blocking(asio::awaitable<Result> operation)
{
  asio::io_context ctx;
  auto result = asio::co_spawn(ctx, std::move(operation), asio::use_future);
  ctx.run();
  return result.get();
}
}  // namespace detail

inventory_options inventory_options::from_config(const config& settings)
{
  auto address = io::make_address(get_rstream_engine_address(settings.m_config_path).value());
  auto token   = get_rstream_token(settings, address).value();
  return {std::move(address), token ? std::optional(*token) : std::nullopt, {}};
}

inventory_client::inventory_client(asio::any_io_executor executor, inventory_options options)
    : m_executor(asio::make_strand(std::move(executor))),
      m_owner(std::make_shared<detail::inventory_owner>(std::move(options)))
{
}
inventory_client::~inventory_client() { close(); }
void inventory_client::close() noexcept
{
  if (m_owner) m_owner->m_stop.request_stop();
}

asio::awaitable<std::vector<listed_client>> inventory_client::read_clients(std::shared_ptr<detail::inventory_owner> owner, client_filter filter, std::optional<unsigned> limit)
{
  co_return detail::inventory_clients(co_await detail::list(std::move(owner), detail::inventory_path("/api/clients", detail::inventory_params(filter, limit))));
}
asio::awaitable<std::vector<listed_tunnel>> inventory_client::read_tunnels(std::shared_ptr<detail::inventory_owner> owner, tunnel_filter filter, std::optional<unsigned> limit)
{
  co_return detail::inventory_tunnels(co_await detail::list(std::move(owner), detail::inventory_path("/api/tunnels", detail::inventory_params(filter, limit))));
}
std::vector<listed_client> inventory_client::list_clients(client_filter filter, std::optional<unsigned> limit) const { return detail::blocking(read_clients(m_owner, std::move(filter), limit)); }
std::vector<listed_tunnel> inventory_client::list_tunnels(tunnel_filter filter, std::optional<unsigned> limit) const { return detail::blocking(read_tunnels(m_owner, std::move(filter), limit)); }

inventory_events::inventory_events(asio::any_io_executor executor, std::shared_ptr<detail::inventory_cursor> cursor)
    : m_executor(std::move(executor)),
      m_cursor(std::move(cursor))
{
}
inventory_watch::inventory_watch(asio::any_io_executor executor, std::shared_ptr<detail::inventory_cursor> cursor)
    : m_executor(std::move(executor)),
      m_cursor(std::move(cursor))
{
}
inventory_events inventory_client::events(inventory_filter filter) const { return {m_executor, std::make_shared<detail::inventory_cursor>(m_owner, std::move(filter))}; }
inventory_watch inventory_client::watch(inventory_filter filter) const { return {m_executor, std::make_shared<detail::inventory_cursor>(m_owner, std::move(filter))}; }
void inventory_events::close() noexcept
{
  if (m_cursor) m_cursor->m_stop.request_stop();
}
void inventory_watch::close() noexcept
{
  if (m_cursor) m_cursor->m_stop.request_stop();
}
inventory_events::~inventory_events() { close(); }
inventory_watch::~inventory_watch() { close(); }

asio::awaitable<inventory_event> inventory_events::next_event(std::shared_ptr<detail::inventory_cursor> cursor)
{
  detail::reading_guard reading(*cursor);
  try {
    co_return co_await cursor->read();
  }
  catch (...) {
    cursor->m_stop.request_stop();
    throw;
  }
}

asio::awaitable<inventory_snapshot> inventory_watch::next_snapshot(std::shared_ptr<detail::inventory_cursor> cursor)
{
  detail::reading_guard reading(*cursor);
  for (;;) {
    cursor->check();
    if (cursor->m_retry) co_await cursor->wait_retry();
    try {
      auto event = co_await cursor->read();
      detail::apply_inventory_event(cursor->m_snapshot, cursor->m_ready, std::move(event));
      co_return cursor->m_snapshot;
    }
    catch (...) {
      auto failure = std::current_exception();
      cursor->m_io.reset();
      cursor->m_buffer.clear();
      cursor->check();
      if (!detail::inventory_retry(detail::inventory_error(failure))) {
        cursor->m_stop.request_stop();
        std::rethrow_exception(failure);
      }
      if (!cursor->m_ready && cursor->m_owner->m_certificate) {
        std::scoped_lock lock(cursor->m_owner->m_mutex);
        cursor->m_owner->m_cached.reset();
      }
      if (cursor->m_ready && std::chrono::steady_clock::now() - cursor->m_opened > 30s) cursor->m_backoff = 250ms;
      cursor->m_retry = true;
      if (cursor->m_ready) {
        cursor->m_ready            = false;
        cursor->m_snapshot.m_stale = true;
        co_return cursor->m_snapshot;
      }
    }
  }
}

}  // namespace rstream::io_rstrm
