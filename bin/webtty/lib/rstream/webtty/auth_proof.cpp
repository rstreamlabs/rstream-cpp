// See LICENSE file in the project root for license information.

#include <algorithm>
#include <array>
#include <cctype>
#include <memory>

#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/sha.h>
#include <openssl/x509.h>

#include "crypto_provider.hpp"
#include "error.hpp"
#include "negotiation.hpp"
#include "webtty.hpp"

namespace rstream {
namespace webtty {

namespace {

constexpr const char* client_auth_transcript_domain = "rstream-webtty-client-auth-v1";
constexpr const char* server_auth_transcript_domain = "rstream-webtty-server-auth-v1";
constexpr const char* signing_key_id_domain         = "rstream-webtty-signing-key-id-v1";

struct evp_pkey_deleter {
  void operator()(EVP_PKEY* value) const
  {
    EVP_PKEY_free(value);
  }
};

struct evp_pkey_ctx_deleter {
  void operator()(EVP_PKEY_CTX* value) const
  {
    EVP_PKEY_CTX_free(value);
  }
};

struct evp_md_ctx_deleter {
  void operator()(EVP_MD_CTX* value) const
  {
    EVP_MD_CTX_free(value);
  }
};

using evp_pkey_ptr     = std::unique_ptr<EVP_PKEY, evp_pkey_deleter>;
using evp_pkey_ctx_ptr = std::unique_ptr<EVP_PKEY_CTX, evp_pkey_ctx_deleter>;
using evp_md_ctx_ptr   = std::unique_ptr<EVP_MD_CTX, evp_md_ctx_deleter>;

const unsigned char* data_ptr(const byte_vector& value)
{
  return value.empty() ? nullptr : value.data();
}

void append(byte_vector& dst, const byte_vector& src)
{
  dst.insert(dst.end(), src.begin(), src.end());
}

std::string trim_copy(const std::string& value)
{
  auto begin = value.begin();
  auto end   = value.end();
  while (begin != end && std::isspace(static_cast<unsigned char>(*begin))) {
    ++begin;
  }
  while (begin != end) {
    auto last = end;
    --last;
    if (!std::isspace(static_cast<unsigned char>(*last))) {
      break;
    }
    end = last;
  }
  return std::string(begin, end);
}

byte_vector bytes_from_string(const std::string& value)
{
  return byte_vector(value.begin(), value.end());
}

byte_vector be32(std::uint32_t value)
{
  return {
      static_cast<unsigned char>((value >> 24) & 0xff),
      static_cast<unsigned char>((value >> 16) & 0xff),
      static_cast<unsigned char>((value >> 8) & 0xff),
      static_cast<unsigned char>(value & 0xff),
  };
}

void append_uint32(byte_vector& dst, std::uint32_t value)
{
  append(dst, be32(value));
}

void append_length_prefixed(byte_vector& dst, const byte_vector& value)
{
  append_uint32(dst, static_cast<std::uint32_t>(value.size()));
  append(dst, value);
}

void append_length_prefixed(byte_vector& dst, const std::string& value)
{
  append_length_prefixed(dst, bytes_from_string(value));
}

void append_length_prefixed_string(byte_vector& dst, const std::string& value)
{
  append_length_prefixed(dst, trim_copy(value));
}

std::uint32_t payload_suite_code(payload_cipher_suite suite, std::error_code& error_code)
{
  switch (suite) {
    case payload_cipher_suite::aes_256_gcm:
      return 1;
    case payload_cipher_suite::aes_256_gcm_random_nonce:
      return 3;
    case payload_cipher_suite::chacha20_poly1305:
      return 2;
    default:
      error_code = error::code::crypto_error;
      return 0;
  }
}

std::uint32_t key_envelope_suite_code(key_envelope_suite suite, std::error_code& error_code)
{
  switch (suite) {
    case key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm:
      return 1;
    case key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce:
      return 3;
    case key_envelope_suite::hpke_x25519_hkdf_sha256_chacha20_poly1305:
      return 2;
    case key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm:
      return 4;
    default:
      error_code = error::code::crypto_error;
      return 0;
  }
}

std::uint32_t signature_suite_code(signature_suite suite, std::error_code& error_code)
{
  switch (suite) {
    case signature_suite::mldsa65_ecdsa_p384_sha512:
      return 2;
    case signature_suite::ecdsa_p384_sha384:
      return 3;
    case signature_suite::ecdsa_p256_sha256:
      return 1;
    default:
      error_code = error::code::crypto_error;
      return 0;
  }
}

std::uint32_t protocol_version_code(protocol_version version, std::error_code& error_code)
{
  switch (version) {
    case protocol_version::webtty_2:
      return 2;
    case protocol_version::webtty_1:
      return 1;
    default:
      error_code = error::code::protocol_error;
      return 0;
  }
}

std::uint32_t auth_requirement_code(auth_requirement requirement, std::error_code& error_code)
{
  switch (requirement) {
    case auth_requirement::none:
      return 1;
    case auth_requirement::client_proof:
      return 2;
    default:
      error_code = error::code::protocol_error;
      return 0;
  }
}

void append_payload_suites(byte_vector& dst, const std::vector<payload_cipher_suite>& values, std::error_code& error_code)
{
  append_uint32(dst, static_cast<std::uint32_t>(values.size()));
  for (auto value : values) {
    append_uint32(dst, payload_suite_code(value, error_code));
  }
}

void append_key_envelope_suites(byte_vector& dst, const std::vector<key_envelope_suite>& values, std::error_code& error_code)
{
  append_uint32(dst, static_cast<std::uint32_t>(values.size()));
  for (auto value : values) {
    append_uint32(dst, key_envelope_suite_code(value, error_code));
  }
}

void append_signature_suites(byte_vector& dst, const std::vector<signature_suite>& values, std::error_code& error_code)
{
  append_uint32(dst, static_cast<std::uint32_t>(values.size()));
  for (auto value : values) {
    append_uint32(dst, signature_suite_code(value, error_code));
  }
}

void sha256(byte_vector& dst, const byte_vector& input)
{
  std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
  SHA256(data_ptr(input), input.size(), digest.data());
  dst.assign(digest.begin(), digest.end());
}

void sha256(byte_vector& dst, const std::string& domain, const byte_vector& input)
{
  evp_md_ctx_ptr ctx(EVP_MD_CTX_new());
  std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
  unsigned int digest_size = 0;
  if (!ctx || EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) != 1 || EVP_DigestUpdate(ctx.get(), domain.data(), domain.size()) != 1) {
    dst.clear();
    return;
  }
  if (!input.empty() && EVP_DigestUpdate(ctx.get(), input.data(), input.size()) != 1) {
    dst.clear();
    return;
  }
  if (EVP_DigestFinal_ex(ctx.get(), digest.data(), &digest_size) != 1 || digest_size != SHA256_DIGEST_LENGTH) {
    dst.clear();
    return;
  }
  dst.assign(digest.begin(), digest.end());
}

evp_pkey_ptr generate_ec_key(int curve, std::error_code& error_code)
{
  evp_pkey_ctx_ptr ctx(EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr));
  if (!ctx || EVP_PKEY_keygen_init(ctx.get()) <= 0 || EVP_PKEY_CTX_set_ec_paramgen_curve_nid(ctx.get(), curve) <= 0) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  EVP_PKEY* raw = nullptr;
  if (EVP_PKEY_keygen(ctx.get(), &raw) <= 0 || raw == nullptr) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  return evp_pkey_ptr(raw);
}

byte_vector marshal_public_key_der(EVP_PKEY* key, std::error_code& error_code)
{
  if (key == nullptr) {
    error_code = error::code::crypto_error;
    return {};
  }
  int size = i2d_PUBKEY(key, nullptr);
  if (size <= 0) {
    error_code = error::code::crypto_error;
    return {};
  }
  byte_vector out(static_cast<std::size_t>(size));
  unsigned char* cursor = out.data();
  if (i2d_PUBKEY(key, &cursor) != size) {
    error_code = error::code::crypto_error;
    return {};
  }
  return out;
}

byte_vector marshal_private_key_der(EVP_PKEY* key, std::error_code& error_code)
{
  if (key == nullptr) {
    error_code = error::code::crypto_error;
    return {};
  }
  std::unique_ptr<PKCS8_PRIV_KEY_INFO, decltype(&PKCS8_PRIV_KEY_INFO_free)> info(EVP_PKEY2PKCS8(key), PKCS8_PRIV_KEY_INFO_free);
  int size = info ? i2d_PKCS8_PRIV_KEY_INFO(info.get(), nullptr) : 0;
  if (size <= 0) {
    error_code = error::code::crypto_error;
    return {};
  }
  byte_vector out(static_cast<std::size_t>(size));
  unsigned char* cursor = out.data();
  if (i2d_PKCS8_PRIV_KEY_INFO(info.get(), &cursor) != size) {
    error_code = error::code::crypto_error;
    return {};
  }
  return out;
}

int signing_curve(EVP_PKEY* key)
{
  if (!key || EVP_PKEY_id(key) != EVP_PKEY_EC) {
    return NID_undef;
  }
#if defined(LIBRESSL_VERSION_NUMBER)
  const auto* ec = EVP_PKEY_get0_EC_KEY(key);
  return ec ? EC_GROUP_get_curve_name(EC_KEY_get0_group(ec)) : NID_undef;
#else
  char name[80] = {};
  return EVP_PKEY_get_group_name(key, name, sizeof(name), nullptr) == 1 ? OBJ_txt2nid(name) : NID_undef;
#endif
}

const EVP_MD* signing_digest(EVP_PKEY* key)
{
  switch (signing_curve(key)) {
    case NID_X9_62_prime256v1:
      return EVP_sha256();
    case NID_secp384r1:
      return EVP_sha384();
    default:
      return nullptr;
  }
}

void proof_hash(byte_vector& dst, const byte_vector& message, signature_suite suite)
{
  if (suite == signature_suite::ecdsa_p384_sha384) {
    dst.resize(SHA384_DIGEST_LENGTH);
    SHA384(data_ptr(message), message.size(), dst.data());
  }
  else {
    sha256(dst, message);
  }
}

evp_pkey_ptr parse_private_key_der(const byte_vector& der, std::error_code& error_code)
{
  if (der.empty()) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  const unsigned char* cursor = der.data();
  EVP_PKEY* raw               = d2i_AutoPrivateKey(nullptr, &cursor, static_cast<long>(der.size()));
  if (raw == nullptr || cursor != der.data() + der.size()) {
    if (raw != nullptr) {
      EVP_PKEY_free(raw);
    }
    error_code = error::code::crypto_error;
    return nullptr;
  }
  evp_pkey_ptr key(raw);
  if (!signing_digest(key.get())) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  return key;
}

evp_pkey_ptr parse_public_key_der(const byte_vector& der, std::error_code& error_code)
{
  if (der.empty()) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  const unsigned char* cursor = der.data();
  EVP_PKEY* raw               = d2i_PUBKEY(nullptr, &cursor, static_cast<long>(der.size()));
  if (raw == nullptr || cursor != der.data() + der.size()) {
    if (raw != nullptr) {
      EVP_PKEY_free(raw);
    }
    error_code = error::code::crypto_error;
    return nullptr;
  }
  evp_pkey_ptr key(raw);
  if (!signing_digest(key.get())) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  return key;
}

constexpr std::size_t composite_private_size    = 96;
constexpr std::size_t composite_public_size     = 2049;
constexpr std::size_t composite_signature_limit = 3413;

void sign_digest(byte_vector& signature, const signing_identity& identity, const byte_vector& digest, std::error_code& error_code)
{
  signature.clear();
  if (digest.size() != (signing_suite_for(identity.m_public_key) == signature_suite::ecdsa_p384_sha384 ? SHA384_DIGEST_LENGTH : SHA256_DIGEST_LENGTH)) {
    error_code = error::code::crypto_error;
    return;
  }
  if (identity.m_public_key.size() == composite_public_size) {
    signature.resize(composite_signature_limit);
    const auto size = crypto_provider::rstream_webtty_composite_sign(crypto_provider::read(identity.m_private_key), crypto_provider::read(identity.m_public_key), crypto_provider::read(digest), crypto_provider::write(signature));
    if (size <= 0 || static_cast<std::size_t>(size) > signature.size()) {
      error_code = error::code::crypto_error;
      signature.clear();
      return;
    }
    signature.resize(static_cast<std::size_t>(size));
    return;
  }
  auto key = parse_private_key_der(identity.m_private_key, error_code);
  if (error_code) {
    return;
  }
  if (marshal_public_key_der(key.get(), error_code) != identity.m_public_key || error_code) {
    error_code = error::code::crypto_error;
    return;
  }
  evp_pkey_ctx_ptr ctx(EVP_PKEY_CTX_new(key.get(), nullptr));
  if (!ctx || EVP_PKEY_sign_init(ctx.get()) <= 0 || digest.size() != static_cast<std::size_t>(EVP_MD_size(signing_digest(key.get()))) || EVP_PKEY_CTX_set_signature_md(ctx.get(), signing_digest(key.get())) <= 0) {
    error_code = error::code::crypto_error;
    return;
  }
  std::size_t size = 0;
  if (EVP_PKEY_sign(ctx.get(), nullptr, &size, digest.data(), digest.size()) <= 0 || size == 0) {
    error_code = error::code::crypto_error;
    return;
  }
  signature.resize(size);
  if (EVP_PKEY_sign(ctx.get(), signature.data(), &size, digest.data(), digest.size()) <= 0) {
    error_code = error::code::crypto_error;
    return;
  }
  signature.resize(size);
}

void verify_digest_signature(const byte_vector& public_key, const byte_vector& digest, const byte_vector& signature, std::error_code& error_code)
{
  if (public_key.size() == composite_public_size) {
    if (!crypto_provider::rstream_webtty_composite_verify(crypto_provider::read(public_key), crypto_provider::read(digest), crypto_provider::read(signature))) {
      error_code = error::code::crypto_error;
    }
    return;
  }
  if (signature.empty()) {
    error_code = error::code::crypto_error;
    return;
  }
  auto key = parse_public_key_der(public_key, error_code);
  if (error_code) {
    return;
  }
  evp_pkey_ctx_ptr ctx(EVP_PKEY_CTX_new(key.get(), nullptr));
  if (!ctx || EVP_PKEY_verify_init(ctx.get()) <= 0 || digest.size() != static_cast<std::size_t>(EVP_MD_size(signing_digest(key.get()))) || EVP_PKEY_CTX_set_signature_md(ctx.get(), signing_digest(key.get())) <= 0) {
    error_code = error::code::crypto_error;
    return;
  }
  if (EVP_PKEY_verify(ctx.get(), signature.data(), signature.size(), digest.data(), digest.size()) != 1) {
    error_code = error::code::crypto_error;
  }
}

byte_vector p1363_signature_to_der(const byte_vector& signature, int width)
{
  if (signature.size() != 2 * static_cast<std::size_t>(width)) {
    return {};
  }
  std::unique_ptr<BIGNUM, decltype(&BN_free)> r(BN_bin2bn(signature.data(), width, nullptr), BN_free);
  std::unique_ptr<BIGNUM, decltype(&BN_free)> s(BN_bin2bn(signature.data() + width, width, nullptr), BN_free);
  std::unique_ptr<ECDSA_SIG, decltype(&ECDSA_SIG_free)> parsed(ECDSA_SIG_new(), ECDSA_SIG_free);
  if (!r || !s || !parsed || ECDSA_SIG_set0(parsed.get(), r.get(), s.get()) != 1) {
    return {};
  }
  r.release();
  s.release();
  auto size = i2d_ECDSA_SIG(parsed.get(), nullptr);
  if (size <= 0 || size > 2 * width + 8) {
    return {};
  }
  byte_vector der(static_cast<std::size_t>(size));
  auto cursor = der.data();
  if (i2d_ECDSA_SIG(parsed.get(), &cursor) != size) {
    return {};
  }
  return der;
}

}  // namespace

