// See LICENSE file in the project root for license information.

#include "turn.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

#include <boost/asio/io_context.hpp>
#include <boost/asio/strand.hpp>
#include <boost/asio/use_future.hpp>

#include <openssl/evp.h>
#include <openssl/hmac.h>

#include "detail/inventory_http.hpp"
#include "error.hpp"

namespace rstream::io_rstrm {
namespace asio = boost::asio;
using boost::system::system_error;
using namespace std::chrono_literals;

namespace {
void require(bool valid)
{
  if (!valid) throw system_error(error::code::invalid_configuration);
}
bool reference(std::string_view value)
{
  return !value.empty() && value.size() <= 128 && value != "-" && std::all_of(value.begin(), value.end(), [](unsigned char c) { return c < 128 && (std::isalnum(c) || c == '.' || c == '_' || c == '-'); });
}
std::string domain(std::string value)
{
  require(!value.empty() && value.size() <= 253);
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  std::size_t start = 0;
  while (start < value.size()) {
    const auto dot   = value.find('.', start);
    const auto label = std::string_view(value).substr(start, dot == std::string::npos ? dot : dot - start);
    require(!label.empty() && label.size() <= 63 && label.front() != '-' && label.back() != '-' && std::all_of(label.begin(), label.end(), [](unsigned char c) { return c < 128 && (std::isalnum(c) || c == '-'); }));
    if (dot == std::string::npos) break;
    start = dot + 1;
    require(start < value.size());
  }
  return value;
}
nlohmann::json decode_segment(std::string payload)
{
  std::replace(payload.begin(), payload.end(), '-', '+');
  std::replace(payload.begin(), payload.end(), '_', '/');
  if (payload.empty() || payload.size() % 4 == 1) return {};
  const auto padding = (4 - payload.size() % 4) % 4;
  payload.append(padding, '=');
  std::vector<unsigned char> decoded(payload.size());
  const auto count = EVP_DecodeBlock(decoded.data(), reinterpret_cast<const unsigned char*>(payload.data()), static_cast<int>(payload.size()));
  if (count < static_cast<int>(padding)) return {};
  return nlohmann::json::parse(decoded.begin(), decoded.begin() + count - static_cast<int>(padding), nullptr, false);
}
nlohmann::json claims(const std::string& token)
{
  const auto first = token.find('.');
  if (first == std::string::npos) return {};
  const auto end = token.find('.', first + 1);
  if (end == std::string::npos || token.find('.', end + 1) != std::string::npos || end - first > 32769) return {};
  return decode_segment(token.substr(first + 1, end - first - 1));
}
using digest = std::array<unsigned char, 32>;
digest mac(const void* key, int key_length, const unsigned char* input, std::size_t length)
{
  digest result{};
  unsigned int size{};
  if (!HMAC(EVP_sha256(), key, key_length, input, length, result.data(), &size) || size != result.size()) throw system_error(error::code::invalid_configuration);
  return result;
}
std::optional<turn_credentials> local(const std::string& token, const std::string& project, const turn_relay& relay, std::chrono::seconds ttl, std::int64_t now)
{
  const auto doc = claims(token);
  if (!doc.is_object() || !doc.contains("type") || doc.at("type") != "pat") return {};
  if (!doc.contains("exp") || !doc.at("exp").is_number_integer()) return {};
  const auto expires = doc.at("exp").get<std::int64_t>();
  require(expires > now);
  if (doc.contains("permissions")) {
    const auto& rights = doc.at("permissions");
    if (!rights.is_null() && (!rights.is_array() || std::find(rights.begin(), rights.end(), "turn.relay.allocate") == rights.end())) return {};
  }
  else {
    const auto size = token.find('.');
    if (size > 4096) return {};
    const auto header = decode_segment(token.substr(0, size));
    if (!header.contains("rstream_turn_relay_allocate") || header.at("rstream_turn_relay_allocate") != true) return {};
  }
  std::string ref;
  for (const auto* name : {"token_endpoint", "tokendpoint"}) {
    if (doc.contains(name)) {
      require(doc.at(name).is_string());
      const auto item = doc.at(name).get<std::string>();
      require(ref.empty() || ref == item);
      ref = item;
    }
  }
  if (ref.empty()) return {};
  require(reference(ref) && reference(project));
  ttl       = std::min(ttl, std::chrono::seconds(expires - now));
  auto user = "v1:" + std::to_string(now + ttl.count()) + ":pat:" + project + ":" + ref;
  digest token_hash{};
  unsigned int length{};
  require(EVP_Digest(token.data(), token.size(), token_hash.data(), &length, EVP_sha256(), nullptr) == 1 && length == token_hash.size());
  auto prk                       = mac(relay.m_realm.data(), static_cast<int>(relay.m_realm.size()), token_hash.data(), token_hash.size());
  constexpr unsigned char info[] = "turn-pat-v1\x01";
  auto key                       = mac(prk.data(), static_cast<int>(prk.size()), info, sizeof(info) - 1);
  auto proof                     = mac(key.data(), static_cast<int>(key.size()), reinterpret_cast<const unsigned char*>(user.data()), user.size());
  std::array<unsigned char, 45> encoded{};
  const auto n = EVP_EncodeBlock(encoded.data(), proof.data(), static_cast<int>(proof.size()));
  require(n == 44);
  std::vector<std::string> urls;
  for (const auto& [scheme, port] : {std::pair{"turn", relay.m_port}, std::pair{"turns", relay.m_tls_port}})
    for (const auto* transport : {"udp", "tcp"}) urls.push_back(std::string(scheme) + ":" + relay.m_domain + ":" + std::to_string(port) + "?transport=" + transport);
  return turn_credentials{std::move(user), std::string(reinterpret_cast<const char*>(encoded.data()), static_cast<std::size_t>(n)), std::move(urls), ttl};
}
turn_credentials issued(const nlohmann::json& reply)
{
  turn_credentials value{reply.at("username").get<std::string>(), reply.at("credential").get<std::string>(), reply.at("urls").get<std::vector<std::string>>(), {}};
  if (!reply.at("ttl").is_number_integer()) throw system_error(error::code::protocol_error);
  value.m_lifetime = std::chrono::seconds(reply.at("ttl").get<std::int64_t>());
  if (value.m_username.empty() || value.m_username.size() > 512 || value.m_credential.empty() || value.m_credential.size() > 1024 || value.m_urls.empty() || value.m_urls.size() > 16 || value.m_lifetime < 1s || value.m_lifetime > 3600s) throw system_error(error::code::protocol_error);
  for (auto& raw : value.m_urls) {
    auto parsed = boost::urls::parse_uri(raw);
    if (raw.size() > 2048 || !parsed || parsed->has_authority() || parsed->encoded_path().empty() || (parsed->scheme() != "turn" && parsed->scheme() != "turns" && parsed->scheme() != "stun" && parsed->scheme() != "stuns")) throw system_error(error::code::protocol_error);
  }
  return value;
}
void normalize(std::optional<turn_relay>& relay)
{
  if (relay) {
    relay->m_domain = domain(relay->m_domain);
    relay->m_realm  = domain(relay->m_realm);
    require(relay->m_port && relay->m_tls_port);
  }
}
}  // namespace

turn_client::turn_client(asio::any_io_executor executor, turn_client_options options)
    : m_executor(asio::make_strand(std::move(executor))),
      m_owner(std::make_shared<detail::inventory_owner>(std::move(options.m_engine))),
      m_relay(std::move(options.m_relay)),
      m_project_endpoint(std::move(options.m_project_endpoint))
{
  normalize(m_relay);
}
turn_client::turn_client(const inventory_client& inventory, std::optional<turn_relay> relay, std::optional<std::string> endpoint)
    : m_executor(inventory.m_executor),
      m_owner(inventory.m_owner),
      m_relay(std::move(relay)),
      m_project_endpoint(std::move(endpoint))
{
  normalize(m_relay);
}
turn_client::~turn_client() { close(); }
void turn_client::close() noexcept
{
  m_stop.request_stop();
}

asio::awaitable<turn_credentials> turn_client::create(std::shared_ptr<detail::inventory_owner> owner, std::optional<turn_relay> relay, std::optional<std::string> project, std::stop_token stop, std::chrono::seconds ttl, turn_mode mode)
{
  if (owner->m_stop.stop_requested() || stop.stop_requested()) throw system_error(asio::error::operation_aborted);
  require(ttl >= 1s && ttl <= 3600s);
  if (project) {
    require(reference(*project));
    const auto& address = owner->m_options.m_engine;
    const auto params   = address.m_url.params();
    const auto sni      = params.find("ssl.sni");
    const auto host     = sni == params.end() ? address.host() : std::string((*sni).value);
    require(host.substr(0, host.find('.')) == *project);
  }
  if (mode != turn_mode::engine && relay && project && owner->m_options.m_token) {
    auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    if (auto result = local(*owner->m_options.m_token, *project, *relay, ttl, now)) co_return *result;
  }
  require(mode == turn_mode::automatic || mode == turn_mode::engine);
  auto executor = co_await asio::this_coro::executor;
  auto target   = co_await detail::inventory_target(owner, stop);
  auto io       = detail::inventory_http::make(executor, owner->m_stop.get_token(), stop);
  io->arm(10s);
  auto body = nlohmann::json{{"ttlSeconds", ttl.count()}}.dump();
  co_await io->open(std::move(target), "/api/turn-server/credentials", owner->m_options.m_token, false, std::move(body));
  co_return issued(co_await io->json(16384));
}
turn_credentials turn_client::create_credentials(std::chrono::seconds ttl) const
{
  return create_credentials(ttl, turn_mode::automatic);
}
turn_credentials turn_client::create_credentials(std::chrono::seconds ttl, turn_mode mode) const
{
  asio::io_context ctx;
  auto result = asio::co_spawn(ctx, create(m_owner, m_relay, m_project_endpoint, m_stop.get_token(), ttl, mode), asio::use_future);
  ctx.run();
  return result.get();
}
}  // namespace rstream::io_rstrm
