// See LICENSE file in the project root for license information.

#include "inventory_http.hpp"

#include <algorithm>
#include <array>
#include <charconv>

#include <boost/asio/redirect_error.hpp>
#include <boost/asio/ssl/error.hpp>
#include <boost/asio/use_awaitable.hpp>

#include <rstream/core/helpers/asio.hpp>
#include <rstream/io/detail/stream/async_connect.hpp>

#include "../error.hpp"

namespace rstream::io_rstrm::detail {
namespace asio = boost::asio;
namespace http = boost::beast::http;
using boost::system::error_code;
using boost::system::system_error;
using namespace std::chrono_literals;

namespace {
class http_status_category final : public boost::system::error_category {
 public:
  const char* name() const noexcept override { return "rstream.engine.http"; }
  std::string message(int status) const override { return "Engine HTTP status " + std::to_string(status); }
};
const http_status_category http_status{};

std::string peer_name(const io::address& address)
{
  const auto params = address.m_url.params();
  const auto sni    = params.find("ssl.sni");
  return sni == params.end() ? address.host() : std::string((*sni).value);
}

io::address dedicated(const io::address& source, const std::string& value)
{
  const auto parsed = boost::urls::parse_uri(value);
  const auto peer   = peer_name(source);
  if (!parsed || parsed->scheme() != "https" || parsed->has_userinfo() || parsed->has_query() || parsed->has_fragment() || parsed->encoded_path() != "/api" || parsed->host().empty() || (parsed->has_port() && !parsed->port_number())) throw system_error(error::code::invalid_endpoint);
  const auto host = parsed->host();
  if (host.substr(0, host.find('.')) != peer.substr(0, peer.find('.'))) throw system_error(error::code::invalid_endpoint);
  auto target = source;
  target.m_url.set_encoded_host(parsed->encoded_host());
  target.m_url.set_port(parsed->has_port() ? parsed->port() : "443");
  target.m_url.params().set("ssl.sni", host);
  return target;
}

std::chrono::seconds cache_age(std::string header)
{
  std::transform(header.begin(), header.end(), header.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  if (header.find("no-store") != std::string::npos || header.find("no-cache") != std::string::npos) return 0s;
  const auto pos = header.find("max-age=");
  if (pos == std::string::npos) return 3600s;
  auto start = header.data() + pos + 8;
  if (start != header.data() + header.size() && *start == '"') ++start;
  unsigned seconds{};
  const auto parsed = std::from_chars(start, header.data() + header.size(), seconds);
  return parsed.ec == std::errc{} ? std::chrono::seconds(std::min(seconds, 86400U)) : 0s;
}
}  // namespace

error_code inventory_error(std::exception_ptr failure) noexcept
{
  if (!failure) return {};
  try {
    std::rethrow_exception(failure);
  }
  catch (const system_error& error) {
    return error.code();
  }
  catch (const std::bad_alloc&) {
    return boost::system::errc::make_error_code(boost::system::errc::not_enough_memory);
  }
  catch (...) {
    return error::code::protocol_error;
  }
}

bool inventory_retry(const error_code& ec)
{
  if (ec.category() == http_status) return ec.value() == 408 || ec.value() == 429 || ec.value() == 500 || ec.value() == 502 || ec.value() == 503 || ec.value() == 504;
  static const error_code transient[] = {
      asio::error::eof, asio::error::connection_reset, asio::error::connection_refused, asio::error::connection_aborted,
      asio::error::broken_pipe, asio::error::timed_out, asio::error::network_unreachable, asio::error::host_unreachable,
      asio::error::host_not_found, asio::error::host_not_found_try_again, http::error::end_of_stream,
      http::error::partial_message, asio::ssl::error::stream_truncated};
  return std::ranges::any_of(transient, [&](const error_code& expected) { return core::helpers::matches_error(ec, expected); });
}

inventory_owner::inventory_owner(inventory_options options)
    : m_options(std::move(options))
{
  auto& url   = m_options.m_engine.m_url;
  auto params = url.params();
  if (url.scheme() != "tcp" || url.host().empty() || url.has_userinfo() || url.has_fragment() || !params.contains("ssl")) throw system_error(error::code::invalid_endpoint);
  const bool cert = params.contains("ssl.cert") || params.contains("ssl.cert_file");
  const bool key  = params.contains("ssl.key") || params.contains("ssl.key_file");
  if (cert != key || (cert && m_options.m_token) || (!cert && m_options.m_mtls_api_url)) throw system_error(error::code::authentication_conflict);
  if (!cert && (!m_options.m_token || m_options.m_token->empty() || m_options.m_token->find_first_of("\r\n") != std::string::npos)) throw system_error(error::code::invalid_configuration);
  m_certificate = cert;
  params.set("ssl.alpn_protos", "http/1.1");
  params.set("ssl.peer_verification", "true");
  if (url.port().empty()) url.set_port("443");
  if (m_options.m_mtls_api_url) (void)dedicated(m_options.m_engine, *m_options.m_mtls_api_url);
}

inventory_http::inventory_http(const asio::any_io_executor& executor)
    : m_resolver(executor),
      m_socket(executor),
      m_timer(executor),
      m_buffer(64 * 1024)
{
  m_parser.header_limit(16 * 1024);
}

std::shared_ptr<inventory_http> inventory_http::make(asio::any_io_executor executor, std::stop_token owner, std::stop_token cursor)
{
  auto self = std::shared_ptr<inventory_http>(new inventory_http(executor));
  auto stop = [weak = std::weak_ptr(self), executor] { asio::dispatch(executor, [weak] { if (auto io = weak.lock()) io->cancel(); }); };
  self->m_stop_owner.emplace(owner, stop);
  self->m_stop_cursor.emplace(cursor, stop);
  if (owner.stop_requested() || cursor.stop_requested()) self->cancel();
  return self;
}

void inventory_http::cancel()
{
  m_cancelled = true;
  m_timer.cancel();
  m_resolver.cancel();
  error_code ignored;
  m_socket.close(ignored);
}

void inventory_http::check() const
{
  if (m_timed_out) throw system_error(asio::error::timed_out);
  if (m_cancelled) throw system_error(asio::error::operation_aborted);
}

void inventory_http::arm(std::chrono::seconds duration)
{
  check();
  m_timer.expires_after(duration);
  m_timer.async_wait([weak = weak_from_this()](const error_code& ec) {
    if (!ec)
      if (auto io = weak.lock()) {
        io->m_timed_out = true;
        io->cancel();
      }
  });
}
void inventory_http::disarm() { m_timer.cancel(); }

asio::awaitable<void> inventory_http::open(io::address target, std::string path, std::optional<std::string> token, bool events, std::optional<std::string> json_body)
{
  check();
  try {
    auto endpoints = co_await m_resolver.async_resolve(target.m_url, asio::use_awaitable);
    check();
    co_await asio::async_connect(m_socket, endpoints, asio::use_awaitable);
    http::request<http::string_body> request(json_body ? http::verb::post : http::verb::get, path, 11);
    if (json_body) {
      request.set(http::field::content_type, "application/json");
      request.body() = std::move(*json_body);
      request.prepare_payload();
    }
    auto authority = peer_name(target);
    if (authority.find(':') != std::string::npos && authority.front() != '[') authority = "[" + authority + "]";
    if (target.m_url.port() != "443") authority += ":" + std::string(target.m_url.port());
    request.set(http::field::host, authority);
    request.set(http::field::accept, events ? "text/event-stream" : "application/json");
    if (token) request.set(http::field::authorization, "Bearer " + *token);
    request.keep_alive(false);
    co_await http::async_write(m_socket, request, asio::use_awaitable);
    m_parser.body_limit(events ? std::numeric_limits<std::uint64_t>::max() : 16U * 1024 * 1024);
    co_await http::async_read_header(m_socket, m_buffer, m_parser, asio::use_awaitable);
    check();
    const auto status = m_parser.get().result_int();
    if (status != 200) throw system_error(error_code(static_cast<int>(status), http_status));
    if (events) {
      auto content_type = header(http::field::content_type);
      content_type      = content_type.substr(0, content_type.find(';'));
      if (!boost::beast::iequals(content_type, "text/event-stream")) throw system_error(error::code::protocol_error);
    }
  }
  catch (...) {
    check();
    throw;
  }
}

std::string inventory_http::header(http::field name) const { return std::string(m_parser.get()[name]); }

asio::awaitable<std::string> inventory_http::chunk()
{
  check();
  if (m_read_error) throw system_error(m_read_error);
  std::array<char, 8192> block;
  while (!m_parser.is_done()) {
    auto& body = m_parser.get().body();
    body.data  = block.data();
    body.size  = block.size();
    error_code ec;
    co_await http::async_read_some(m_socket, m_buffer, m_parser, asio::redirect_error(asio::use_awaitable, ec));
    check();
    if (ec && ec != http::error::need_buffer) m_read_error = ec;
    if (body.size != block.size()) co_return std::string(block.data(), block.size() - body.size);
    if (m_read_error) throw system_error(m_read_error);
  }
  co_return std::string{};
}

asio::awaitable<nlohmann::json> inventory_http::json(std::size_t limit)
{
  std::string data;
  for (;;) {
    auto part = co_await chunk();
    if (part.empty()) break;
    if (data.size() + part.size() > limit) throw system_error(error::code::protocol_error);
    data.append(part);
  }
  co_return nlohmann::json::parse(data);
}

asio::awaitable<io::address> inventory_target(std::shared_ptr<inventory_owner> owner, std::stop_token cursor)
{
  if (owner->m_stop.stop_requested() || cursor.stop_requested()) throw system_error(asio::error::operation_aborted);
  auto source = owner->m_options.m_engine;
  if (!owner->m_certificate) co_return source;
  if (owner->m_options.m_mtls_api_url) co_return dedicated(source, *owner->m_options.m_mtls_api_url);
  {
    std::lock_guard lock(owner->m_mutex);
    if (owner->m_cached && std::chrono::steady_clock::now() < owner->m_expiry) co_return *owner->m_cached;
  }
  auto anonymous = source;
  auto params    = anonymous.m_url.params();
  for (const auto* key : {"ssl.cert", "ssl.cert_file", "ssl.cert_type", "ssl.key", "ssl.key_file", "ssl.key_type", "ssl.password"}) params.erase(key);
  auto io = inventory_http::make(co_await asio::this_coro::executor, owner->m_stop.get_token(), cursor);
  io->arm(5s);
  co_await io->open(std::move(anonymous), "/.well-known/rstream/engine", {}, false);
  auto document            = co_await io->json(16 * 1024);
  const auto name          = peer_name(source);
  const auto project       = name.substr(0, name.find('.'));
  const auto& capabilities = document.at("capabilities");
  if (!document.at("version").is_number_integer() || document.at("version") != 1 || document.at("projectEndpoint") != project || !capabilities.is_array() || capabilities.size() > 32 || std::find(capabilities.begin(), capabilities.end(), "engine-api-mtls") == capabilities.end()) throw system_error(error::code::protocol_error);
  auto target = dedicated(source, document.at("mtlsApiUrl").get<std::string>());
  auto age    = cache_age(io->header(http::field::cache_control));
  if (age.count()) {
    std::lock_guard lock(owner->m_mutex);
    owner->m_cached = target;
    owner->m_expiry = std::chrono::steady_clock::now() + age;
  }
  co_return target;
}

std::string inventory_path(std::string_view path, const nlohmann::json& params)
{
  boost::urls::url url;
  url.set_path(path);
  if (!params.empty()) url.params().set("params", params.dump());
  return std::string(url.encoded_target());
}

}  // namespace rstream::io_rstrm::detail