byte_vector negotiation_digest(const protobuf::CryptoSelection& selection)
{
  byte_vector data;
  append_length_prefixed(data, std::string("rstream-webtty-negotiation-v2"));
  for (const auto* offer : {&selection.client(), &selection.server()}) {
    for (const auto* values : {&offer->versions(), &offer->suites()}) {
      append_uint32(data, static_cast<std::uint32_t>(values->size()));
      for (const auto id : *values) {
        append_uint32(data, id);
      }
    }
    append_length_prefixed(data, offer->key_exchange());
    append_length_prefixed(data, offer->authentication());
    append_length_prefixed(data, offer->challenge());
  }
  append_uint32(data, selection.suite());
  byte_vector digest;
  sha256(digest, data);
  return digest;
}

void hash_webtty_client_proof_transcript(byte_vector& dst, const client_proof_transcript& transcript, std::error_code& error_code, signature_suite suite)
{
  dst.clear();
  byte_vector canonical;
  append_length_prefixed(canonical, client_auth_transcript_domain);
  append_uint32(canonical, protocol_version_code(transcript.m_protocol_version, error_code));
  append_length_prefixed_string(canonical, transcript.m_transport);
  append_length_prefixed_string(canonical, transcript.m_workspace_id);
  append_length_prefixed_string(canonical, transcript.m_project_id);
  append_length_prefixed_string(canonical, transcript.m_server_id);
  append_length_prefixed_string(canonical, transcript.m_session_id);
  append_length_prefixed(canonical, transcript.m_server_signing_key_id);
  append_length_prefixed(canonical, transcript.m_server_encryption_key_id);
  append_length_prefixed(canonical, transcript.m_server_nonce);
  append_uint32(canonical, auth_requirement_code(transcript.m_auth_requirement, error_code));
  append_uint32(canonical, payload_suite_code(transcript.m_payload_suite, error_code));
  append_uint32(canonical, key_envelope_suite_code(transcript.m_key_envelope_suite, error_code));
  append_length_prefixed(canonical, transcript.m_session_key_grant_hash);
  append_length_prefixed(canonical, transcript.m_command_config_hash);
  append_length_prefixed(canonical, transcript.m_attach_grant_hash);
  append_length_prefixed_string(canonical, transcript.m_requested_role);
  append_length_prefixed_string(canonical, transcript.m_client_principal_id);
  append_length_prefixed(canonical, transcript.m_client_signing_key_id);
  append_length_prefixed(canonical, transcript.m_client_credential_hash);
  append_length_prefixed_string(canonical, transcript.m_issued_at);
  append_length_prefixed_string(canonical, transcript.m_expires_at);
  if (transcript.m_protocol_version == protocol_version::webtty_2) {
    append_length_prefixed(canonical, transcript.m_negotiation_hash);
    append_length_prefixed_string(canonical, transcript.m_client_device_id);
    append_length_prefixed_string(canonical, transcript.m_client_browser_id);
  }
  if (error_code) {
    return;
  }
  proof_hash(dst, canonical, suite);
}

