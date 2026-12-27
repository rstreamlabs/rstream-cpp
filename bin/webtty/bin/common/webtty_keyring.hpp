// See LICENSE file in the project root for license information.

#pragma once

#include <algorithm>
#include <map>
#include <set>
#include <vector>

#include <boost/optional.hpp>
#include <nlohmann/json.hpp>

#include <rstream/webtty/crypto_policy.hpp>
#include <rstream/webtty/detail/key_id_less.hpp>

#include "webtty_encoding.hpp"

namespace rstream {
namespace webtty {
namespace cli {

constexpr std::size_t max_identity_size = 4 * 1024 * 1024;

inline nlohmann::json parse_identity_document(const std::string& raw)
{
  if (raw.empty() || raw.size() > max_identity_size) {
    throw std::runtime_error("invalid WebTTY identity size");
  }
  std::vector<std::set<std::string>> fields;
  using event = nlohmann::json::parse_event_t;
  return nlohmann::json::parse(raw, [&](int depth, event kind, const nlohmann::json& parsed) {
    if (depth > 12) {
      throw std::runtime_error("invalid WebTTY identity depth");
    }
    if (kind == event::object_start) {
      fields.emplace_back();
    }
    if (kind == event::key && !fields.back().insert(parsed.get<std::string>()).second) {
      throw std::runtime_error("duplicate WebTTY identity field");
    }
    if (kind == event::object_end) {
      fields.pop_back();
    }
    return true;
  });
}

namespace keyring_detail {

inline void require(bool valid)
{
  if (!valid) {
    throw std::runtime_error("invalid WebTTY identity history");
  }
}

inline void fields(const nlohmann::json& value, std::initializer_list<std::string> allowed)
{
  require(value.is_object());
  for (auto it = value.begin(); it != value.end(); ++it) {
    require(std::find(allowed.begin(), allowed.end(), it.key()) != allowed.end());
  }
}

inline std::uint64_t number(const nlohmann::json& obj, const char* field, std::uint64_t maximum)
{
  const auto& value = obj.at(field);
  require(value.is_number_unsigned() && value.get<std::uint64_t>() <= maximum);
  return value.get<std::uint64_t>();
}

inline byte_vector bytes(const nlohmann::json& obj, const char* field, std::size_t size = 0)
{
  const auto raw = obj.at(field).get<std::string>();
  require(raw == trim_copy(raw));
  return base64url_decode(raw, size, "WebTTY keyring material");
}

inline void timestamp(byte_vector& out, std::uint64_t value)
{
  append_uint32_be(out, static_cast<std::uint32_t>(value >> 32));
  append_uint32_be(out, static_cast<std::uint32_t>(value));
}

inline void verify(const std::string& purpose, const byte_vector& digest, const byte_vector& public_key, const byte_vector& signature)
{
  byte_vector message;
  append_length_prefixed(message, "rstream-identity-" + purpose + "-v2");
  append_length_prefixed(message, digest);
  std::error_code ec;
  verify_webtty_message(public_key, message, signature, ec);
  require(!ec);
}

struct generation {
  std::uint64_t m_from  = 0;
  std::uint64_t m_until = 0;
  byte_vector m_digest;
  std::map<key_envelope_suite, e2e_identity> m_encryption;
  signing_identity m_signing;
  std::vector<signing_identity> m_additional;

  const signing_identity* signer(signature_suite suite) const
  {
    if (!m_signing.m_key_id.empty() && signing_suite_for(m_signing.m_public_key) == suite) {
      return &m_signing;
    }
    for (const auto& key : m_additional) {
      if (signing_suite_for(key.m_public_key) == suite) {
        return &key;
      }
    }
    return nullptr;
  }
};

struct verifier {
  std::set<byte_vector, detail::key_id_less> m_seen;
  std::set<byte_vector, detail::key_id_less> m_erased;
  std::set<byte_vector, detail::key_id_less> m_revoked;
  bool m_private;
  std::string m_usage;
  byte_vector m_id;
  std::map<byte_vector, signature_suite, detail::key_id_less> m_p384_roles;

