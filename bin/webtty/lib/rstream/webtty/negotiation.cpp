// See LICENSE file in the project root for license information.

#include "negotiation.hpp"

#include <chrono>
#include <stdexcept>

#include <openssl/rand.h>

#include "error.hpp"

namespace rstream {
namespace webtty {

namespace {

std::string rule_name(post_quantum_policy value)
{
  switch (value) {
    case post_quantum_policy::preferred:
      return "preferred";
    case post_quantum_policy::required:
      return "required";
    case post_quantum_policy::disabled:
      return "disabled";
  }
  return {};
}

using suite_list = std::vector<crypto_suite_id>;

suite_list decode_offer(const protobuf::CryptoOffer& offer, std::size_t challenge_size)
{
  if (!offer.GetReflection()->GetUnknownFields(offer).empty() || offer.versions_size() != 1 || offer.versions(0) != 2 || offer.suites_size() < 1 || static_cast<std::size_t>(offer.suites_size()) > crypto_suites().size()
      || offer.authentication().empty() || offer.key_exchange().empty() || offer.challenge().size() != challenge_size) {
    return {};
  }
  crypto_policy policy;
  try {
    policy.m_authentication = parse_post_quantum_policy(offer.authentication());
    policy.m_key_exchange   = parse_post_quantum_policy(offer.key_exchange());
  }
  catch (const std::invalid_argument&) {
    return {};
  }
  suite_list ids;
  for (auto number : offer.suites()) {
    const auto id = static_cast<crypto_suite_id>(number);
    std::error_code ec;
    if (!select_crypto_suite({id}, {id}, {policy}, ec)) {
      return {};
    }
    ids.push_back(id);
  }
  return ids;
}

std::error_code make_offer(const std::optional<crypto_policy>& policy, const endpoint_keyring* local,
                           const endpoint_keyring* remote, const endpoint_identity_public* fixed, protobuf::CryptoOffer& offer)
{
  offer.Clear();
  if (!local && !fixed) {
    return policy || remote ? error::make_error_code(error::code::protocol_error) : std::error_code{};
  }
  if ((local && (!local->active() || fixed)) || (remote && !remote->active())) {
    return error::code::protocol_error;
  }
  const auto rule = policy.value_or(crypto_policy{});
  offer.set_authentication(rule_name(rule.m_authentication));
  offer.set_key_exchange(rule_name(rule.m_key_exchange));
  for (const auto& suite : crypto_suites()) {
    const auto id = suite.m_id;
    if ((fixed && (fixed->m_key_envelope_suite != suite.m_envelope || signing_suite_for(fixed->m_signing_public_key) != suite.m_signature))
        || (local && !local->m_identities.count(id)) || (remote && !remote->m_identities.count(id))) {
      continue;
    }
    std::error_code ec;
    if (select_crypto_suite({id}, {id}, {rule}, ec)) {
      if (fixed && id != crypto_suite_id::xwing_composite && suite.m_signature != signature_suite::ecdsa_p384_sha384) {
        offer.Clear();
        return {};
      }
      offer.add_suites(static_cast<std::uint32_t>(id));
    }
  }
  if (offer.suites_size() == 0) {
    return error::code::protocol_error;
  }
  offer.add_versions(2);
  return {};
}

}  // namespace

bool endpoint_keyring::active() const
{
  const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
  return now >= 0 && m_not_before <= static_cast<std::uint64_t>(now) && static_cast<std::uint64_t>(now) < m_not_after;
}

std::error_code plan_session(const settings_client& settings, protobuf::CryptoOffer& offer)
{
  if (static_cast<bool>(settings.m_keyring) != static_cast<bool>(settings.m_server_keyring)
      || (settings.m_keyring && (settings.m_endpoint_identity || settings.m_payload_crypto || settings.m_expected_server_identity))) {
    return error::code::protocol_error;
  }
  const auto ec = make_offer(settings.m_crypto_policy, settings.m_keyring.get(), settings.m_server_keyring.get(), settings.m_expected_server_identity.get_ptr(), offer);
  if (ec || offer.suites_size() == 0) {
    return ec;
  }
  unsigned char challenge[32];
  if (RAND_bytes(challenge, sizeof(challenge)) != 1) {
    return error::code::crypto_error;
  }
  offer.set_challenge(challenge, sizeof(challenge));
  return {};
}

std::error_code plan_session(const settings_server& settings, protobuf::CryptoOffer& offer)
{
  if (settings.m_keyring && (settings.m_endpoint_identity || settings.m_payload_crypto_resolver)) {
    return error::code::protocol_error;
  }
  const auto fixed = settings.m_endpoint_identity ? public_endpoint_identity(*settings.m_endpoint_identity) : endpoint_identity_public{};
  const auto ec    = make_offer(settings.m_crypto_policy, settings.m_keyring.get(), nullptr, settings.m_endpoint_identity ? &fixed : nullptr, offer);
  if ((offer.suites_size() || settings.m_crypto_policy) && (!settings.m_require_client_proof || (!settings.m_keyring && !settings.m_payload_crypto_resolver))) {
    return error::code::client_proof_required;
  }
  return ec;
}

std::error_code accept_offer(settings_server& settings, const protobuf::CryptoOffer& server, const protobuf::ClientHello& hello, protobuf::CryptoSelection& selection)
{
  if (!hello.GetReflection()->GetUnknownFields(hello).empty() || hello.protocol_version() != protobuf::PROTOCOL_VERSION_WEBTTY_2 || selection.has_client() || !hello.has_offer()) {
    return error::code::protocol_error;
  }
  std::error_code ec;
  const auto selected = select_crypto_suite(decode_offer(server, 0), decode_offer(hello.offer(), 32), {}, ec);
  if (settings.m_keyring && !settings.m_keyring->active()) {
    return error::code::protocol_error;
  }
  if (!selected) {
    return ec == std::errc::protocol_not_supported ? error::code::unsupported_suite : error::code::protocol_error;
  }
  if (settings.m_keyring) {
    const auto& identity               = settings.m_keyring->m_identities.at(selected->m_id);
    settings.m_endpoint_identity       = identity;
    settings.m_payload_crypto_resolver = make_e2e_server_payload_crypto_resolver(identity.m_encryption);
  }
  *selection.mutable_client() = hello.offer();
  *selection.mutable_server() = server;
  selection.set_suite(static_cast<std::uint32_t>(selected->m_id));
  return {};
}

std::error_code accept_selection(settings_client& settings, const protobuf::CryptoOffer& sent, const protobuf::ServerHello& hello)
{
  if ((settings.m_crypto_policy || sent.suites_size()) && (hello.auth_requirement() != protobuf::AUTH_REQUIREMENT_CLIENT_PROOF || (!settings.m_keyring && !settings.m_payload_crypto))) {
    return error::code::server_proof_invalid;
  }
  if (sent.suites_size() == 0) {
    if (hello.protocol_version() != protobuf::PROTOCOL_VERSION_WEBTTY_1 || hello.has_selection()) {
      return error::code::server_proof_invalid;
    }
    return {};
  }
  if (hello.protocol_version() != protobuf::PROTOCOL_VERSION_WEBTTY_2 || !hello.selection().GetReflection()->GetUnknownFields(hello.selection()).empty()
      || !hello.has_selection() || sent.SerializeAsString() != hello.selection().client().SerializeAsString()) {
    return error::code::server_proof_invalid;
  }
  std::error_code ec;
  const auto selected = select_crypto_suite(decode_offer(hello.selection().server(), 0), decode_offer(sent, 32), {}, ec);
  if (!selected || hello.selection().suite() != static_cast<std::uint32_t>(selected->m_id)) {
    return error::code::server_proof_invalid;
  }
  if (settings.m_keyring) {
    if (!settings.m_keyring->active() || !settings.m_server_keyring->active()) {
      return error::code::server_proof_invalid;
    }
    settings.m_endpoint_identity        = settings.m_keyring->m_identities.at(selected->m_id);
    settings.m_expected_server_identity = public_endpoint_identity(settings.m_server_keyring->m_identities.at(selected->m_id));
  }
  return {};
}

std::error_code prepare_grant(settings_client& settings)
{
  if (!settings.m_keyring) {
    return {};
  }
  if (!settings.m_endpoint_identity || !settings.m_expected_server_identity || !settings.m_keyring->active() || !settings.m_server_keyring->active()) {
    return error::code::protocol_error;
  }
  const auto& server = *settings.m_expected_server_identity;
  const auto& local  = settings.m_endpoint_identity->m_encryption;
  e2e_payload_crypto_config config;
  config.m_key_envelope_suite = server.m_key_envelope_suite;
  config.m_payload_suite      = payload_suite_for(config.m_key_envelope_suite);
  config.m_recipients.push_back({server.m_encryption_key_id, server.m_encryption_public_key});
  config.m_recipients.push_back({local.m_key_id, local.m_public_key});
  std::error_code ec;
  settings.m_payload_crypto = make_e2e_client_payload_crypto(config, ec);
  return ec;
}

}  // namespace webtty
}  // namespace rstream
