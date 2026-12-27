// See LICENSE file in the project root for license information.

#pragma once

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#endif

#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/x509.h>
#include <yaml-cpp/eventhandler.h>
#include <yaml-cpp/yaml.h>

#include <rstream/core/system.hpp>
#include <rstream/webtty/webtty.hpp>

#include "webtty_encoding.hpp"
#include "webtty_keyring.hpp"

namespace docopt {
struct value;
}

namespace rstream {
namespace webtty {
namespace cli {

constexpr const char* identity_env                   = "RSTREAM_WEBTTY_IDENTITY";
constexpr const char* identity_file_env              = "RSTREAM_WEBTTY_IDENTITY_FILE";
constexpr const char* authorized_client_keys_env     = "RSTREAM_WEBTTY_AUTHORIZED_CLIENT_KEYS";
constexpr const char* authorized_clients_file_env    = "RSTREAM_WEBTTY_AUTHORIZED_CLIENTS_FILE";
constexpr const char* known_server_key_env           = "RSTREAM_WEBTTY_KNOWN_SERVER_KEY";
constexpr const char* known_servers_file_env         = "RSTREAM_WEBTTY_KNOWN_SERVERS_FILE";
constexpr const char* client_credential_file_env     = "RSTREAM_WEBTTY_CLIENT_CREDENTIAL_FILE";
constexpr const char* webtty_config_env              = "RSTREAM_WEBTTY_CONFIG";
constexpr const char* auth_token_env                 = "RSTREAM_WEBTTY_AUTH_TOKEN";
constexpr const char* xwing_key_file_crypto_suite    = "webtty-e2e-xwing-hpke-aes-256-gcm-v1";
constexpr const char* xwing_endpoint_crypto_suite    = "webtty-endpoint-xwing-ecdsa-p256-v1";
constexpr const char* mixed_key_file_crypto_suite    = "webtty-e2e-mixed-v1";
constexpr const char* key_file_crypto_suite          = "webtty-e2e-x25519-hpke-aes-256-gcm-v1";
constexpr const char* endpoint_identity_crypto_suite = "webtty-endpoint-x25519-ecdsa-p256-v1";
constexpr const int key_file_version                 = 1;

struct server_enrollment {
  int m_version = 0;
  std::string m_server_id;
  std::string m_server_name;
  std::string m_workspace_id;
  std::string m_project_id;
  std::string m_api_url;
  std::string m_identity_file;
  std::string m_server_public_key;
  std::string m_server_signing_key_id;
  std::string m_server_signing_public_key;
  std::string m_server_fingerprint;
  std::string m_server_key_algorithm;
  std::string m_workspace_trust_keyset_id;
  std::string m_workspace_trust_keyset_fingerprint;
  std::string m_workspace_trust_public_signing_key;
  std::string m_encryption_policy;
  std::string m_enrollment_status;
};

struct server_runtime_config {
  std::optional<std::string> m_uri;
  std::optional<bool> m_web;
  std::optional<bool> m_publish;
  std::optional<std::string> m_server_id;
  std::optional<std::string> m_server_enrollment;
  std::optional<std::string> m_transport;
  std::optional<std::string> m_execution_mode;
  std::optional<std::string> m_login_user;
  std::optional<bool> m_allow_client_user;
  std::optional<std::string> m_auth_token_file;
  std::optional<bool> m_allow_unauthenticated;
  std::optional<bool> m_e2e;
  std::optional<std::string> m_identity;
  std::optional<std::string> m_identity_file;
  std::optional<std::string> m_authorized_clients_file;
  std::optional<std::string> m_keyring;
  std::optional<std::string> m_session_authority;
  std::optional<std::string> m_authorized_client_keyring;
  std::optional<std::string> m_key_exchange;
  std::optional<std::string> m_authentication;
  std::optional<std::string> m_crypto_suites;
  std::map<std::string, std::string> m_labels;
};

struct known_server_entry {
  std::string m_name;
  e2e_recipient m_recipient;
  std::optional<endpoint_identity_public> m_endpoint_identity;
  std::string m_client_identity;
};

inline std::string getenv_trimmed(const char* name)
{
  const auto value = rstream::core::get_environment_variable(name);
  return value ? trim_copy(value.value()) : "";
}

inline std::vector<std::string> split_comma_separated_values(const std::string& raw)
{
  std::vector<std::string> values;
  std::size_t start = 0;
  while (start < raw.size()) {
    auto pos   = raw.find(',', start);
    auto value = trim_copy(raw.substr(start, pos == std::string::npos ? std::string::npos : pos - start));
    if (!value.empty()) {
      values.push_back(value);
    }
    if (pos == std::string::npos) {
      break;
    }
    start = pos + 1;
  }
  return values;
}

inline std::vector<std::string> getenv_comma_separated_values(const char* name)
{
  return split_comma_separated_values(getenv_trimmed(name));
}

inline std::string home_dir()
{
#ifdef _WIN32
  auto value = getenv_trimmed("USERPROFILE");
#else
  auto value = getenv_trimmed("HOME");
#endif
  if (value.empty()) {
    throw std::runtime_error("failed to resolve user home directory");
  }
  return value;
}

inline std::string expand_path(const std::string& raw)
{
  auto value = trim_copy(raw);
  if (value == "~") {
    return home_dir();
  }
  if (value.rfind("~/", 0) == 0 || value.rfind("~\\", 0) == 0) {
    return (std::filesystem::path(home_dir()) / value.substr(2)).string();
  }
  return value;
}

inline std::string read_trimmed_file(const std::string& raw_path, const std::string& description)
{
  auto path = expand_path(raw_path);
  std::ifstream file(path);
  if (!file.is_open()) {
    throw std::runtime_error("failed to read " + description + ": " + path);
  }
  std::stringstream buffer;
  buffer << file.rdbuf();
  auto value = trim_copy(buffer.str());
  if (value.empty()) {
    throw std::runtime_error(description + " is empty");
  }
  return value;
}

inline std::optional<std::string> read_auth_token(const std::string& raw_file)
{
  auto path = trim_copy(raw_file);
  if (!path.empty()) {
    return read_trimmed_file(path, "WebTTY auth token file");
  }
  auto value = getenv_trimmed(auth_token_env);
  if (!value.empty()) {
    return value;
  }
  return std::nullopt;
}

inline byte_vector read_client_credential(const std::string& raw_file)
{
  auto path = trim_copy(raw_file);
  if (path.empty()) {
    path = getenv_trimmed(client_credential_file_env);
  }
  if (path.empty()) {
    return {};
  }
  auto value = read_trimmed_file(path, "WebTTY client credential file");
  return byte_vector(value.begin(), value.end());
}

inline void add_payload_recipient(std::vector<e2e_recipient>& recipients, const e2e_recipient& next)
{
  auto it = std::find_if(recipients.begin(), recipients.end(), [&next](const e2e_recipient& existing) {
    return existing.m_key_id == next.m_key_id;
  });
  if (it == recipients.end()) {
    recipients.push_back(next);
    return;
  }
  if (it->m_public_key != next.m_public_key) {
    throw std::runtime_error("conflicting WebTTY payload recipients for the same key id");
  }
}

inline std::filesystem::path rstream_home()
{
  const auto root = getenv_trimmed("RSTREAM_DATA_DIR");
  if (!root.empty()) {
    const std::filesystem::path path(root);
    if (!path.is_absolute()) {
      throw std::runtime_error("RSTREAM_DATA_DIR must be an absolute path");
    }
    return path.lexically_normal();
  }
  return std::filesystem::path(home_dir()) / ".rstream";
}

inline void validate_local_name(const std::string& name, const std::string& flag)
{
  auto value = trim_copy(name);
  if (value.empty()) {
    throw std::runtime_error(flag + " is required");
  }
  if (value == "." || value == ".." || value.find('/') != std::string::npos || value.find('\\') != std::string::npos) {
    throw std::runtime_error(flag + " contains unsupported characters");
  }
  if (!std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '.' || c == '_' || c == '-';
      })) {
    throw std::runtime_error(flag + " contains unsupported characters");
  }
}

inline std::string default_identity_path(const std::string& name)
{
  validate_local_name(name, "identity name");
  return (rstream_home() / "webtty" / "identities" / (name + ".identity.json")).string();
}

inline std::string default_server_enrollment_path(const std::string& server_id)
{
  validate_local_name(server_id, "--server-id");
  return (rstream_home() / "webtty" / "enrollments" / (server_id + ".yaml")).string();
}

inline std::string default_known_servers_path()
{
  return (rstream_home() / "webtty" / "known_servers.json").string();
}

inline std::string default_authorized_clients_path(const std::string& name)
{
  auto value = trim_copy(name);
  if (value.empty()) {
    value = "default";
  }
  validate_local_name(value, "authorized clients store name");
  return (rstream_home() / "webtty" / "authorized_clients" / (value + ".json")).string();
}

inline void protect_file(const std::filesystem::path& path)
{
#ifndef _WIN32
  ::chmod(path.c_str(), S_IRUSR | S_IWUSR);
#else
  (void)path;
#endif
}

inline void protect_dir(const std::filesystem::path& path)
{
#ifndef _WIN32
  ::chmod(path.c_str(), S_IRWXU);
#else
  (void)path;
#endif
}

inline std::string utc_rfc3339(std::chrono::system_clock::time_point value)
{
  auto value_seconds = std::chrono::time_point_cast<std::chrono::seconds>(value);
  auto time          = std::chrono::system_clock::to_time_t(value_seconds);
  std::tm tm{};
#ifdef _WIN32
  gmtime_s(&tm, &time);
#else
  gmtime_r(&time, &tm);
#endif
  char buffer[32] = {};
  std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buffer;
}

inline std::string utc_now_rfc3339()
{
  return utc_rfc3339(std::chrono::system_clock::now());
}

inline byte_vector webtty_server_admission_labels_hash(const std::map<std::string, std::string>& labels)
{
  byte_vector canonical;
  const std::string domain = "rstream-webtty-server-admission-labels-v1";
  canonical.insert(canonical.end(), domain.begin(), domain.end());
  std::vector<std::pair<std::string, std::string>> entries;
  for (const auto& label : labels) {
    if (label.first == "rstream.webtty.server_admission") {
      continue;
    }
    entries.push_back(label);
  }
  append_uint32_be(canonical, static_cast<std::uint32_t>(entries.size()));
  for (const auto& entry : entries) {
    append_length_prefixed(canonical, entry.first);
    append_length_prefixed(canonical, entry.second);
  }
  unsigned char digest[SHA256_DIGEST_LENGTH] = {};
  SHA256(canonical.data(), canonical.size(), digest);
  return byte_vector(digest, digest + SHA256_DIGEST_LENGTH);
}

inline byte_vector webtty_server_admission_transcript(const nlohmann::json& proof)
{
  byte_vector canonical;
  const std::string domain = "rstream-webtty-server-admission-v1";
  canonical.insert(canonical.end(), domain.begin(), domain.end());
  append_uint32_be(canonical, static_cast<std::uint32_t>(proof.at("version").get<int>()));
  append_length_prefixed(canonical, proof.at("suite").get<std::string>());
  append_length_prefixed(canonical, proof.at("workspace_id").get<std::string>());
  append_length_prefixed(canonical, proof.at("project_id").get<std::string>());
  append_length_prefixed(canonical, proof.at("server_id").get<std::string>());
  append_length_prefixed(canonical, proof.at("tunnel_protocol").get<std::string>());
  append_length_prefixed(canonical, proof.at("tunnel_type").get<std::string>());
  append_length_prefixed(canonical, proof.at("labels_sha256").get<std::string>());
  append_length_prefixed(canonical, proof.at("signing_key_id").get<std::string>());
  append_length_prefixed(canonical, proof.at("issued_at").get<std::string>());
  append_length_prefixed(canonical, proof.at("expires_at").get<std::string>());
  append_length_prefixed(canonical, proof.at("nonce").get<std::string>());
  return canonical;
}

inline byte_vector sign_webtty_server_admission_digest(const endpoint_identity& identity, const byte_vector& digest)
{
  std::error_code ec;
  byte_vector signature;
  sign_webtty_digest(signature, identity.m_signing, digest, ec);
  if (ec) {
    throw std::runtime_error("WebTTY server admission signing failed");
  }
  return signature;
}

inline const char* admission_suite(signature_suite suite)
{
  switch (suite) {
    case signature_suite::mldsa65_ecdsa_p384_sha512:
      return "webtty-server-admission-mldsa65-ecdsa-p384-sha512-v1";
    case signature_suite::ecdsa_p384_sha384:
      return "webtty-server-admission-ecdsa-p384-sha384-v1";
    case signature_suite::ecdsa_p256_sha256:
      return "webtty-server-admission-ecdsa-p256-sha256-v1";
    default:
      throw std::runtime_error("unsupported WebTTY admission suite");
  }
}

inline std::string create_server_admission_label(const server_enrollment& enrollment, const endpoint_identity& identity, const std::map<std::string, std::string>& labels)
{
  auto now     = std::chrono::system_clock::now();
  auto issued  = utc_rfc3339(now);
  auto expires = utc_rfc3339(now + std::chrono::seconds(90));
  byte_vector nonce(16);
  if (RAND_bytes(nonce.data(), static_cast<int>(nonce.size())) != 1) {
    throw std::runtime_error("failed to generate WebTTY server admission nonce");
  }
  nlohmann::json proof = {
      {"version", 1},
      {"suite", admission_suite(signing_suite_for(identity.m_signing.m_public_key))},
      {"workspace_id", enrollment.m_workspace_id},
      {"project_id", enrollment.m_project_id},
      {"server_id", enrollment.m_server_id},
      {"tunnel_protocol", "webtty"},
      {"tunnel_type", "bytestream"},
      {"labels_sha256", base64url_encode(webtty_server_admission_labels_hash(labels))},
      {"signing_key_id", base64url_encode(identity.m_signing.m_key_id)},
      {"issued_at", issued},
      {"expires_at", expires},
      {"nonce", base64url_encode(nonce)},
  };
  const auto transcript = webtty_server_admission_transcript(proof);
  byte_vector digest;
  if (signing_suite_for(identity.m_signing.m_public_key) == signature_suite::ecdsa_p384_sha384) {
    digest.resize(SHA384_DIGEST_LENGTH);
    SHA384(transcript.data(), transcript.size(), digest.data());
  }
  else {
    digest.resize(SHA256_DIGEST_LENGTH);
    SHA256(transcript.data(), transcript.size(), digest.data());
  }
  proof["signature"] = base64url_encode(sign_webtty_server_admission_digest(identity, digest));
  auto serialized    = proof.dump();
  return base64url_encode(byte_vector(serialized.begin(), serialized.end()));
}

struct envelope_format {
  key_envelope_suite suite;
  std::size_t public_size;
  const char* algorithm;
  const char* endpoint;
  const char* trust;
};

constexpr envelope_format envelope_formats[] = {
    {key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm, 1216, "webtty-xwing-hpke-v1", xwing_endpoint_crypto_suite, xwing_key_file_crypto_suite},
    {key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm, 32, "webtty-x25519-hpke-v1", endpoint_identity_crypto_suite, key_file_crypto_suite},
    {key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce, 65, "webtty-p256-hkdf-sha256-aes-256-gcm-random-nonce-v1", "webtty-endpoint-p256-hkdf-sha256-aes-256-gcm-random-nonce-ecdsa-p256-v1", "webtty-e2e-p256-hkdf-sha256-aes-256-gcm-random-nonce-v1"}};

template <typename Predicate>
inline const envelope_format& find_envelope_format(Predicate matches)
{
  for (const auto& format : envelope_formats) {
    if (matches(format)) {
      return format;
    }
  }
  throw std::runtime_error("unsupported WebTTY encryption key format");
}

inline key_envelope_suite suite_for_public_key(const byte_vector& key)
{
  return find_envelope_format([&](const auto& item) { return item.public_size == key.size(); }).suite;
}

inline std::string endpoint_format(const envelope_format& format, signature_suite suite)
{
  const std::string canonical = format.endpoint;
  if (suite == signature_suite::ecdsa_p256_sha256) {
    return canonical;
  }
  const auto prefix = canonical.substr(0, canonical.size() - std::string("-ecdsa-p256-v1").size());
  if (suite == signature_suite::ecdsa_p384_sha384) {
    return prefix + "-ecdsa-p384-sha384-v1";
  }
  if (suite != signature_suite::mldsa65_ecdsa_p384_sha512) {
    throw std::runtime_error("unsupported WebTTY signing suite");
  }
  return prefix + "-mldsa65-ecdsa-p384-sha512-v1";
}

inline endpoint_identity identity_from_json(const nlohmann::json& json)
{
  if (!json.is_object()) {
    throw std::runtime_error("WebTTY identity JSON must be an object");
  }
  if (json.at("version") == 2) {
    return identity_keyring::parse(json, true).endpoint(static_cast<std::uint64_t>(std::time(nullptr)));
  }
  if (!json.at("version").is_number_integer() || json.at("version") != key_file_version) {
    throw std::runtime_error("unsupported WebTTY identity version");
  }
  const auto suite   = json.value("crypto_suite", std::string());
  const auto signing_public = base64url_decode(json.at("signing_public_key").get<std::string>(), 0, "WebTTY endpoint signing public key");
  const auto& format        = find_envelope_format([&](const auto& item) { return endpoint_format(item, signing_suite_for(signing_public)) == suite; });
  endpoint_identity identity;
  identity.m_encryption.m_key_envelope_suite = format.suite;
  identity.m_encryption.m_key_id      = base64url_decode(json.at("encryption_key_id").get<std::string>(), 16, "WebTTY endpoint encryption key id");
  identity.m_encryption.m_public_key         = base64url_decode(json.at("encryption_public_key").get<std::string>(), format.public_size, "WebTTY endpoint encryption public key");
  identity.m_encryption.m_private_key = base64url_decode(json.at("encryption_private_key").get<std::string>(), 32, "WebTTY endpoint encryption private key");
  e2e_identity normalized;
  std::error_code error_code;
  e2e_identity_from_private_key(normalized, identity.m_encryption.m_private_key, identity.m_encryption.m_key_envelope_suite, error_code);
  if (error_code || normalized.m_public_key != identity.m_encryption.m_public_key || normalized.m_key_id != identity.m_encryption.m_key_id) {
    throw std::runtime_error("WebTTY endpoint encryption public key does not match private key");
  }
  identity.m_signing.m_key_id      = base64url_decode(json.at("signing_key_id").get<std::string>(), 32, "WebTTY endpoint signing key id");
  identity.m_signing.m_public_key  = signing_public;
  identity.m_signing.m_private_key = base64url_decode(json.at("signing_private_key").get<std::string>(), 0, "WebTTY endpoint signing private key");
  signing_identity normalized_signing;
  signing_identity_from_private_key(normalized_signing, identity.m_signing.m_private_key, error_code);
  if (error_code || normalized_signing.m_public_key != identity.m_signing.m_public_key || normalized_signing.m_key_id != identity.m_signing.m_key_id) {
    throw std::runtime_error("WebTTY endpoint signing public key does not match private key");
  }
  return identity;
}

inline nlohmann::json identity_to_json(const endpoint_identity& identity)
{
  return {
      {"version", key_file_version},
      {"crypto_suite", endpoint_format(find_envelope_format([&](const auto& item) { return item.suite == identity.m_encryption.m_key_envelope_suite; }), signing_suite_for(identity.m_signing.m_public_key))},
      {"encryption_key_id", base64url_encode(identity.m_encryption.m_key_id)},
      {"encryption_public_key", base64url_encode(identity.m_encryption.m_public_key)},
      {"encryption_private_key", base64url_encode(identity.m_encryption.m_private_key)},
      {"signing_key_id", base64url_encode(identity.m_signing.m_key_id)},
      {"signing_public_key", base64url_encode(identity.m_signing.m_public_key)},
      {"signing_private_key", base64url_encode(identity.m_signing.m_private_key)},
      {"created_at", utc_now_rfc3339()},
  };
}

inline endpoint_identity load_identity_json(const std::string& raw, const std::string& description)
{
  try {
    return identity_from_json(parse_identity_document(raw));
  }
  catch (const nlohmann::json::exception&) {
    throw std::runtime_error("failed to parse " + description);
  }
}

inline std::string read_identity_file(const std::string& raw_path)
{
  auto path = expand_path(raw_path);
  std::ifstream file(path);
  if (!file.is_open()) {
    throw std::runtime_error("failed to read WebTTY identity file: " + path);
  }
  std::string raw;
  char buffer[8192];
  while (file.read(buffer, sizeof(buffer)) || file.gcount() > 0) {
    raw.append(buffer, static_cast<std::size_t>(file.gcount()));
    if (raw.size() > max_identity_size) {
      throw std::runtime_error("WebTTY identity file exceeds the size limit");
    }
  }
  if (!file.eof() || file.bad()) {
    throw std::runtime_error("failed to read WebTTY identity file");
  }
  return raw;
}

inline endpoint_identity load_identity_file(const std::string& raw_path)
{
  return load_identity_json(read_identity_file(raw_path), "WebTTY identity file");
}

inline nlohmann::json read_keyring_document(const std::string& raw_path, [[maybe_unused]] bool secrets)
{
  const auto path   = expand_path(raw_path);
  const auto status = std::filesystem::symlink_status(path);
  if (!std::filesystem::is_regular_file(status)) {
    throw std::runtime_error("expected a regular WebTTY keyring file");
  }
#ifndef _WIN32
  const auto shared = std::filesystem::perms::group_all | std::filesystem::perms::others_all;
  if (secrets && (status.permissions() & shared) != std::filesystem::perms::none) {
    throw std::runtime_error("WebTTY private keyring must be accessible only to its owner");
  }
#endif
  try {
    return parse_identity_document(read_identity_file(path));
  }
  catch (const nlohmann::json::exception&) {
    throw std::runtime_error("failed to parse WebTTY keyring");
  }
}

inline identity_keyring load_keyring(const std::string& raw_path, bool secrets)
{
  return identity_keyring::parse(read_keyring_document(raw_path, secrets), secrets);
}

inline std::optional<crypto_policy> runtime_crypto_policy(const std::string& exchange, const std::string& authentication, const std::string& suites)
{
  if (exchange.empty() && authentication.empty() && suites.empty()) {
    return std::nullopt;
  }
  crypto_policy policy;
  policy.m_key_exchange   = parse_post_quantum_policy(exchange);
  policy.m_authentication = parse_post_quantum_policy(authentication);
  if (!suites.empty()) {
    policy.m_suites.emplace();
    std::istringstream input(suites);
    std::string part;
    while (std::getline(input, part, ',')) {
      std::uint32_t id = 0;
      const auto end   = part.data() + part.size();
      auto result      = std::from_chars(part.data(), end, id);
      if (result.ec != std::errc{} || result.ptr != end || std::to_string(id) != part) {
        throw std::runtime_error("invalid WebTTY suite ID");
      }
      policy.m_suites->push_back(static_cast<crypto_suite_id>(id));
    }
    std::error_code ec;
    if (suites.back() == ',' || !select_crypto_suite(*policy.m_suites, *policy.m_suites, {policy}, ec)) {
      throw std::runtime_error("invalid or incompatible WebTTY crypto suites");
    }
  }
  return policy;
}

inline void write_identity_file(const std::string& raw_path, const endpoint_identity& identity)
{
  auto path = std::filesystem::path(expand_path(raw_path));
  std::filesystem::create_directories(path.parent_path());
  protect_dir(path.parent_path());
  auto json = identity_to_json(identity);
  auto tmp  = path;
  tmp += ".tmp";
  {
    std::ofstream file(tmp, std::ios::trunc);
    if (!file.is_open()) {
      throw std::runtime_error("failed to write WebTTY identity file: " + tmp.string());
    }
    file << json.dump(2) << "\n";
  }
  protect_file(tmp);
  std::filesystem::rename(tmp, path);
  protect_file(path);
}

inline endpoint_identity load_or_create_identity_file(const std::string& raw_path)
{
  auto path = expand_path(raw_path);
  if (std::filesystem::exists(path)) {
    return load_identity_file(path);
  }
  std::error_code error_code;
  endpoint_identity identity;
  generate_endpoint_identity(identity, error_code);
  if (error_code) {
    throw std::runtime_error("failed to generate WebTTY identity");
  }
  write_identity_file(path, identity);
  return identity;
}

inline endpoint_identity load_identity_file_or_create(const std::string& identity_file)
{
  return load_or_create_identity_file(identity_file);
}

inline endpoint_identity_public parse_known_server_endpoint_identity(const std::string& raw)
{
  auto value = trim_copy(raw);
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start <= value.size()) {
    auto pos = value.find(':', start);
    if (pos == std::string::npos) {
      parts.push_back(value.substr(start));
      break;
    }
    parts.push_back(value.substr(start, pos - start));
    start = pos + 1;
  }
  if (parts.size() != 4) {
    throw std::runtime_error("known WebTTY server endpoint identity must be encryption_key_id:encryption_public_key:signing_key_id:signing_public_key");
  }
  endpoint_identity_public identity;
  identity.m_encryption_key_id     = base64url_decode(parts[0], 16, "known WebTTY server encryption key id");
  identity.m_encryption_public_key = base64url_decode(parts[1], 0, "known WebTTY server encryption public key");
  identity.m_key_envelope_suite    = suite_for_public_key(identity.m_encryption_public_key);
  identity.m_signing_key_id        = base64url_decode(parts[2], 32, "known WebTTY server signing key id");
  identity.m_signing_public_key    = base64url_decode(parts[3], 0, "known WebTTY server signing public key");
  byte_vector expected_encryption;
  byte_vector expected_signing;
  std::error_code error_code;
  e2e_key_id(expected_encryption, identity.m_encryption_public_key, error_code);
  if (error_code || expected_encryption != identity.m_encryption_key_id) {
    throw std::runtime_error("known WebTTY server encryption key id does not match public key");
  }
  signing_key_id(expected_signing, identity.m_signing_public_key, error_code);
  if (error_code || expected_signing != identity.m_signing_key_id) {
    throw std::runtime_error("known WebTTY server signing key id does not match public key");
  }
  return identity;
}