void hash_webtty_server_proof_transcript(byte_vector& dst, const server_proof_transcript& transcript, std::error_code& error_code, signature_suite suite)
{
  dst.clear();
  byte_vector canonical;
  append_length_prefixed(canonical, server_auth_transcript_domain);
  append_uint32(canonical, protocol_version_code(transcript.m_protocol_version, error_code));
  append_length_prefixed_string(canonical, transcript.m_transport);
  append_length_prefixed_string(canonical, transcript.m_workspace_id);
  append_length_prefixed_string(canonical, transcript.m_project_id);
  append_length_prefixed_string(canonical, transcript.m_server_id);
  append_length_prefixed_string(canonical, transcript.m_session_id);
  append_length_prefixed(canonical, transcript.m_server_signing_key_id);
  append_length_prefixed(canonical, transcript.m_server_encryption_key_id);
  append_length_prefixed(canonical, transcript.m_server_nonce);
  append_uint32(canonical, auth_requirement_code(transcript.m_auth_requirement, error_code));
  append_payload_suites(canonical, transcript.m_payload_suites, error_code);
  append_key_envelope_suites(canonical, transcript.m_key_envelope_suites, error_code);
  append_signature_suites(canonical, transcript.m_signature_suites, error_code);
  if (transcript.m_protocol_version == protocol_version::webtty_2) {
    append_length_prefixed(canonical, transcript.m_negotiation_hash);
  }
  if (error_code) {
    return;
  }
  proof_hash(dst, canonical, suite);
}