  void check_signing_role(signature_suite suite, const byte_vector& pub)
  {
    if (suite != signature_suite::mldsa65_ecdsa_p384_sha512 && suite != signature_suite::ecdsa_p384_sha384) {
      return;
    }
    // Both canonical encodings end in the uncompressed P-384 point.
    // Key IDs cover different encodings and cannot detect cross-role reuse.
    constexpr std::size_t point_size = 97;
    require(pub.size() == (suite == signature_suite::ecdsa_p384_sha384 ? 120u : 2049u));
    const byte_vector point(pub.end() - point_size, pub.end());
    require(point.front() == 4 && m_p384_roles.emplace(point, suite).first->second == suite);
  }

  void read_keys(generation& g, byte_vector& out, const nlohmann::json& keys, bool signing, bool include_secrets, const generation* prior)
  {
    require(keys.is_array() && keys.size() <= 3u);
    append_uint32_be(out, static_cast<std::uint32_t>(keys.size()));
    for (const auto& k : keys) {
      fields(k, {"algorithm", "id", "public", "private"});
      const auto code = static_cast<std::uint32_t>(number(k, "algorithm", 0xffffffff));
      const auto id   = bytes(k, "id", signing ? 32 : 16);
      const auto pub  = bytes(k, "public");
      const bool secrets = include_secrets && !m_erased.count(id);
      require(!m_revoked.count(id) && k.contains("private") == secrets);
      if (!m_seen.insert(id).second) {
        require(prior && g.m_until <= prior->m_until);
        if (signing) {
          const auto* key = prior->signer(static_cast<signature_suite>(code));
          require(key && id == key->m_key_id && pub == key->m_public_key);
        }
        else {
          const auto it = prior->m_encryption.find(static_cast<key_envelope_suite>(code));
          require(it != prior->m_encryption.end() && id == it->second.m_key_id && pub == it->second.m_public_key);
        }
      }
      const auto secret = secrets ? bytes(k, "private") : byte_vector{};
      append_uint32_be(out, code);
      append_length_prefixed(out, id);
      append_length_prefixed(out, pub);
      byte_vector computed;
      std::error_code ec;
      if (signing) {
        const auto suite = signing_suite_for(pub);
        require(code == static_cast<std::uint32_t>(suite));
        check_signing_role(suite, pub);
        signing_key_id(computed, pub, ec);
        require(!ec && id == computed);
        if (secrets) {
          signing_identity normalized;
          signing_identity_from_private_key(normalized, secret, ec);
          require(!ec && normalized.m_public_key == pub);
        }
        if (g.m_signing.m_key_id.empty()) {
          g.m_signing = {id, pub, secret};
        }
        else {
          require(signing_suite_for(g.m_signing.m_public_key) == signature_suite::mldsa65_ecdsa_p384_sha512);
          require((suite == signature_suite::ecdsa_p256_sha256 || suite == signature_suite::ecdsa_p384_sha384) && !g.signer(suite));
          g.m_additional.push_back({id, pub, secret});
        }
      }
      else {
        const auto suite = static_cast<key_envelope_suite>(code);
        require(valid_encryption_public_key(suite, pub));
        e2e_key_id(computed, pub, ec);
        require(!ec && id == computed);
        if (secrets) {
          e2e_identity normalized;
          e2e_identity_from_private_key(normalized, secret, suite, ec);
          require(!ec && normalized.m_public_key == pub);
        }
        require(g.m_encryption.emplace(suite, e2e_identity{id, pub, secret, suite}).second);
      }
    }
  }