inline std::string endpoint_identity_string(const endpoint_identity_public& identity)
{
  return base64url_encode(identity.m_encryption_key_id) + ":" + base64url_encode(identity.m_encryption_public_key) + ":" + base64url_encode(identity.m_signing_key_id) + ":" + base64url_encode(identity.m_signing_public_key);
}

inline std::pair<byte_vector, byte_vector> parse_authorized_client_key(const std::string& raw)
{
  auto value = trim_copy(raw);
  if (std::count(value.begin(), value.end(), ':') == 3) {
    auto identity = parse_known_server_endpoint_identity(value);
    return std::make_pair(identity.m_signing_key_id, identity.m_signing_public_key);
  }
  auto pos = value.find(':');
  byte_vector key_id;
  byte_vector public_key;
  if (pos == std::string::npos) {
    public_key = base64url_decode(value, 0, "authorized WebTTY client signing public key");
    std::error_code error_code;
    signing_key_id(key_id, public_key, error_code);
    if (error_code) {
      throw std::runtime_error("invalid authorized WebTTY client signing public key");
    }
  }
  else {
    key_id     = base64url_decode(value.substr(0, pos), 32, "authorized WebTTY client signing key id");
    public_key = base64url_decode(value.substr(pos + 1), 0, "authorized WebTTY client signing public key");
    byte_vector expected;
    std::error_code error_code;
    signing_key_id(expected, public_key, error_code);
    if (error_code || expected != key_id) {
      throw std::runtime_error("authorized WebTTY client signing key id does not match public key");
    }
  }
  return std::make_pair(key_id, public_key);
}