signature_suite signing_suite_for(const byte_vector& public_key)
{
  if (public_key.size() == composite_public_size) {
    return signature_suite::mldsa65_ecdsa_p384_sha512;
  }
  std::error_code ec;
  const auto key = parse_public_key_der(public_key, ec);
  if (ec) {
    return {};
  }
  return signing_curve(key.get()) == NID_secp384r1 ? signature_suite::ecdsa_p384_sha384 : signature_suite::ecdsa_p256_sha256;
}

void sign_webtty_digest(byte_vector& signature, const signing_identity& identity, const byte_vector& digest, std::error_code& error_code)
{
  error_code.clear();
  sign_digest(signature, identity, digest, error_code);
}

void generate_endpoint_identity(endpoint_identity& dst, std::error_code& error_code)
{
  generate_endpoint_identity(dst, key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm, signature_suite::mldsa65_ecdsa_p384_sha512, error_code);
}

void generate_endpoint_identity(endpoint_identity& dst, key_envelope_suite suite, std::error_code& error_code)
{
  generate_endpoint_identity(dst, suite, signature_suite::ecdsa_p256_sha256, error_code);
}

void generate_endpoint_identity(endpoint_identity& dst, key_envelope_suite suite, signature_suite signing, std::error_code& error_code)
{
  error_code.clear();
  generate_e2e_identity(dst.m_encryption, suite, error_code);
  if (error_code) {
    return;
  }
  if (signing == signature_suite::mldsa65_ecdsa_p384_sha512) {
    byte_vector secret(composite_private_size);
    if (!crypto_provider::rstream_webtty_composite_generate(crypto_provider::write(secret))) {
      error_code = error::code::crypto_error;
    }
    else {
      signing_identity_from_private_key(dst.m_signing, secret, error_code);
    }
    OPENSSL_cleanse(secret.data(), secret.size());
    return;
  }
  if (signing != signature_suite::ecdsa_p256_sha256 && signing != signature_suite::ecdsa_p384_sha384) {
    error_code = error::code::crypto_error;
    return;
  }
  auto key = generate_ec_key(signing == signature_suite::ecdsa_p384_sha384 ? NID_secp384r1 : NID_X9_62_prime256v1, error_code);
  if (error_code) {
    return;
  }
  dst.m_signing.m_public_key  = marshal_public_key_der(key.get(), error_code);
  dst.m_signing.m_private_key = marshal_private_key_der(key.get(), error_code);
  if (error_code) {
    return;
  }
  signing_key_id(dst.m_signing.m_key_id, dst.m_signing.m_public_key, error_code);
}

