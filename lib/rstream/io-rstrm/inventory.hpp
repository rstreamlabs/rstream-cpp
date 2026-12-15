// See LICENSE file in the project root for license information.

#pragma once

#include <memory>

#include <boost/asio/async_result.hpp>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/co_spawn.hpp>

#include <rstream/core/completion_handler.hpp>

#include "inventory_types.hpp"

namespace rstream::io_rstrm {

struct inventory_options {
  io::address m_engine;
  std::optional<std::string> m_token;
  std::optional<std::string> m_mtls_api_url;
  static inventory_options from_config(const config& settings = {});
};

namespace detail {
struct inventory_owner;
struct inventory_cursor;
boost::system::error_code inventory_error(std::exception_ptr error) noexcept;

template <class Result, class Token>
auto start_inventory(boost::asio::any_io_executor executor, boost::asio::awaitable<Result> operation, Token&& token)
{
  return boost::asio::async_initiate<Token, void(boost::system::error_code, Result)>(
      [executor = std::move(executor), operation = std::move(operation)](auto&& handler) mutable {
        auto completion = core::bind_associated_handler(std::forward<decltype(handler)>(handler),
                                                        [executor](auto& handler, std::exception_ptr failure, Result result) {
                                                          core::invoke_completion_handler(executor, std::move(handler), inventory_error(failure), std::move(result));
                                                        });
        boost::asio::co_spawn(executor, std::move(operation), std::move(completion));
      },
      token);
}
}  // namespace detail

class inventory_watch {
 public:
  inventory_watch(inventory_watch&&) noexcept = default;
  ~inventory_watch();
  void close() noexcept;
  template <class Token>
  auto async_next(Token&& token)
  {
    return detail::start_inventory(m_executor, next_snapshot(m_cursor), std::forward<Token>(token));
  }

 private:
  friend class inventory_client;
  inventory_watch(boost::asio::any_io_executor executor, std::shared_ptr<detail::inventory_cursor> cursor);
  static boost::asio::awaitable<inventory_snapshot> next_snapshot(std::shared_ptr<detail::inventory_cursor> cursor);
  boost::asio::any_io_executor m_executor;
  std::shared_ptr<detail::inventory_cursor> m_cursor;
};

class inventory_events {
 public:
  inventory_events(inventory_events&&) noexcept = default;
  ~inventory_events();
  void close() noexcept;
  template <class Token>
  auto async_next(Token&& token)
  {
    return detail::start_inventory(m_executor, next_event(m_cursor), std::forward<Token>(token));
  }

 private:
  friend class inventory_client;
  inventory_events(boost::asio::any_io_executor executor, std::shared_ptr<detail::inventory_cursor> cursor);
  static boost::asio::awaitable<inventory_event> next_event(std::shared_ptr<detail::inventory_cursor> cursor);
  boost::asio::any_io_executor m_executor;
  std::shared_ptr<detail::inventory_cursor> m_cursor;
};

class inventory_client {
 public:
  explicit inventory_client(boost::asio::any_io_executor executor, inventory_options options = inventory_options::from_config());
  inventory_client(inventory_client&&) noexcept = default;
  ~inventory_client();
  void close() noexcept;

  std::vector<listed_client> list_clients(client_filter filter = {}, std::optional<unsigned> limit = {}) const;
  std::vector<listed_tunnel> list_tunnels(tunnel_filter filter = {}, std::optional<unsigned> limit = {}) const;
  template <class Token>
  auto async_list_clients(client_filter filter, std::optional<unsigned> limit, Token&& token) const
  {
    return detail::start_inventory(m_executor, read_clients(m_owner, std::move(filter), limit), std::forward<Token>(token));
  }
  template <class Token>
  auto async_list_tunnels(tunnel_filter filter, std::optional<unsigned> limit, Token&& token) const
  {
    return detail::start_inventory(m_executor, read_tunnels(m_owner, std::move(filter), limit), std::forward<Token>(token));
  }

  inventory_watch watch(inventory_filter filter = {}) const;
  inventory_events events(inventory_filter filter = {}) const;

 private:
  friend class turn_client;
  static boost::asio::awaitable<std::vector<listed_client>> read_clients(std::shared_ptr<detail::inventory_owner>, client_filter, std::optional<unsigned>);
  static boost::asio::awaitable<std::vector<listed_tunnel>> read_tunnels(std::shared_ptr<detail::inventory_owner>, tunnel_filter, std::optional<unsigned>);
  boost::asio::any_io_executor m_executor;
  std::shared_ptr<detail::inventory_owner> m_owner;
};

}  // namespace rstream::io_rstrm