inline e2e_recipient parse_known_server_key(const std::string& raw)
{
  auto value = trim_copy(raw);
  if (std::count(value.begin(), value.end(), ':') == 3) {
    auto identity = parse_known_server_endpoint_identity(value);
    e2e_recipient recipient;
    recipient.m_key_id     = identity.m_encryption_key_id;
    recipient.m_public_key = identity.m_encryption_public_key;
    return recipient;
  }
  auto pos = value.find(':');
  e2e_recipient recipient;
  if (pos == std::string::npos) {
    recipient.m_public_key = base64url_decode(value, 0, "known WebTTY server public key");
    std::error_code error_code;
    e2e_key_id(recipient.m_key_id, recipient.m_public_key, error_code);
    if (error_code) {
      throw std::runtime_error("invalid known WebTTY server public key");
    }
    return recipient;
  }
  recipient.m_key_id     = base64url_decode(value.substr(0, pos), 16, "known WebTTY server key id");
  recipient.m_public_key = base64url_decode(value.substr(pos + 1), 0, "known WebTTY server public key");
  byte_vector expected;
  std::error_code error_code;
  e2e_key_id(expected, recipient.m_public_key, error_code);
  if (error_code || expected != recipient.m_key_id) {
    throw std::runtime_error("known WebTTY server key id does not match public key");
  }
  return recipient;
}

