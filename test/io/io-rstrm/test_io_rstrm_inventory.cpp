// See LICENSE file in the project root for license information.

#include <iostream>

#include <boost/asio.hpp>
#include <boost/asio/ssl/error.hpp>

#include <rstream/core/system.hpp>
#include <rstream/io-rstrm/detail/inventory_http.hpp>
#include <rstream/io-rstrm/error.hpp>
#include <rstream/io-rstrm/inventory.hpp>
#include <rstream/io-rstrm/turn.hpp>
#include <rstream/test/assert.hpp>

namespace asio  = boost::asio;
namespace rstrm = rstream::io_rstrm;

void check_transport_error_from_another_library()
{
  // Header-only Asio can have a separate category instance in a transport DLL.
  class transport_category final : public boost::system::error_category {
   public:
    const char* name() const noexcept override { return asio::ssl::error::get_stream_category().name(); }
    std::string message(int value) const override { return asio::ssl::error::get_stream_category().message(value); }
  };
  const transport_category library_category;
  assert(rstrm::detail::inventory_retry({asio::ssl::error::stream_truncated, library_category}));
  assert(!rstrm::detail::inventory_retry({99, library_category}));
  assert(!rstrm::detail::inventory_retry(rstrm::error::make_error_code(rstrm::error::code::protocol_error)));
}

asio::awaitable<void> exercise(rstrm::inventory_client& client)
{
  rstrm::tunnel_filter filter;
  filter.m_status = rstrm::inventory_status::online;
  filter.m_name   = "reconnect";
  auto snapshot   = client.watch({{}, filter});
  auto initial    = co_await snapshot.async_next(asio::use_awaitable);
  assert(!initial.m_stale && initial.m_clients.empty() && initial.m_tunnels.size() == 2);
  assert(!initial.m_tunnels[0].m_id && !initial.m_tunnels[1].m_id);
  auto stale = co_await snapshot.async_next(asio::use_awaitable);
  assert(stale.m_stale && stale.m_tunnels.size() == 2);
  auto replacement = co_await snapshot.async_next(asio::use_awaitable);
  assert(!replacement.m_stale && replacement.m_tunnels.size() == 1 && replacement.m_tunnels[0].m_id == "new");
  auto changed = co_await snapshot.async_next(asio::use_awaitable);
  assert(changed.m_tunnels.size() == 2 && changed.m_tunnels[1].m_id == "upsert");
  auto duplicate = co_await snapshot.async_next(asio::use_awaitable);
  assert(duplicate.m_tunnels.size() == 2 && duplicate.m_tunnels[1].m_name == "changed");
  auto deleted = co_await snapshot.async_next(asio::use_awaitable);
  assert(deleted.m_tunnels.size() == 1 && deleted.m_tunnels[0].m_id == "upsert");
  snapshot.close();
  filter.m_name = "policy";
  auto denied   = client.watch({{}, filter});
  boost::system::error_code ec;
  (void)co_await denied.async_next(asio::redirect_error(asio::use_awaitable, ec));
  assert(ec.value() == 403 && std::string(ec.category().name()) == "rstream.engine.http");
  filter.m_name = "bad";
  auto invalid  = client.watch({{}, filter});
  (void)co_await invalid.async_next(asio::redirect_error(asio::use_awaitable, ec));
  assert(ec == rstrm::error::code::protocol_error);
  filter.m_name = "events";
  auto events   = client.events({{}, filter});
  auto first    = co_await events.async_next(asio::use_awaitable);
  assert(std::holds_alternative<rstrm::inventory_initial>(first.m_value));
  auto next = co_await events.async_next(asio::use_awaitable);
  assert(std::get<rstrm::inventory_row_change<rstrm::listed_tunnel>>(next.m_value).m_row.m_id == "event");
  events.close();
  filter.m_name    = "idle";
  auto interrupted = client.watch({{}, filter});
  (void)co_await interrupted.async_next(asio::use_awaitable);
  auto executor = co_await asio::this_coro::executor;
  asio::cancellation_signal signal;
  asio::steady_timer trigger(executor, std::chrono::milliseconds(25));
  trigger.async_wait([&](boost::system::error_code e) { if (!e) signal.emit(asio::cancellation_type::terminal); });
  auto started = std::chrono::steady_clock::now();
  (void)co_await interrupted.async_next(asio::bind_cancellation_slot(signal.slot(), asio::redirect_error(asio::use_awaitable, ec)));
  assert(ec == asio::error::operation_aborted);
  assert(std::chrono::steady_clock::now() - started < std::chrono::seconds(3));
  interrupted.close();
  auto pending = client.watch({{}, filter});
  (void)co_await pending.async_next(asio::use_awaitable);
  auto pending_done = std::make_shared<bool>(false);
  pending.async_next([pending_done](boost::system::error_code error, rstrm::inventory_snapshot) {
    assert(error == asio::error::operation_aborted);
    *pending_done = true;
  });
  (void)co_await pending.async_next(asio::redirect_error(asio::use_awaitable, ec));
  assert(ec == rstrm::error::code::operation_in_progress);
  client.close();
  while (!*pending_done) co_await asio::post(executor, asio::use_awaitable);
}

