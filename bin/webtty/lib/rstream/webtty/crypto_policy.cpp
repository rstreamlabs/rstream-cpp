// See LICENSE file in the project root for license information.

#include "crypto_policy.hpp"

#include <algorithm>
#include <stdexcept>

namespace rstream {
namespace webtty {

namespace {

constexpr crypto_suite catalogue[] = {
    {crypto_suite_id::xwing_composite, key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm, signature_suite::mldsa65_ecdsa_p384_sha512, true, true},
    {crypto_suite_id::x25519_composite, key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm, signature_suite::mldsa65_ecdsa_p384_sha512, false, true},
    {crypto_suite_id::p256_composite, key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce, signature_suite::mldsa65_ecdsa_p384_sha512, false, true},
    {crypto_suite_id::xwing_p384, key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm, signature_suite::ecdsa_p384_sha384, true, false},
    {crypto_suite_id::x25519_p384, key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm, signature_suite::ecdsa_p384_sha384, false, false},
    {crypto_suite_id::p256_p384, key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce, signature_suite::ecdsa_p384_sha384, false, false},
    {crypto_suite_id::xwing_p256, key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm, signature_suite::ecdsa_p256_sha256, true, false},
    {crypto_suite_id::x25519_p256, key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm, signature_suite::ecdsa_p256_sha256, false, false},
    {crypto_suite_id::p256_p256, key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce, signature_suite::ecdsa_p256_sha256, false, false}};

const crypto_suite* lookup(crypto_suite_id id)
{
  return std::find_if(std::begin(catalogue), std::end(catalogue), [id](const auto& suite) { return suite.m_id == id; });
}

bool valid(const std::vector<crypto_suite_id>& offer)
{
  return !offer.empty() && offer.size() <= std::size(catalogue) && std::all_of(offer.begin(), offer.end(), [&](auto id) {
    return lookup(id) != std::end(catalogue) && std::count(offer.begin(), offer.end(), id) == 1;
  });
}

bool valid(post_quantum_policy rule)
{
  return rule == post_quantum_policy::preferred || rule == post_quantum_policy::required || rule == post_quantum_policy::disabled;
}

bool valid_policy(const crypto_policy& policy)
{
  return valid(policy.m_key_exchange) && valid(policy.m_authentication) && (!policy.m_suites || valid(*policy.m_suites));
}

bool allows(post_quantum_policy rule, bool hybrid)
{
  return rule == post_quantum_policy::preferred || rule == (hybrid ? post_quantum_policy::required : post_quantum_policy::disabled);
}

bool includes_suite(const std::vector<crypto_suite_id>& offer, crypto_suite_id id)
{
  return std::find(offer.begin(), offer.end(), id) != offer.end();
}

bool allows(const crypto_policy& policy, const crypto_suite& suite)
{
  return allows(policy.m_key_exchange, suite.m_hybrid_exchange) && allows(policy.m_authentication, suite.m_hybrid_authentication) && (!policy.m_suites || includes_suite(*policy.m_suites, suite.m_id));
}

int rank(const crypto_suite& suite)
{
  return (suite.m_hybrid_exchange ? 4 : 0) + (suite.m_hybrid_authentication ? 2 : 0) + (suite.m_signature == signature_suite::ecdsa_p384_sha384 ? 1 : 0);
}

}  // namespace

post_quantum_policy parse_post_quantum_policy(const std::string& value)
{
  if (value.empty() || value == "preferred") {
    return post_quantum_policy::preferred;
  }
  if (value == "required") {
    return post_quantum_policy::required;
  }
  if (value == "disabled") {
    return post_quantum_policy::disabled;
  }
  throw std::invalid_argument("invalid WebTTY post-quantum policy");
}

std::vector<crypto_suite> crypto_suites()
{
  return {std::begin(catalogue), std::end(catalogue)};
}

std::optional<crypto_suite> select_crypto_suite(const std::vector<crypto_suite_id>& server, const std::vector<crypto_suite_id>& client, const std::vector<crypto_policy>& policies, std::error_code& error_code)
{
  error_code.clear();
  if (!valid(server) || !valid(client) || !std::all_of(policies.begin(), policies.end(), valid_policy)) {
    error_code = std::make_error_code(std::errc::invalid_argument);
    return std::nullopt;
  }
  std::optional<crypto_suite> selected;
  for (auto id : server) {
    const auto& suite = *lookup(id);
    if (!includes_suite(client, id) || !std::all_of(policies.begin(), policies.end(), [&](const auto& policy) { return allows(policy, suite); })) {
      continue;
    }
    if (!selected || rank(suite) > rank(*selected)) {
      selected = suite;
    }
  }
  if (!selected) {
    error_code = std::make_error_code(std::errc::protocol_not_supported);
  }
  return selected;
}

}  // namespace webtty
}  // namespace rstream