inline known_server_entry known_server_entry_from_json(const nlohmann::json& entry, const std::string& description)
{
  known_server_entry parsed;
  parsed.m_name = trim_copy(entry.at("name").get<std::string>());
  validate_local_name(parsed.m_name, description + " name");
  parsed.m_recipient = parse_known_server_key(entry.at("key_id").get<std::string>() + ":" + entry.at("public_key").get<std::string>());
  if (entry.contains("signing_key_id") || entry.contains("signing_public_key")) {
    if (!entry.contains("signing_key_id") || !entry.contains("signing_public_key")) {
      throw std::runtime_error(description + " signing key id and public key must be set together");
    }
    auto identity = parse_known_server_endpoint_identity(
        entry.at("key_id").get<std::string>() + ":" + entry.at("public_key").get<std::string>() + ":" + entry.at("signing_key_id").get<std::string>() + ":" + entry.at("signing_public_key").get<std::string>());
    parsed.m_recipient.m_key_id     = identity.m_encryption_key_id;
    parsed.m_recipient.m_public_key = identity.m_encryption_public_key;
    parsed.m_endpoint_identity      = identity;
  }
  if (entry.contains("client_identity")) {
    parsed.m_client_identity = trim_copy(entry.at("client_identity").get<std::string>());
    if (!parsed.m_client_identity.empty()) {
      validate_local_name(parsed.m_client_identity, description + " client identity");
    }
  }
  return parsed;
}

