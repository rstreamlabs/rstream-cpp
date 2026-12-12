// See LICENSE file in the project root for license information.

#pragma once

#include <stop_token>

#include "inventory.hpp"

namespace rstream::io_rstrm {

enum class turn_mode { automatic,
                       local,
                       engine };

struct turn_relay {
  std::string m_domain;
  std::string m_realm;
  std::uint16_t m_port     = 3478;
  std::uint16_t m_tls_port = 5349;
};

struct turn_client_options {
  inventory_options m_engine;
  std::optional<turn_relay> m_relay;
  std::optional<std::string> m_project_endpoint;
  static turn_client_options from_config(const config& settings = {});
};

struct turn_credentials {
  std::string m_username;
  std::string m_credential;
  std::vector<std::string> m_urls;
  std::chrono::seconds m_lifetime{};
};

class turn_client {
 public:
  explicit turn_client(boost::asio::any_io_executor executor, turn_client_options options = turn_client_options::from_config());
  explicit turn_client(const inventory_client& inventory, std::optional<turn_relay> relay = {}, std::optional<std::string> project_endpoint = {});
  turn_client(turn_client&&) noexcept = default;
  ~turn_client();
  void close() noexcept;
  turn_credentials create_credentials(std::chrono::seconds lifetime = std::chrono::minutes(10)) const;

  turn_credentials create_credentials(std::chrono::seconds lifetime, turn_mode mode) const;

  template <class Token>
  auto async_create_credentials(std::chrono::seconds lifetime, Token&& token) const
  {
    return async_create_credentials(lifetime, turn_mode::automatic, std::forward<Token>(token));
  }

  template <class Token>
  auto async_create_credentials(std::chrono::seconds lifetime, turn_mode mode, Token&& token) const
  {
    return detail::start_inventory(m_executor, create(m_owner, m_relay, m_project_endpoint, m_stop.get_token(), lifetime, mode), std::forward<Token>(token));
  }

 private:
  static boost::asio::awaitable<turn_credentials> create(std::shared_ptr<detail::inventory_owner>, std::optional<turn_relay>, std::optional<std::string>, std::stop_token, std::chrono::seconds, turn_mode);
  boost::asio::any_io_executor m_executor;
  std::shared_ptr<detail::inventory_owner> m_owner;
  std::optional<turn_relay> m_relay;
  std::optional<std::string> m_project_endpoint;
  std::stop_source m_stop;
};
}  // namespace rstream::io_rstrm
