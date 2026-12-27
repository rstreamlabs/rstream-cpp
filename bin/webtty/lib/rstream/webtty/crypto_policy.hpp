// See LICENSE file in the project root for license information.

#pragma once

#include <optional>

#include "webtty.hpp"

namespace rstream {
namespace webtty {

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