void signing_identity_from_private_key(signing_identity& dst, const byte_vector& private_key, std::error_code& error_code)
{
  error_code.clear();
  if (private_key.size() == composite_private_size) {
    byte_vector public_key(composite_public_size);
    if (!crypto_provider::rstream_webtty_composite_public(crypto_provider::read(private_key), crypto_provider::write(public_key))) {
      error_code = error::code::crypto_error;
      return;
    }
    dst.m_public_key  = std::move(public_key);
    dst.m_private_key = private_key;
    signing_key_id(dst.m_key_id, dst.m_public_key, error_code);
    return;
  }
  auto key = parse_private_key_der(private_key, error_code);
  if (error_code) {
    return;
  }
  dst.m_private_key = private_key;
  dst.m_public_key  = marshal_public_key_der(key.get(), error_code);
  if (error_code) {
    return;
  }
  signing_key_id(dst.m_key_id, dst.m_public_key, error_code);
}

void signing_key_id(byte_vector& dst, const byte_vector& public_key, std::error_code& error_code)
{
  error_code.clear();
  if (public_key.empty()) {
    error_code = error::code::crypto_error;
    return;
  }
  if (public_key.size() == composite_public_size) {
    if (!crypto_provider::rstream_webtty_composite_validate(crypto_provider::read(public_key))) {
      error_code = error::code::crypto_error;
      return;
    }
  }
  else if (!parse_public_key_der(public_key, error_code)) {
    return;
  }
  sha256(dst, signing_key_id_domain, public_key);
}