  generation read(const nlohmann::json& value, const std::vector<generation>& history, bool last)
  {
    fields(value, {"generation", "not_before", "not_after", "revoked", "revoked_id", "encryption", "signing", "proof", "secondary_proof", "tertiary_proof", "authorization"});
    const auto index = number(value, "generation", 128);
    require(index == history.size() + 1);
    generation g;
    g.m_from           = number(value, "not_before", 253402300799);
    g.m_until          = number(value, "not_after", 253402300799);
    const auto revoked = value.at("revoked").get<bool>();
    require(g.m_from != 0 && (revoked ? last && !history.empty() && g.m_until == 0 : g.m_from < g.m_until));
    byte_vector out;
    append_length_prefixed(out, std::string("rstream-identity-generation-v2"));
    append_length_prefixed(out, m_usage);
    append_length_prefixed(out, m_id);
    append_length_prefixed(out, history.empty() ? byte_vector{} : history.back().m_digest);
    append_uint32_be(out, static_cast<std::uint32_t>(index));
    timestamp(out, g.m_from);
    timestamp(out, g.m_until);
    out.push_back(revoked ? 1 : 0);
    const auto* prior = history.empty() ? nullptr : &history.back();
    byte_vector removed;
    if (value.contains("revoked_id")) {
      removed = bytes(value, "revoked_id");
      require(prior && !revoked && m_seen.count(removed) && m_revoked.insert(removed).second);
      require(removed.size() == 16 || std::any_of(prior->m_additional.begin(), prior->m_additional.end(), [&](const auto& key) { return key.m_key_id == removed; }));
    }
    read_keys(g, out, value.at("encryption"), false, m_private, prior);
    read_keys(g, out, value.at("signing"), true, m_private && last, prior);
    if (!removed.empty()) {
      append_length_prefixed(out, removed);
    }
    g.m_digest.resize(SHA256_DIGEST_LENGTH);
    SHA256(out.data(), out.size(), g.m_digest.data());
    if (history.empty()) {
      require(!value.contains("authorization") && g.m_signing.m_key_id == m_id);
    }
    else {
      const auto& previous = history.back();
      require(g.m_from >= previous.m_from && g.m_from < previous.m_until);
      verify("transition", g.m_digest, previous.m_signing.m_public_key, bytes(value, "authorization"));
    }
    require(value.contains("secondary_proof") == !g.m_additional.empty());
    require(value.contains("tertiary_proof") == (g.m_additional.size() == 2));
    if (!g.m_additional.empty()) {
      verify("secondary-possession", g.m_digest, g.m_additional[0].m_public_key, bytes(value, "secondary_proof"));
    }
    if (g.m_additional.size() == 2) {
      verify("tertiary-possession", g.m_digest, g.m_additional[1].m_public_key, bytes(value, "tertiary_proof"));
    }
    if (revoked) {
      require(g.m_encryption.empty() && g.m_signing.m_key_id.empty() && !value.contains("proof"));
    }
    else {
      require(!g.m_encryption.empty() && !g.m_signing.m_key_id.empty());
      verify("possession", g.m_digest, g.m_signing.m_public_key, bytes(value, "proof"));
    }
    return g;
  }
};

}  // namespace keyring_detail

class identity_keyring {
 public:
  static identity_keyring parse(const nlohmann::json& doc, bool secrets)
  {
    using namespace keyring_detail;
    fields(doc, {"version", "usage", "id", "history"});
    const auto& history = doc.at("history");
    require(number(doc, "version", 2) == 2 && history.is_array() && !history.empty() && history.size() <= 128);
    auto usage = doc.at("usage").get<std::string>();
    require(usage == "webtty" || usage == "workspace-device" || usage == "workspace-service" || usage == "workspace");
    verifier check{{}, {}, {}, secrets, usage, bytes(doc, "id", 32), {}};
    for (const auto& entry : history) {
      if (entry.contains("revoked_id")) {
        const auto id = bytes(entry, "revoked_id");
        if (id.size() == 16) {
          check.m_erased.insert(id);
        }
      }
    }
    identity_keyring result;
    result.m_usage   = usage;
    result.m_private = secrets;
    result.m_history.reserve(history.size());
    for (const auto& entry : history) {
      result.m_history.push_back(check.read(entry, result.m_history, result.m_history.size() + 1 == history.size()));
    }
    return result;
  }

