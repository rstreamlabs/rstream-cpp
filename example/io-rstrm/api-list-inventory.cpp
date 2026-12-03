// See LICENSE file in the project root for license information.

#include <iostream>

#include <boost/asio/io_context.hpp>

#include <rstream/io-rstrm/inventory.hpp>

namespace rstrm = rstream::io_rstrm;

int main()
{
  try {
    boost::asio::io_context io;
    rstrm::inventory_client client(io.get_executor());
    rstrm::client_filter clients;
    clients.m_status = rstrm::inventory_status::online;
    rstrm::tunnel_filter tunnels;
    tunnels.m_status = rstrm::inventory_status::online;
    std::cout << nlohmann::json{{"clients", client.list_clients(clients)}, {"tunnels", client.list_tunnels(tunnels)}}.dump(2) << '\n';
  }
  catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
