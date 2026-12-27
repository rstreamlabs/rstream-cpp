// See LICENSE file in the project root for license information.

#include <cassert>
#include <filesystem>
#include <fstream>

#include "../../bin/webtty/bin/common/webtty_keyring.hpp"

namespace {
using namespace rstream::webtty;

nlohmann::json fixture(const std::string& name)
{
  std::ifstream in(std::filesystem::path(__FILE__).parent_path() / "fixtures" / name);
  assert(in.good());
  std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return cli::parse_identity_document(raw);
}

template <typename F>
void rejects(F fn)
{
  try {
    fn();
    assert(false);
  }
  catch (const std::runtime_error&) {
  }
}

void check_selection()
{
  const auto vectors = fixture("crypto-selection-v1.json");
  for (const auto& test : vectors) {
    const auto expected = test.value("error", std::string());
    std::vector<crypto_policy> policies;
    try {
      for (const auto& entry : test.value("policies", nlohmann::json::array())) {
        crypto_policy policy;
        policy.m_authentication = parse_post_quantum_policy(entry.value("authentication", ""));
        policy.m_key_exchange   = parse_post_quantum_policy(entry.value("keyExchange", ""));
        if (entry.contains("suites")) {
          policy.m_suites = entry.at("suites").get<std::vector<crypto_suite_id>>();
        }
        policies.push_back(policy);
      }
    }
    catch (const std::invalid_argument&) {
      assert(expected == "invalid");
      continue;
    }
    std::error_code ec;
    auto selected = select_crypto_suite(test.at("server").get<std::vector<crypto_suite_id>>(), test.at("client").get<std::vector<crypto_suite_id>>(), policies, ec);
    if (expected.empty()) {
      assert(!ec && selected && selected->m_id == test.at("selected").get<crypto_suite_id>());
      assert(selected->payload() != payload_cipher_suite::unspecified);
    }
    else {
      assert(!selected && (expected == "invalid" ? ec == std::errc::invalid_argument : ec == std::errc::protocol_not_supported));
    }
  }
}

void check_history(const std::string& name, bool revoked)
{
  constexpr std::uint64_t now = 1910000000;
  auto doc                    = fixture(name);
  const auto ring             = cli::identity_keyring::parse(doc, false);
  assert(ring.active(now) != revoked);
  assert(!ring.active(now - 1) && !ring.active(now + 3600));
  rejects([&] { ring.endpoint(now); });
  rejects([&] { cli::identity_keyring::parse(doc, true); });
  auto prefix = doc;
  prefix["history"].erase(prefix["history"].end() - 1);
  auto previous = cli::identity_keyring::parse(prefix, false);
  assert(previous.active(now) && previous.fingerprint() != ring.fingerprint());
  const auto transition = doc["history"].back()["not_before"].get<std::uint64_t>();
  assert(ring.extends(previous, transition) && !ring.extends(previous, transition - 1));
  assert(!previous.extends(ring, now) && !ring.extends(ring, now));
  auto changed                        = doc;
  changed["history"][0]["not_before"] = now - 1;
  rejects([&] { cli::identity_keyring::parse(changed, false); });
  changed                                    = doc;
  changed["history"].back()["authorization"] = doc["history"][0]["proof"];
  rejects([&] { cli::identity_keyring::parse(changed, false); });
  changed          = doc;
  changed["usage"] = "workspace";
  rejects([&] { cli::identity_keyring::parse(changed, false); });
  changed                                        = doc;
  changed["history"][0]["signing"][0]["private"] = "AA";
  rejects([&] { cli::identity_keyring::parse(changed, false); });
}

void check_composite_proof()
{
  endpoint_identity server;
  std::error_code ec;
  constexpr auto signing  = signature_suite::mldsa65_ecdsa_p384_sha512;
  constexpr auto envelope = key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm;
  generate_endpoint_identity(server, envelope, signing, ec);
  assert(!ec && server.m_signing.m_private_key.size() == 96 && server.m_signing.m_public_key.size() == 2049);
  signing_identity restored;
  signing_identity_from_private_key(restored, server.m_signing.m_private_key, ec);
  assert(!ec && restored.m_public_key == server.m_signing.m_public_key);
  server_proof_transcript transcript;
  transcript.m_transport                = "websocket";
  transcript.m_server_signing_key_id    = restored.m_key_id;
  transcript.m_server_encryption_key_id = server.m_encryption.m_key_id;
  transcript.m_server_nonce             = byte_vector(32, 0x4e);
  transcript.m_payload_suites           = {payload_cipher_suite::aes_256_gcm};
  transcript.m_key_envelope_suites      = {envelope};
  transcript.m_signature_suites         = {signing};
  byte_vector hash, proof;
  sign_webtty_server_proof_transcript(hash, proof, restored, transcript, ec);
  assert(!ec && proof.size() > 3309);
  verify_webtty_server_proof_transcript(restored.m_public_key, transcript, proof, ec);
  assert(!ec);
  for (auto index : {std::size_t(0), proof.size() - 1}) {
    auto changed = proof;
    changed[index] ^= 1;
    verify_webtty_server_proof_transcript(restored.m_public_key, transcript, changed, ec);
    assert(ec);
  }
  proof.resize(3309);
  verify_webtty_server_proof_transcript(restored.m_public_key, transcript, proof, ec);
  assert(ec);
}

}  // namespace

int main()
{
  check_selection();
  check_composite_proof();
  check_history("hybrid-js.json", true);
  check_history("keyring-public-v2.json", false);
  check_history("keyring-js-v2.json", true);
  rejects([] { cli::parse_identity_document(R"({"id":"a","id":"b"})"); });
  rejects([] { cli::parse_identity_document(std::string(cli::max_identity_size + 1, ' ')); });
}
