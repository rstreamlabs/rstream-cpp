// See LICENSE file in the project root for license information.

#pragma once

#include <mutex>
#include <stop_token>

#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/http.hpp>

#include <rstream/io/stream.hpp>

#include "../inventory.hpp"

namespace rstream::io_rstrm::detail {

struct inventory_owner {
  explicit inventory_owner(inventory_options options);
  inventory_options m_options;
  bool m_certificate;
  std::stop_source m_stop;
  std::mutex m_mutex;
  std::optional<io::address> m_cached;
  std::chrono::steady_clock::time_point m_expiry{};
};

class inventory_http : public std::enable_shared_from_this<inventory_http> {
 public:
  static std::shared_ptr<inventory_http> make(boost::asio::any_io_executor executor, std::stop_token owner, std::stop_token cursor = {});
  void cancel();
  void arm(std::chrono::seconds duration);
  void disarm();
  boost::asio::awaitable<void> open(io::address target, std::string path, std::optional<std::string> token, bool events, std::optional<std::string> json_body = {});
  boost::asio::awaitable<std::string> chunk();
  boost::asio::awaitable<nlohmann::json> json(std::size_t limit);
  std::string header(boost::beast::http::field name) const;

 private:
  explicit inventory_http(const boost::asio::any_io_executor& executor);
  void check() const;
  io::stream::resolver m_resolver;
  io::stream::socket m_socket;
  boost::asio::steady_timer m_timer;
  boost::beast::flat_buffer m_buffer;
  boost::beast::http::response_parser<boost::beast::http::buffer_body> m_parser;
  boost::system::error_code m_read_error;
  bool m_cancelled    = false;
  bool m_timed_out    = false;
  using stop_callback = std::stop_callback<std::function<void()>>;
  std::optional<stop_callback> m_stop_owner;
  std::optional<stop_callback> m_stop_cursor;
};

boost::asio::awaitable<io::address> inventory_target(std::shared_ptr<inventory_owner> owner, std::stop_token cursor = {});
std::string inventory_path(std::string_view path, const nlohmann::json& params);
bool inventory_retry(const boost::system::error_code& error);

}  // namespace rstream::io_rstrm::detail