inline std::vector<known_server_entry> load_known_server_entries_file(const std::string& raw_path)
{
  auto path = expand_path(raw_path);
  std::ifstream file(path);
  if (!file.is_open()) {
    throw std::runtime_error("failed to read known WebTTY servers file: " + path);
  }
  nlohmann::json json;
  file >> json;
  if (json.value("version", 0) != key_file_version) {
    throw std::runtime_error("unsupported known WebTTY servers version");
  }
  const auto suite = json.value("crypto_suite", std::string());
  if (suite != mixed_key_file_crypto_suite) {
    find_envelope_format([&](const auto& item) { return item.trust == suite; });
  }
  std::vector<known_server_entry> entries;
  auto index = 0;
  for (const auto& entry : json.at("known_servers")) {
    entries.push_back(known_server_entry_from_json(entry, "known WebTTY server " + std::to_string(index)));
    const auto actual = suite_for_public_key(entries.back().m_recipient.m_public_key);
    if (suite != mixed_key_file_crypto_suite && find_envelope_format([&](const auto& item) { return item.trust == suite; }).suite != actual) {
      throw std::runtime_error("known WebTTY server key does not match file crypto suite");
    }
    ++index;
  }
  return entries;
}

inline std::vector<endpoint_identity_public> load_known_server_endpoint_identities_file(const std::string& raw_path)
{
  std::vector<endpoint_identity_public> identities;
  for (const auto& entry : load_known_server_entries_file(raw_path)) {
    if (entry.m_endpoint_identity) {
      identities.push_back(*entry.m_endpoint_identity);
    }
  }
  return identities;
}