endpoint_identity_public public_endpoint_identity(const endpoint_identity& identity)
{
  endpoint_identity_public out;
  out.m_key_envelope_suite    = identity.m_encryption.m_key_envelope_suite;
  out.m_encryption_key_id     = identity.m_encryption.m_key_id;
  out.m_encryption_public_key = identity.m_encryption.m_public_key;
  out.m_signing_key_id        = identity.m_signing.m_key_id;
  out.m_signing_public_key    = identity.m_signing.m_public_key;
  return out;
}

void sign_webtty_client_proof_transcript(byte_vector& transcript_hash, byte_vector& signature, const signing_identity& identity, const client_proof_transcript& transcript, std::error_code& error_code)
{
  hash_webtty_client_proof_transcript(transcript_hash, transcript, error_code, signing_suite_for(identity.m_public_key));
  if (error_code) {
    return;
  }
  sign_digest(signature, identity, transcript_hash, error_code);
}

void sign_webtty_server_proof_transcript(byte_vector& transcript_hash, byte_vector& signature, const signing_identity& identity, const server_proof_transcript& transcript, std::error_code& error_code)
{
  hash_webtty_server_proof_transcript(transcript_hash, transcript, error_code, signing_suite_for(identity.m_public_key));
  if (error_code) {
    return;
  }
  sign_digest(signature, identity, transcript_hash, error_code);
}