int main()
{
  try {
    check_transport_error_from_another_library();
    asio::io_context ctx;
    rstrm::inventory_client client(ctx.get_executor());
    rstrm::turn_client turn(client);
    try {
      turn.create_credentials(std::chrono::seconds(19), rstrm::turn_mode::local);
      assert(false);
    }
    catch (const boost::system::system_error& error) {
      assert(error.code() == rstrm::error::code::invalid_configuration);
    }
    auto issued = turn.create_credentials(std::chrono::seconds(19));
    assert(issued.m_username == "issued" && issued.m_urls.size() == 1 && issued.m_lifetime == std::chrono::seconds(19));
    auto asynchronous = turn.async_create_credentials(std::chrono::seconds(19), asio::use_future);
    ctx.run();
    ctx.restart();
    assert(asynchronous.get().m_credential == "proof");
    auto remote = turn.async_create_credentials(std::chrono::seconds(19), rstrm::turn_mode::engine, asio::use_future);
    ctx.run();
    ctx.restart();
    assert(remote.get().m_username == "issued");
    if (auto pat = rstream::core::get_environment_variable("RSTREAM_TEST_LOCAL_PAT")) {
      auto options               = rstrm::turn_client_options::from_config();
      options.m_engine.m_token   = pat;
      options.m_project_endpoint = "localhost";
      options.m_relay            = rstrm::turn_relay{"turn.example.test", "realm.example.test"};
      for (const auto* key : {"RSTREAM_TEST_DENIED_PAT", "RSTREAM_TEST_MISPLACED_PAT", "RSTREAM_TEST_STRING_PAT"}) {
        auto invalid             = options;
        invalid.m_engine.m_token = rstream::core::get_environment_variable(key);
        rstrm::turn_client denied(ctx.get_executor(), std::move(invalid));
        try {
          denied.create_credentials(std::chrono::seconds(60), rstrm::turn_mode::local);
          assert(false);
        }
        catch (const boost::system::system_error& error) {
          assert(error.code() == rstrm::error::code::invalid_configuration);
        }
      }
      rstrm::turn_client local(ctx.get_executor(), std::move(options));
      auto derived = local.create_credentials(std::chrono::seconds(600));
      assert(local.create_credentials(std::chrono::seconds(600), rstrm::turn_mode::local).m_credential == derived.m_credential);
      assert(derived.m_username == rstream::core::get_environment_variable("RSTREAM_TEST_TURN_USERNAME"));
      assert(derived.m_credential == rstream::core::get_environment_variable("RSTREAM_TEST_TURN_PROOF"));
      assert(derived.m_urls.size() == 4 && derived.m_urls[0] == "turn:turn.example.test:3478?transport=udp");
    }
    rstrm::client_filter clients;
    clients.m_labels = rstrm::inventory_label_filter{{"visible", std::nullopt}};
    auto rows        = client.list_clients(clients, 1);
    assert(rows.size() == 1 && !rows[0].m_id && rows[0].m_agent == "fixture");
    rstrm::tunnel_filter tunnels;
    tunnels.m_publish = false;
    auto result       = client.async_list_tunnels(tunnels, 1, asio::use_future);
    ctx.run();
    ctx.restart();
    auto listed = result.get();
    assert(listed.size() == 1 && listed[0].m_publish == false && !listed[0].m_id);
    auto run = asio::co_spawn(ctx, exercise(client), asio::use_future);
    ctx.run();
    run.get();
  }
  catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