inline std::vector<e2e_recipient> load_known_servers_file(const std::string& raw_path)
{
  std::vector<e2e_recipient> recipients;
  for (const auto& entry : load_known_server_entries_file(raw_path)) {
    recipients.push_back(entry.m_recipient);
  }
  return recipients;
}

inline std::map<std::string, byte_vector> load_authorized_clients_file(const std::string& raw_path)
{
  auto path = expand_path(raw_path);
  std::ifstream file(path);
  if (!file.is_open()) {
    return {};
  }
  nlohmann::json json;
  file >> json;
  if (json.value("version", 0) != key_file_version) {
    throw std::runtime_error("unsupported authorized WebTTY clients version");
  }
  const auto suite = json.value("crypto_suite", std::string());
  if (suite != mixed_key_file_crypto_suite) {
    find_envelope_format([&](const auto& item) { return item.trust == suite; });
  }
  std::map<std::string, byte_vector> keys;
  for (const auto& entry : json.at("authorized_clients")) {
    auto parsed                                                 = parse_authorized_client_key(entry.at("signing_key_id").get<std::string>() + ":" + entry.at("signing_public_key").get<std::string>());
    keys[std::string(parsed.first.begin(), parsed.first.end())] = parsed.second;
  }
  return keys;
}

inline std::optional<std::string> yaml_string(const YAML::Node& node, const char* key)
{
  auto child = node[key];
  if (!child) {
    return std::nullopt;
  }
  return trim_copy(child.as<std::string>());
}