void verify_webtty_message(const byte_vector& public_key, const byte_vector& message, const byte_vector& signature, std::error_code& error_code)
{
  error_code.clear();
  byte_vector hash;
  proof_hash(hash, message, signing_suite_for(public_key));
  verify_digest_signature(public_key, hash, signature, error_code);
}

void verify_p256_der_signature(const byte_vector& public_key, const byte_vector& message, const byte_vector& signature, std::error_code& error_code)
{
  if (signing_suite_for(public_key) != signature_suite::ecdsa_p256_sha256) {
    error_code = error::code::crypto_error;
    return;
  }
  verify_webtty_message(public_key, message, signature, error_code);
}

void verify_workspace_signature(const byte_vector& public_key, const byte_vector& message, const byte_vector& signature, std::error_code& error_code)
{
  if (signing_suite_for(public_key) == signature_suite::ecdsa_p384_sha384) {
    verify_webtty_message(public_key, message, signature, error_code);
    if (error_code && signature.size() == 96) {
      auto der = p1363_signature_to_der(signature, 48);
      if (!der.empty()) {
        verify_webtty_message(public_key, message, der, error_code);
      }
    }
    return;
  }
  if (public_key.size() != composite_public_size) {
    verify_p256_sha256_signature(public_key, message, signature, error_code);
    return;
  }
  error_code.clear();
  if (!crypto_provider::rstream_workspace_composite_verify(crypto_provider::read(public_key), crypto_provider::read(message), crypto_provider::read(signature))) {
    error_code = error::code::crypto_error;
  }
}

void verify_p256_sha256_signature(const byte_vector& public_key, const byte_vector& message, const byte_vector& signature, std::error_code& error_code)
{
  verify_p256_der_signature(public_key, message, signature, error_code);
  if (error_code && signature.size() == 64) {
    auto der = p1363_signature_to_der(signature, 32);
    if (!der.empty()) {
      error_code.clear();
      verify_p256_der_signature(public_key, message, der, error_code);
    }
  }
}

void verify_webtty_client_proof_transcript(const byte_vector& public_key, const client_proof_transcript& transcript, const byte_vector& signature, std::error_code& error_code)
{
  byte_vector digest;
  hash_webtty_client_proof_transcript(digest, transcript, error_code, signing_suite_for(public_key));
  if (error_code) {
    return;
  }
  verify_digest_signature(public_key, digest, signature, error_code);
}

void verify_webtty_server_proof_transcript(const byte_vector& public_key, const server_proof_transcript& transcript, const byte_vector& signature, std::error_code& error_code)
{
  byte_vector digest;
  hash_webtty_server_proof_transcript(digest, transcript, error_code, signing_suite_for(public_key));
  if (error_code) {
    return;
  }
  verify_digest_signature(public_key, digest, signature, error_code);
}

}  // namespace webtty
}  // namespace rstream