  bool active(std::uint64_t at) const
  {
    const auto& g = m_history.back();
    return at >= g.m_from && at < g.m_until;
  }

  bool extends(const identity_keyring& previous, std::uint64_t at) const
  {
    for (auto i = previous.m_history.size(); i < m_history.size(); ++i) {
      if (m_history[i].m_until && signing_suite_for(m_history[i].m_signing.m_public_key) != signing_suite_for(m_history[i - 1].m_signing.m_public_key)) {
        return false;
      }
    }
    const auto& head = m_history.back();
    return m_history.size() > previous.m_history.size() && m_history[previous.m_history.size() - 1].m_digest == previous.m_history.back().m_digest && head.m_from <= at && (head.m_until == 0 || active(at));
  }

  std::string id() const
  {
    return base64url_encode(m_history.front().m_signing.m_key_id);
  }

  std::string fingerprint() const
  {
    return base64url_encode(m_history.back().m_digest);
  }

  std::shared_ptr<const endpoint_keyring> active_keys() const
  {
    auto keys          = std::make_shared<endpoint_keyring>();
    const auto& g      = m_history.back();
    keys->m_not_before = g.m_from;
    keys->m_not_after  = g.m_until;
    if (m_usage != "webtty" || !keys->active()) {
      throw std::runtime_error("no active WebTTY keyring");
    }
    for (const auto& suite : crypto_suites()) {
      const auto* signing   = g.signer(suite.m_signature);
      const auto encryption = g.m_encryption.find(suite.m_envelope);
      if (signing && encryption != g.m_encryption.end()) {
        keys->m_identities.emplace(suite.m_id, endpoint_identity{encryption->second, *signing});
      }
    }
    return keys;
  }

  endpoint_identity endpoint(std::uint64_t at, const std::vector<crypto_policy>& policies = {}) const
  {
    if (!m_private || m_usage != "webtty" || !active(at)) {
      throw std::runtime_error("no active private WebTTY endpoint identity");
    }
    const auto& g = m_history.back();
    std::vector<crypto_suite_id> available;
    for (const auto& suite : crypto_suites()) {
      if (g.m_encryption.count(suite.m_envelope) && g.signer(suite.m_signature)) {
        available.push_back(suite.m_id);
      }
    }
    std::error_code ec;
    auto selected = select_crypto_suite(available, available, policies, ec);
    if (!selected || ec) {
      throw std::runtime_error("no matching WebTTY keyring suite");
    }
    return {g.m_encryption.at(selected->m_envelope), *g.signer(selected->m_signature)};
  }

  e2e_identity archive_recipient(key_envelope_suite suite, const byte_vector& id) const
  {
    if (m_private) {
      for (const auto& g : m_history) {
        auto it = g.m_encryption.find(suite);
        if (it != g.m_encryption.end() && it->second.m_key_id == id && !it->second.m_private_key.empty()) {
          return it->second;
        }
      }
    }
    throw std::runtime_error("missing historical WebTTY recipient");
  }

 private:
  identity_keyring() = default;
  std::string m_usage;
  bool m_private = false;
  std::vector<keyring_detail::generation> m_history;
};

class approved_clients {
 public:
  static approved_clients parse(const nlohmann::json& doc, const std::string& authority = {}, const identity_keyring* server = nullptr)
  {
    approved_clients result;
    if (doc.is_array()) {
      keyring_detail::require(!doc.empty() && doc.size() <= 64);
      for (const auto& entry : doc) {
        if (!authority.empty()) {
          keyring_detail::fields(entry, {"keyring", "session"});
          keyring_detail::require(server != nullptr);
          result.add_session(identity_keyring::parse(entry.at("keyring"), false), entry.at("session"), authority, *server);
          continue;
        }
        keyring_detail::fields(entry, {"keyring", "authentication"});
        const auto rule = entry.at("authentication").get<std::string>();
        keyring_detail::require(!rule.empty());
        result.add(identity_keyring::parse(entry.at("keyring"), false), parse_post_quantum_policy(rule));
      }
    }
    else {
      keyring_detail::require(authority.empty());
      result.add(identity_keyring::parse(doc, false), post_quantum_policy::preferred);
    }
    return result;
  }