inline std::optional<bool> yaml_bool(const YAML::Node& node, const char* key)
{
  auto child = node[key];
  if (!child) {
    return std::nullopt;
  }
  return child.as<bool>();
}

inline void ensure_known_fields(const YAML::Node& node, const std::set<std::string>& known, const std::string& section)
{
  if (!node || !node.IsMap()) {
    return;
  }
  for (const auto& item : node) {
    auto key = item.first.as<std::string>();
    if (known.count(key) == 0) {
      std::string message = "unsupported WebTTY ";
      message.append(section).append(" field: ").append(key);
      throw std::runtime_error(message);
    }
  }
}

class yaml_document_probe final : public YAML::EventHandler {
 public:
  void OnDocumentStart(const YAML::Mark&) override {}
  void OnDocumentEnd() override {}
  void OnNull(const YAML::Mark&, YAML::anchor_t) override {}
  void OnAlias(const YAML::Mark&, YAML::anchor_t) override {}
  void OnScalar(const YAML::Mark&, const std::string&, YAML::anchor_t, const std::string&) override {}
  void OnSequenceStart(const YAML::Mark&, const std::string&, YAML::anchor_t, YAML::EmitterStyle::value) override {}
  void OnSequenceEnd() override {}
  void OnMapStart(const YAML::Mark&, const std::string&, YAML::anchor_t, YAML::EmitterStyle::value) override {}
  void OnMapEnd() override {}
};

inline YAML::Node load_single_yaml_document(const std::string& path)
{
  std::ifstream file(path);
  if (!file) {
    throw YAML::BadFile(path);
  }
  std::stringstream content;
  content << file.rdbuf();
  YAML::Parser parser(content);
  yaml_document_probe document;
  // Check remaining tokens before yaml-cpp discards empty trailing documents.
  if (!parser.HandleNextDocument(document) || parser) {
    throw std::runtime_error("WebTTY configuration requires exactly one YAML document");
  }
  return YAML::Load(content.str());
}

inline server_enrollment load_server_enrollment(const std::string& raw_path)
{
  auto path = expand_path(raw_path);
  auto root = load_single_yaml_document(path);
  server_enrollment enrollment;
  enrollment.m_version = root["version"].as<int>();
  if (enrollment.m_version != 1) {
    throw std::runtime_error("unsupported WebTTY server enrollment version");
  }
  enrollment.m_server_id                          = root["serverId"].as<std::string>();
  enrollment.m_server_name                        = root["serverName"] ? root["serverName"].as<std::string>() : "";
  enrollment.m_workspace_id                       = root["workspaceId"] ? root["workspaceId"].as<std::string>() : "";
  enrollment.m_project_id                         = root["projectId"].as<std::string>();
  enrollment.m_api_url                            = root["apiUrl"] ? root["apiUrl"].as<std::string>() : "";
  enrollment.m_identity_file                      = root["identityFile"].as<std::string>();
  enrollment.m_server_public_key                  = root["serverPublicKey"].as<std::string>();
  enrollment.m_server_signing_key_id              = root["serverSigningKeyId"] ? root["serverSigningKeyId"].as<std::string>() : "";
  enrollment.m_server_signing_public_key          = root["serverSigningPublicKey"] ? root["serverSigningPublicKey"].as<std::string>() : "";
  enrollment.m_server_fingerprint                 = root["serverFingerprint"].as<std::string>();
  enrollment.m_server_key_algorithm               = root["serverKeyAlgorithm"].as<std::string>();
  enrollment.m_workspace_trust_keyset_id          = root["workspaceTrustKeysetId"] ? root["workspaceTrustKeysetId"].as<std::string>() : "";
  enrollment.m_workspace_trust_keyset_fingerprint = root["workspaceTrustKeysetFingerprint"] ? root["workspaceTrustKeysetFingerprint"].as<std::string>() : "";
  enrollment.m_workspace_trust_public_signing_key = root["workspaceTrustPublicSigningKey"] ? root["workspaceTrustPublicSigningKey"].as<std::string>() : "";
  enrollment.m_encryption_policy                  = root["encryptionPolicy"] ? root["encryptionPolicy"].as<std::string>() : "";
  enrollment.m_enrollment_status                  = root["enrollmentStatus"] ? root["enrollmentStatus"].as<std::string>() : "";
  validate_local_name(enrollment.m_server_id, "serverId");
  if (enrollment.m_project_id.empty() || enrollment.m_identity_file.empty()) {
    throw std::runtime_error("WebTTY server enrollment is incomplete");
  }
  auto public_key = base64url_decode(enrollment.m_server_public_key, find_envelope_format([&](const auto& item) { return item.algorithm == enrollment.m_server_key_algorithm; }).public_size, "WebTTY server public key");
  if (server_public_key_fingerprint(public_key) != enrollment.m_server_fingerprint) {
    throw std::runtime_error("WebTTY server enrollment fingerprint does not match public key");
  }
  if (!enrollment.m_server_signing_key_id.empty() || !enrollment.m_server_signing_public_key.empty()) {
    auto signing_key_id_value = base64url_decode(enrollment.m_server_signing_key_id, 32, "WebTTY server signing key id");
    auto signing_public_key   = base64url_decode(enrollment.m_server_signing_public_key, 0, "WebTTY server signing public key");
    byte_vector expected;
    std::error_code error_code;
    signing_key_id(expected, signing_public_key, error_code);
    if (error_code || expected != signing_key_id_value) {
      throw std::runtime_error("WebTTY server enrollment signing key id does not match public key");
    }
  }
  if (enrollment.m_encryption_policy == "workspace_managed") {
    if (enrollment.m_workspace_id.empty() || enrollment.m_workspace_trust_keyset_id.empty() || enrollment.m_workspace_trust_keyset_fingerprint.empty() || enrollment.m_workspace_trust_public_signing_key.empty()) {
      throw std::runtime_error("workspace-managed WebTTY server enrollment is missing workspace trust pins");
    }
    if (enrollment.m_workspace_trust_keyset_fingerprint.rfind("sha256:", 0) != 0) {
      throw std::runtime_error("workspace-managed WebTTY keyset fingerprint is invalid");
    }
    base64url_decode(enrollment.m_workspace_trust_public_signing_key, 0, "workspace-managed WebTTY keyset public signing key");
  }
  return enrollment;
}

