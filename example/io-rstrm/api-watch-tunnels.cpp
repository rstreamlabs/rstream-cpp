// See LICENSE file in the project root for license information.

#include <iostream>

#include <boost/asio.hpp>

#include <rstream/io-rstrm/inventory.hpp>

namespace asio  = boost::asio;
namespace rstrm = rstream::io_rstrm;

asio::awaitable<void> follow(rstrm::inventory_client& client)
{
  rstrm::tunnel_filter tunnels;
  tunnels.m_status = rstrm::inventory_status::online;
  auto watch       = client.watch({{}, tunnels});
  for (;;) {
    auto snapshot = co_await watch.async_next(asio::use_awaitable);
    std::cout << nlohmann::json{{"stale", snapshot.m_stale}, {"tunnels", snapshot.m_tunnels}}.dump() << std::endl;
  }
}

int main()
{
  try {
    asio::io_context io;
    rstrm::inventory_client client(io.get_executor());
    asio::signal_set signals(io, SIGINT, SIGTERM);
    signals.async_wait([&](boost::system::error_code ec, int) { if (!ec) client.close(); });
    std::exception_ptr failure;
    asio::co_spawn(io, follow(client), [&](std::exception_ptr error) { failure = error; signals.cancel(); });
    io.run();
    if (failure) std::rethrow_exception(failure);
  }
  catch (const boost::system::system_error& error) {
    if (error.code() == asio::error::operation_aborted) return 0;
    std::cerr << error.what() << '\n';
    return 1;
  }
  catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