  boost::optional<byte_vector> resolve(const byte_vector& id) const
  {
    const auto it = m_keys.find(id);
    if (it == m_keys.end() || !it->second.first->active()) {
      return boost::none;
    }
    return it->second.second;
  }

 private:
  void add_session(const identity_keyring& ring, const nlohmann::json& approval, const std::string& pin, const identity_keyring& server)
  {
    using namespace keyring_detail;
    fields(approval, {"authority", "not_before", "not_after", "signature"});
    const auto authority = bytes(approval, "authority", 2049);
    const auto from      = number(approval, "not_before", 253402300799);
    const auto until     = number(approval, "not_after", 253402300799);
    const auto signature = bytes(approval, "signature");
    const auto local     = server.active_keys();
    const auto client    = ring.active_keys();
    require(from && until > from && until - from <= 900 && from >= client->m_not_before && until <= client->m_not_after);
    require(from >= local->m_not_before && until <= local->m_not_after && server.id() != ring.id());
    require(client->m_identities.size() == 1);
    const auto suite = client->m_identities.begin()->first;
    require(suite == crypto_suite_id::xwing_p384 || suite == crypto_suite_id::xwing_p256);
    require(local->m_identities.count(crypto_suite_id::xwing_composite) && local->m_identities.count(suite));
    byte_vector id;
    std::error_code ec;
    signing_key_id(id, authority, ec);
    require(!ec && base64url_encode(id) == pin);
    const nlohmann::json payload = {{"client", ring.fingerprint()}, {"not_after", until}, {"not_before", from},
                                    {"server", server.fingerprint()}, {"suite", static_cast<std::uint32_t>(suite)}, {"type", "workspace.webtty.session.approve"}, {"v", 1}};
    const auto message = payload.dump();
    verify_workspace_signature(authority, byte_vector(message.begin(), message.end()), signature, ec);
    require(!ec);
    auto window = std::make_shared<endpoint_keyring>();
    window->m_not_before = from;
    window->m_not_after  = until;
    const auto& signer = client->m_identities.at(suite).m_signing;
    require(window->active() && m_ids.insert(ring.id()).second && m_keys.emplace(signer.m_key_id, std::make_pair(window, signer.m_public_key)).second);
  }

  void add(const identity_keyring& ring, post_quantum_policy rule)
  {
    keyring_detail::require(m_ids.insert(ring.id()).second);
    const auto keys = ring.active_keys();
    const auto count = m_keys.size();
    std::set<byte_vector, detail::key_id_less> local;
    for (const auto& suite : crypto_suites()) {
      const auto it = keys->m_identities.find(suite.m_id);
      if (it == keys->m_identities.end()) {
        continue;
      }
      const auto& signer = it->second.m_signing;
      if (!local.insert(signer.m_key_id).second) {
        continue;
      }
      keyring_detail::require(m_signers.insert(signer.m_key_id).second);
      if (rule == post_quantum_policy::preferred || suite.m_hybrid_authentication == (rule == post_quantum_policy::required)) {
        m_keys.emplace(signer.m_key_id, std::make_pair(keys, signer.m_public_key));
      }
    }
    keyring_detail::require(m_keys.size() > count);
  }

  std::set<std::string> m_ids;
  std::set<byte_vector, detail::key_id_less> m_signers;
  std::map<byte_vector, std::pair<std::shared_ptr<const endpoint_keyring>, byte_vector>, detail::key_id_less> m_keys;
};

}  // namespace cli
}  // namespace webtty
}  // namespace rstream
