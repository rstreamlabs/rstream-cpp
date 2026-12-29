// See LICENSE file in the project root for license information.

#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <memory>
#include <thread>

#include <rstream/webtty/error.hpp>

#include "../../bin/webtty/bin/common/webtty_keyring.hpp"
#include "../../bin/webtty/lib/rstream/webtty/negotiation.hpp"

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

void check_key_id_order()
{
  const std::vector<byte_vector> ids{{}, {0}, {0, 0}, {0, 1}, {0, 255}, {1}, {127}, {128}, {255}};
  const detail::key_id_less less;
  for (std::size_t i = 0; i < ids.size(); ++i) {
    for (std::size_t j = 0; j < ids.size(); ++j) {
      assert(less(ids[i], ids[j]) == (i < j));
    }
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

void check_negotiation()
{
  protobuf::CryptoOffer offer;
  offer.add_versions(2);
  offer.add_suites(1);
  offer.add_suites(4);
  offer.set_authentication("preferred");
  offer.set_key_exchange("preferred");
  protobuf::ClientHello client;
  client.set_protocol_version(protobuf::PROTOCOL_VERSION_WEBTTY_2);
  *client.mutable_offer() = offer;
  client.mutable_offer()->set_challenge(std::string(32, 'a'));
  settings_server server{};
  protobuf::CryptoSelection selection;
  auto other = client;
  other.mutable_offer()->clear_suites();
  other.mutable_offer()->add_suites(7);
  assert(accept_offer(server, offer, other, selection) == error::code::unsupported_suite);
  assert(!selection.has_client() && !selection.has_server() && selection.suite() == 0);

  settings_server expired{};
  expired.m_keyring = std::make_shared<endpoint_keyring>();
  assert(accept_offer(expired, offer, other, selection) == error::code::protocol_error);
  other.mutable_offer()->add_suites(7);
  assert(accept_offer(server, offer, other, selection) == error::code::protocol_error);
  assert(!selection.has_client() && !selection.has_server() && selection.suite() == 0);

  assert(!accept_offer(server, offer, client, selection));
  assert(selection.suite() == 4);
  assert(accept_offer(server, offer, client, selection));
  protobuf::ServerHello hello;
  hello.set_protocol_version(protobuf::PROTOCOL_VERSION_WEBTTY_2);
  hello.set_auth_requirement(protobuf::AUTH_REQUIREMENT_CLIENT_PROOF);
  *hello.mutable_selection() = selection;
  settings_client settings{};
  endpoint_identity recipient;
  std::error_code ec;
  generate_endpoint_identity(recipient, ec);
  assert(!ec);
  e2e_payload_crypto_config config;
  config.m_key_envelope_suite = recipient.m_encryption.m_key_envelope_suite;
  config.m_payload_suite      = payload_suite_for(config.m_key_envelope_suite);
  config.m_recipients.push_back({recipient.m_encryption.m_key_id, recipient.m_encryption.m_public_key});
  settings.m_payload_crypto = make_e2e_client_payload_crypto(config, ec);
  assert(!ec && !accept_selection(settings, client.offer(), hello));
  const auto reject = [&](auto change) {
    auto modified = hello;
    change(modified);
    assert(accept_selection(settings, client.offer(), modified));
  };
  reject([](auto& h) { h.mutable_selection()->set_suite(1); });
  reject([](auto& h) { h.set_protocol_version(protobuf::PROTOCOL_VERSION_WEBTTY_1); });
  reject([](auto& h) { h.set_auth_requirement(protobuf::AUTH_REQUIREMENT_NONE); });
  reject([](auto& h) { h.mutable_selection()->mutable_server()->add_suites(4); });
  reject([](auto& h) { h.mutable_selection()->mutable_client()->set_challenge(std::string(32, 'b')); });
  reject([](auto& h) { h.mutable_selection()->mutable_server()->set_authentication("disabled"); });
  reject([](auto& h) { h.mutable_selection()->mutable_server()->set_key_exchange("unknown"); });
  reject([](auto& h) { h.mutable_selection()->mutable_server()->add_versions(1); });
  reject([](auto& h) { h.mutable_selection()->mutable_server()->add_suites(99); });
  reject([](auto& h) { h.clear_selection(); });
  settings.m_crypto_policy = crypto_policy{};
  protobuf::ServerHello legacy;
  legacy.set_protocol_version(protobuf::PROTOCOL_VERSION_WEBTTY_1);
  legacy.set_auth_requirement(protobuf::AUTH_REQUIREMENT_NONE);
  assert(accept_selection(settings, {}, legacy));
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

void check_workspace_p384()
{
  const auto doc     = fixture("workspace-p384.json");
  const auto read    = [&](const char* field) { return cli::base64url_decode(doc.at(field).get<std::string>(), 0, field); };
  const auto key     = read("public");
  const auto message = read("message");
  std::error_code ec;
  for (const auto* field : {"der", "raw"}) {
    auto signature = read(field);
    verify_workspace_signature(key, message, signature, ec);
    assert(!ec);
    verify_p256_sha256_signature(key, message, signature, ec);
    assert(ec);
    signature.back() ^= 1;
    verify_workspace_signature(key, message, signature, ec);
    assert(ec);
  }
}

void check_three_signers()
{
  const auto doc  = fixture("three-signers-go.json");
  const auto ring = cli::identity_keyring::parse(doc, false);
  assert(ring.active(doc["history"][0]["not_before"].get<std::uint64_t>()));
  const auto& keys     = doc["history"][0]["signing"];
  const auto composite = cli::keyring_detail::bytes(keys[0], "public");
  auto classical       = cli::keyring_detail::bytes(keys[1], "public");
  std::copy(composite.end() - 97, composite.end(), classical.end() - 97);
  const auto hybrid = signature_suite::mldsa65_ecdsa_p384_sha512;
  const auto ecdsa  = signature_suite::ecdsa_p384_sha384;
  cli::keyring_detail::verifier first{};
  first.check_signing_role(hybrid, composite);
  first.check_signing_role(hybrid, composite);
  rejects([&] { first.check_signing_role(ecdsa, classical); });
  cli::keyring_detail::verifier second{};
  second.check_signing_role(ecdsa, classical);
  rejects([&] { second.check_signing_role(hybrid, composite); });
  for (const auto* field : {"secondary_proof", "tertiary_proof"}) {
    auto changed = doc;
    changed["history"][0].erase(field);
    rejects([&] { cli::identity_keyring::parse(changed, false); });
  }
  auto changed                            = doc;
  changed["history"][0]["tertiary_proof"] = doc["history"][0]["secondary_proof"];
  rejects([&] { cli::identity_keyring::parse(changed, false); });
  changed                                          = doc;
  changed["history"][0]["signing"][1]["algorithm"] = 1;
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
  check_key_id_order();
  check_selection();
  check_negotiation();
  check_workspace_p384();
  check_three_signers();
  check_composite_proof();
  std::thread worker(check_composite_proof);
  worker.join();
  check_history("selective-go.json", false);
  auto changed = fixture("selective-go.json");
  changed["history"].back().erase("revoked_id");
  rejects([&] { cli::identity_keyring::parse(changed, false); });
  check_history("hybrid-js.json", true);
  check_history("keyring-public-v2.json", false);
  check_history("keyring-js-v2.json", true);
  rejects([] { cli::parse_identity_document(R"({"id":"a","id":"b"})"); });
  rejects([] { cli::parse_identity_document(std::string(cli::max_identity_size + 1, ' ')); });
}