inline bool enrollment_requires_e2e(const server_enrollment& enrollment)
{
  return enrollment.m_encryption_policy == "explicit_key" || enrollment.m_encryption_policy == "workspace_managed";
}

inline void validate_identity_matches_enrollment(const endpoint_identity& identity, const server_enrollment& enrollment)
{
  auto public_key = base64url_decode(enrollment.m_server_public_key, find_envelope_format([&](const auto& item) { return item.algorithm == enrollment.m_server_key_algorithm; }).public_size, "WebTTY server public key");
  if (identity.m_encryption.m_public_key != public_key || server_public_key_fingerprint(identity.m_encryption.m_public_key) != enrollment.m_server_fingerprint) {
    throw std::runtime_error("WebTTY server identity does not match registered server enrollment");
  }
  if (!enrollment.m_server_signing_key_id.empty() || !enrollment.m_server_signing_public_key.empty()) {
    auto signing_key_id_value = base64url_decode(enrollment.m_server_signing_key_id, 32, "WebTTY server signing key id");
    auto signing_public_key   = base64url_decode(enrollment.m_server_signing_public_key, 0, "WebTTY server signing public key");
    if (identity.m_signing.m_key_id != signing_key_id_value || identity.m_signing.m_public_key != signing_public_key) {
      throw std::runtime_error("WebTTY server identity does not match registered server enrollment");
    }
  }
  else {
    throw std::runtime_error("WebTTY server identity does not match registered server enrollment");
  }
}

inline server_runtime_config load_server_runtime_config(const std::string& raw_path)
{
  auto path = expand_path(raw_path);
  auto root = load_single_yaml_document(path);
  ensure_known_fields(root, {"version", "server", "e2e"}, "runtime config");
  if (root["version"] && root["version"].as<int>() != 1) {
    throw std::runtime_error("unsupported WebTTY runtime config version");
  }
  server_runtime_config config;
  auto server = root["server"];
  if (server) {
    ensure_known_fields(server, {"rstream", "publish", "listen", "serverId", "serverEnrollment", "transport", "executionMode", "labels", "loginUser", "allowClientUser", "authTokenFile", "allowUnauthenticated"}, "runtime config server");
    config.m_uri                   = yaml_string(server, "listen");
    config.m_web                   = yaml_bool(server, "rstream");
    config.m_publish               = yaml_bool(server, "publish");
    config.m_server_id             = yaml_string(server, "serverId");
    config.m_server_enrollment     = yaml_string(server, "serverEnrollment");
    config.m_transport             = yaml_string(server, "transport");
    config.m_execution_mode        = yaml_string(server, "executionMode");
    config.m_login_user            = yaml_string(server, "loginUser");
    config.m_allow_client_user     = yaml_bool(server, "allowClientUser");
    config.m_auth_token_file       = yaml_string(server, "authTokenFile");
    config.m_allow_unauthenticated = yaml_bool(server, "allowUnauthenticated");
    auto labels                    = server["labels"];
    if (labels) {
      for (const auto& item : labels) {
        config.m_labels[item.first.as<std::string>()] = item.second.as<std::string>();
      }
    }
  }
  auto e2e = root["e2e"];
  if (e2e) {
    ensure_known_fields(e2e, {"enabled", "identity", "identityFile", "authorizedClientsFile", "keyring", "authorizedClientKeyring", "sessionAuthority", "keyExchange", "authentication", "cryptoSuites"}, "runtime config e2e");
    config.m_e2e                     = yaml_bool(e2e, "enabled");
    config.m_identity                = yaml_string(e2e, "identity");
    config.m_identity_file           = yaml_string(e2e, "identityFile");
    config.m_authorized_clients_file = yaml_string(e2e, "authorizedClientsFile");
    config.m_keyring                   = yaml_string(e2e, "keyring");
    config.m_session_authority         = yaml_string(e2e, "sessionAuthority");
    config.m_authorized_client_keyring = yaml_string(e2e, "authorizedClientKeyring");
    config.m_key_exchange              = yaml_string(e2e, "keyExchange");
    config.m_authentication            = yaml_string(e2e, "authentication");
    config.m_crypto_suites             = yaml_string(e2e, "cryptoSuites");
  }
  if (config.m_web && !*config.m_web && (config.m_server_id || config.m_server_enrollment)) {
    throw std::runtime_error("serverId and serverEnrollment imply rstream mode");
  }
  return config;
}

inline std::string config_path_from_arg_or_env(const std::string& raw_arg)
{
  auto value = trim_copy(raw_arg);
  if (!value.empty()) {
    return expand_path(value);
  }
  value = getenv_trimmed(webtty_config_env);
  return value.empty() ? "" : expand_path(value);
}

inline bool argv_has(int argc, char** argv, const std::string& long_name, const std::string& short_name = "")
{
  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == long_name || arg.rfind(long_name + "=", 0) == 0) {
      return true;
    }
    if (!short_name.empty() && arg == short_name) {
      return true;
    }
  }
  return false;
}

inline std::string optional_value(bool present, const std::string& value)
{
  return present ? trim_copy(value) : "";
}

}  // namespace cli
}  // namespace webtty
}  // namespace rstream
