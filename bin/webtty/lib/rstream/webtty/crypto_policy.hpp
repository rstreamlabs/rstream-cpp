// See LICENSE file in the project root for license information.

#pragma once

#include <optional>

#include "webtty.hpp"

namespace rstream {
namespace webtty {

enum class crypto_suite_id : std::uint32_t {
  x25519_p256      = 1,
  p256_p256        = 2,
  xwing_p256       = 3,
  xwing_composite  = 4,
  x25519_composite = 5,
  p256_composite   = 6
};

enum class post_quantum_policy {
  preferred,
  required,
  disabled
};

struct crypto_policy {
  post_quantum_policy m_key_exchange   = post_quantum_policy::preferred;
  post_quantum_policy m_authentication = post_quantum_policy::preferred;
  std::optional<std::vector<crypto_suite_id>> m_suites;
};

struct crypto_suite {
  crypto_suite_id m_id;
  key_envelope_suite m_envelope;
  signature_suite m_signature;
  bool m_hybrid_exchange;
  bool m_hybrid_authentication;

  payload_cipher_suite payload() const
  {
    return payload_suite_for(m_envelope);
  }
};

post_quantum_policy parse_post_quantum_policy(const std::string& value);
std::vector<crypto_suite> crypto_suites();
std::optional<crypto_suite> select_crypto_suite(const std::vector<crypto_suite_id>& server, const std::vector<crypto_suite_id>& client, const std::vector<crypto_policy>& policies, std::error_code& error_code);

}  // namespace webtty
}  // namespace rstream
