// See LICENSE file in the project root for license information.

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <memory>
#include <set>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include "envelope_provider.hpp"
#include "error.hpp"
#include "webtty.hpp"

namespace rstream {
namespace webtty {

namespace {

constexpr std::size_t x25519_public_key_size   = 32;
constexpr std::size_t x25519_private_key_size  = 32;
constexpr std::size_t payload_key_size         = 32;
constexpr std::size_t payload_key_id_size      = 16;
constexpr std::size_t aes_gcm_nonce_size       = 12;
constexpr std::size_t aes_gcm_tag_size         = 16;
constexpr std::uint16_t hpke_kem_x25519_sha256 = 0x0020;
constexpr std::uint16_t hpke_kdf_hkdf_sha256   = 0x0001;
constexpr std::uint16_t hpke_aead_aes_256_gcm  = 0x0002;
constexpr const char* hpke_info_domain         = "rstream-webtty-e2e-key/v1";
constexpr const char* payload_aad_domain       = "rstream-webtty-e2e-payload/v1";
constexpr const char* key_id_domain            = "rstream-webtty-e2e-key-id/v1";
constexpr const char* hpke_version_label       = "HPKE-v1";

template <typename T, void (*Free)(T*)>
using openssl_ptr = std::unique_ptr<T, decltype(Free)>;

const unsigned char* data_ptr(const byte_vector& value)
{
  return value.empty() ? nullptr : value.data();
}

void set_crypto_error(std::error_code& error_code)
{
  if (!error_code) {
    error_code = error::code::crypto_error;
  }
}

byte_vector bytes_from_string(const std::string& value)
{
  return byte_vector(value.begin(), value.end());
}

void append(byte_vector& dst, const byte_vector& src)
{
  dst.insert(dst.end(), src.begin(), src.end());
}

void append(byte_vector& dst, const std::string& src)
{
  dst.insert(dst.end(), src.begin(), src.end());
}

void append(byte_vector& dst, std::initializer_list<unsigned char> src)
{
  dst.insert(dst.end(), src.begin(), src.end());
}

byte_vector be16(std::uint16_t value)
{
  return {
      static_cast<unsigned char>((value >> 8) & 0xff),
      static_cast<unsigned char>(value & 0xff),
  };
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

byte_vector length_prefixed(const byte_vector& value)
{
  byte_vector out = be32(static_cast<std::uint32_t>(value.size()));
  append(out, value);
  return out;
}

byte_vector length_prefixed(const std::string& value)
{
  return length_prefixed(bytes_from_string(value));
}

bool bytes_equal(const byte_vector& a, const byte_vector& b)
{
  if (a.size() != b.size()) {
    return false;
  }
  if (a.empty()) {
    return true;
  }
  return CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
}

void random_bytes(byte_vector& dst, std::size_t size, std::error_code& error_code)
{
  dst.assign(size, 0);
  if (size == 0) {
    return;
  }
  if (RAND_bytes(dst.data(), static_cast<int>(dst.size())) != 1) {
    dst.clear();
    set_crypto_error(error_code);
  }
}

void sha256(byte_vector& dst, const byte_vector& input)
{
  std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
  SHA256(data_ptr(input), input.size(), digest.data());
  dst.assign(digest.begin(), digest.end());
}

void hmac_sha256(byte_vector& dst, const byte_vector& key, const byte_vector& input, std::error_code& error_code)
{
  std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
  unsigned int digest_size = 0;
  if (key.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    set_crypto_error(error_code);
    return;
  }
  if (HMAC(EVP_sha256(), data_ptr(key), static_cast<int>(key.size()), data_ptr(input), input.size(), digest.data(), &digest_size) == nullptr || digest_size != digest.size()) {
    set_crypto_error(error_code);
    return;
  }
  dst.assign(digest.begin(), digest.end());
}

void hkdf_extract(byte_vector& dst, const byte_vector& salt, const byte_vector& ikm, std::error_code& error_code)
{
  byte_vector effective_salt = salt;
  if (effective_salt.empty()) {
    effective_salt.assign(SHA256_DIGEST_LENGTH, 0);
  }
  hmac_sha256(dst, effective_salt, ikm, error_code);
}

void hkdf_expand(byte_vector& dst, const byte_vector& prk, const byte_vector& info, std::size_t length, std::error_code& error_code)
{
  dst.clear();
  if (length == 0) {
    return;
  }
  if (length > static_cast<std::size_t>(255) * SHA256_DIGEST_LENGTH) {
    set_crypto_error(error_code);
    return;
  }
  byte_vector previous;
  unsigned char counter = 1;
  while (dst.size() < length) {
    byte_vector input = previous;
    append(input, info);
    append(input, {counter});
    hmac_sha256(previous, prk, input, error_code);
    if (error_code) {
      return;
    }
    append(dst, previous);
    ++counter;
  }
  dst.resize(length);
}

byte_vector dhkem_suite_id()
{
  byte_vector out;
  append(out, "KEM");
  append(out, be16(hpke_kem_x25519_sha256));
  return out;
}

byte_vector hpke_suite_id()
{
  byte_vector out;
  append(out, "HPKE");
  append(out, be16(hpke_kem_x25519_sha256));
  append(out, be16(hpke_kdf_hkdf_sha256));
  append(out, be16(hpke_aead_aes_256_gcm));
  return out;
}

void labeled_extract(byte_vector& dst, const byte_vector& suite_id, const byte_vector& salt, const std::string& label, const byte_vector& ikm, std::error_code& error_code)
{
  byte_vector labeled_ikm;
  append(labeled_ikm, hpke_version_label);
  append(labeled_ikm, suite_id);
  append(labeled_ikm, label);
  append(labeled_ikm, ikm);
  hkdf_extract(dst, salt, labeled_ikm, error_code);
}

void labeled_expand(byte_vector& dst, const byte_vector& suite_id, const byte_vector& prk, const std::string& label, const byte_vector& info, std::size_t length, std::error_code& error_code)
{
  byte_vector labeled_info = be16(static_cast<std::uint16_t>(length));
  append(labeled_info, hpke_version_label);
  append(labeled_info, suite_id);
  append(labeled_info, label);
  append(labeled_info, info);
  hkdf_expand(dst, prk, labeled_info, length, error_code);
}

void validate_payload_suite(payload_cipher_suite suite, key_envelope_suite envelope, std::error_code& error_code)
{
  if (suite == payload_cipher_suite::unspecified || suite != payload_suite_for(envelope)) {
    error_code = error::code::crypto_error;
  }
}

std::size_t public_key_size(key_envelope_suite suite)
{
  switch (suite) {
    case key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm:
      return envelope_provider::xwing_public_key_size;
    case key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce:
      return envelope_provider::p256_public_key_size;
    case key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm:
      return x25519_public_key_size;
    default:
      return 0;
  }
}

void validate_key_envelope_suite(key_envelope_suite suite, std::error_code& error_code)
{
  if (public_key_size(suite) == 0) {
    error_code = error::code::crypto_error;
  }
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

byte_vector hpke_info(payload_cipher_suite payload_suite, const byte_vector& payload_key_id, const byte_vector& key_context, key_envelope_suite envelope_suite, std::error_code& error_code)
{
  byte_vector out = length_prefixed(hpke_info_domain);
  append(out, be32(payload_suite_code(payload_suite, error_code)));
  append(out, be32(key_envelope_suite_code(envelope_suite, error_code)));
  append(out, length_prefixed(payload_key_id));
  append(out, length_prefixed(key_context));
  return error_code ? byte_vector{} : out;
}

byte_vector hpke_aad(const byte_vector& recipient_key_id, payload_cipher_suite payload_suite, const byte_vector& payload_key_id, const byte_vector& key_context, key_envelope_suite envelope_suite, std::error_code& error_code)
{
  byte_vector out = length_prefixed("key-wrap");
  append(out, be32(payload_suite_code(payload_suite, error_code)));
  append(out, be32(key_envelope_suite_code(envelope_suite, error_code)));
  append(out, length_prefixed(recipient_key_id));
  append(out, length_prefixed(payload_key_id));
  append(out, length_prefixed(key_context));
  return error_code ? byte_vector{} : out;
}

const char* payload_stream_name(payload_stream stream)
{
  switch (stream) {
    case payload_stream::std_in:
      return "stdin";
    case payload_stream::std_out:
      return "stdout";
    case payload_stream::std_err:
      return "stderr";
    default:
      return "";
  }
}

byte_vector payload_aad(payload_stream stream, payload_cipher_suite suite, const byte_vector& payload_key_id, const byte_vector& key_context, const byte_vector& nonce, std::uint32_t plaintext_length, std::error_code& error_code)
{
  auto stream_name = payload_stream_name(stream);
  if (std::strlen(stream_name) == 0) {
    error_code = error::code::crypto_error;
    return {};
  }
  byte_vector out = length_prefixed(payload_aad_domain);
  append(out, length_prefixed(stream_name));
  append(out, be32(payload_suite_code(suite, error_code)));
  append(out, length_prefixed(payload_key_id));
  append(out, length_prefixed(key_context));
  append(out, length_prefixed(nonce));
  append(out, be32(plaintext_length));
  return error_code ? byte_vector{} : out;
}

openssl_ptr<EVP_PKEY, EVP_PKEY_free> x25519_private_key(const byte_vector& private_key, std::error_code& error_code)
{
  if (private_key.size() != x25519_private_key_size) {
    error_code = error::code::crypto_error;
    return {nullptr, EVP_PKEY_free};
  }
  return {EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, private_key.data(), private_key.size()), EVP_PKEY_free};
}

openssl_ptr<EVP_PKEY, EVP_PKEY_free> x25519_public_key(const byte_vector& public_key, std::error_code& error_code)
{
  if (public_key.size() != x25519_public_key_size) {
    error_code = error::code::crypto_error;
    return {nullptr, EVP_PKEY_free};
  }
  return {EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, public_key.data(), public_key.size()), EVP_PKEY_free};
}

void x25519_get_raw_public_key(byte_vector& dst, EVP_PKEY* key, std::error_code& error_code)
{
  dst.assign(x25519_public_key_size, 0);
  auto size = dst.size();
  if (EVP_PKEY_get_raw_public_key(key, dst.data(), &size) != 1 || size != x25519_public_key_size) {
    dst.clear();
    set_crypto_error(error_code);
  }
}

void x25519_get_raw_private_key(byte_vector& dst, EVP_PKEY* key, std::error_code& error_code)
{
  dst.assign(x25519_private_key_size, 0);
  auto size = dst.size();
  if (EVP_PKEY_get_raw_private_key(key, dst.data(), &size) != 1 || size != x25519_private_key_size) {
    dst.clear();
    set_crypto_error(error_code);
  }
}

void x25519_public_from_private(byte_vector& dst, const byte_vector& private_key, std::error_code& error_code)
{
  auto private_pkey = x25519_private_key(private_key, error_code);
  if (error_code || !private_pkey) {
    return;
  }
  x25519_get_raw_public_key(dst, private_pkey.get(), error_code);
}

void normalize_identity(e2e_identity& dst, const e2e_identity& src, std::error_code& error_code)
{
  const auto suite = src.m_key_envelope_suite;
  if (src.m_private_key.size() != x25519_private_key_size || !public_key_size(suite)) {
    set_crypto_error(error_code);
    return;
  }
  byte_vector derived;
  if (suite == key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm) {
    derived.resize(envelope_provider::xwing_public_key_size);
    if (!envelope_provider::rstream_webtty_xwing_public(envelope_provider::read(src.m_private_key), envelope_provider::write(derived))) {
      set_crypto_error(error_code);
      return;
    }
  }
  else if (suite == key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce) {
    derived.resize(envelope_provider::p256_public_key_size);
    if (!envelope_provider::rstream_webtty_p256_public(envelope_provider::read(src.m_private_key), envelope_provider::write(derived))) {
      set_crypto_error(error_code);
      return;
    }
  }
  else {
    x25519_public_from_private(derived, src.m_private_key, error_code);
  }
  if (error_code || derived.size() != public_key_size(suite) || (!src.m_public_key.empty() && !bytes_equal(src.m_public_key, derived))) {
    set_crypto_error(error_code);
    return;
  }
  byte_vector id;
  e2e_key_id(id, derived, error_code);
  if (error_code || (!src.m_key_id.empty() && !bytes_equal(id, src.m_key_id))) {
    set_crypto_error(error_code);
    return;
  }
  dst = {std::move(id), std::move(derived), src.m_private_key, suite};
}

void x25519_dh(byte_vector& dst, const byte_vector& private_key, const byte_vector& peer_public_key, std::error_code& error_code)
{
  auto private_pkey = x25519_private_key(private_key, error_code);
  auto public_pkey  = x25519_public_key(peer_public_key, error_code);
  if (error_code || !private_pkey || !public_pkey) {
    return;
  }
  openssl_ptr<EVP_PKEY_CTX, EVP_PKEY_CTX_free> ctx(EVP_PKEY_CTX_new(private_pkey.get(), nullptr), EVP_PKEY_CTX_free);
  if (!ctx || EVP_PKEY_derive_init(ctx.get()) != 1 || EVP_PKEY_derive_set_peer(ctx.get(), public_pkey.get()) != 1) {
    set_crypto_error(error_code);
    return;
  }
  std::size_t out_len = 0;
  if (EVP_PKEY_derive(ctx.get(), nullptr, &out_len) != 1 || out_len != x25519_public_key_size) {
    set_crypto_error(error_code);
    return;
  }
  dst.assign(out_len, 0);
  if (EVP_PKEY_derive(ctx.get(), dst.data(), &out_len) != 1 || out_len != x25519_public_key_size) {
    dst.clear();
    set_crypto_error(error_code);
    return;
  }
  if (std::all_of(dst.begin(), dst.end(), [](unsigned char value) { return value == 0; })) {
    dst.clear();
    set_crypto_error(error_code);
  }
}

void dhkem_extract_and_expand(byte_vector& dst, const byte_vector& dh, const byte_vector& kem_context, std::error_code& error_code)
{
  auto suite_id = dhkem_suite_id();
  byte_vector eae_prk;
  labeled_extract(eae_prk, suite_id, {}, "eae_prk", dh, error_code);
  if (error_code) {
    return;
  }
  labeled_expand(dst, suite_id, eae_prk, "shared_secret", kem_context, payload_key_size, error_code);
}

struct hpke_schedule {
  byte_vector m_key;
  byte_vector m_base_nonce;
};

void hpke_key_schedule(hpke_schedule& dst, const byte_vector& shared_secret, const byte_vector& info, std::error_code& error_code)
{
  auto suite_id = hpke_suite_id();
  byte_vector psk_id_hash;
  labeled_extract(psk_id_hash, suite_id, {}, "psk_id_hash", {}, error_code);
  byte_vector info_hash;
  labeled_extract(info_hash, suite_id, {}, "info_hash", info, error_code);
  if (error_code) {
    return;
  }
  byte_vector key_schedule_context{0};
  append(key_schedule_context, psk_id_hash);
  append(key_schedule_context, info_hash);
  byte_vector secret;
  labeled_extract(secret, suite_id, shared_secret, "secret", {}, error_code);
  if (error_code) {
    return;
  }
  labeled_expand(dst.m_base_nonce, suite_id, secret, "base_nonce", key_schedule_context, aes_gcm_nonce_size, error_code);
  labeled_expand(dst.m_key, suite_id, secret, "key", key_schedule_context, payload_key_size, error_code);
}

void aes_gcm_encrypt(byte_vector& ciphertext, const byte_vector& key, const byte_vector& nonce, const byte_vector& plaintext, const byte_vector& aad, std::error_code& error_code)
{
  ciphertext.clear();
  if (key.size() != payload_key_size || nonce.size() != aes_gcm_nonce_size || plaintext.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    error_code = error::code::crypto_error;
    return;
  }
  openssl_ptr<EVP_CIPHER_CTX, EVP_CIPHER_CTX_free> ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
  if (!ctx || EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1 || EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(nonce.size()), nullptr) != 1 || EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr, key.data(), nonce.data()) != 1) {
    set_crypto_error(error_code);
    return;
  }
  int out_len = 0;
  if (!aad.empty() && EVP_EncryptUpdate(ctx.get(), nullptr, &out_len, aad.data(), static_cast<int>(aad.size())) != 1) {
    set_crypto_error(error_code);
    return;
  }
  ciphertext.assign(plaintext.size() + aes_gcm_tag_size, 0);
  if (!plaintext.empty() && EVP_EncryptUpdate(ctx.get(), ciphertext.data(), &out_len, plaintext.data(), static_cast<int>(plaintext.size())) != 1) {
    ciphertext.clear();
    set_crypto_error(error_code);
    return;
  }
  int total = out_len;
  if (EVP_EncryptFinal_ex(ctx.get(), ciphertext.data() + total, &out_len) != 1) {
    ciphertext.clear();
    set_crypto_error(error_code);
    return;
  }
  total += out_len;
  ciphertext.resize(static_cast<std::size_t>(total) + aes_gcm_tag_size);
  if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, aes_gcm_tag_size, ciphertext.data() + total) != 1) {
    ciphertext.clear();
    set_crypto_error(error_code);
  }
}

void aes_gcm_decrypt(byte_vector& plaintext, const byte_vector& key, const byte_vector& nonce, const byte_vector& ciphertext, const byte_vector& aad, std::error_code& error_code)
{
  plaintext.clear();
  if (key.size() != payload_key_size || nonce.size() != aes_gcm_nonce_size || ciphertext.size() < aes_gcm_tag_size || ciphertext.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    error_code = error::code::crypto_error;
    return;
  }
  const auto encrypted_size = ciphertext.size() - aes_gcm_tag_size;
  openssl_ptr<EVP_CIPHER_CTX, EVP_CIPHER_CTX_free> ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
  if (!ctx || EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1 || EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(nonce.size()), nullptr) != 1 || EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, key.data(), nonce.data()) != 1) {
    set_crypto_error(error_code);
    return;
  }
  int out_len = 0;
  if (!aad.empty() && EVP_DecryptUpdate(ctx.get(), nullptr, &out_len, aad.data(), static_cast<int>(aad.size())) != 1) {
    set_crypto_error(error_code);
    return;
  }
  plaintext.assign(encrypted_size, 0);
  if (encrypted_size > 0 && EVP_DecryptUpdate(ctx.get(), plaintext.data(), &out_len, ciphertext.data(), static_cast<int>(encrypted_size)) != 1) {
    plaintext.clear();
    set_crypto_error(error_code);
    return;
  }
  int total = out_len;
  unsigned char tag[aes_gcm_tag_size];
  std::memcpy(tag, ciphertext.data() + encrypted_size, aes_gcm_tag_size);
  if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, aes_gcm_tag_size, tag) != 1 || EVP_DecryptFinal_ex(ctx.get(), plaintext.data() + total, &out_len) != 1) {
    plaintext.clear();
    set_crypto_error(error_code);
    return;
  }
  total += out_len;
  plaintext.resize(static_cast<std::size_t>(total));
}

void hpke_seal(key_envelope& dst, const byte_vector& recipient_key_id, const byte_vector& recipient_public_key, const byte_vector& info, const byte_vector& aad, const byte_vector& plaintext, std::error_code& error_code)
{
  e2e_identity ephemeral;
  generate_e2e_identity(ephemeral, error_code);
  if (error_code) {
    return;
  }
  byte_vector dh;
  x25519_dh(dh, ephemeral.m_private_key, recipient_public_key, error_code);
  byte_vector kem_context = ephemeral.m_public_key;
  append(kem_context, recipient_public_key);
  byte_vector shared_secret;
  dhkem_extract_and_expand(shared_secret, dh, kem_context, error_code);
  hpke_schedule schedule;
  hpke_key_schedule(schedule, shared_secret, info, error_code);
  byte_vector wrapped_key;
  aes_gcm_encrypt(wrapped_key, schedule.m_key, schedule.m_base_nonce, plaintext, aad, error_code);
  if (error_code) {
    return;
  }
  dst.m_recipient_key_id = recipient_key_id;
  dst.m_encapsulated_key = ephemeral.m_public_key;
  dst.m_wrapped_key      = wrapped_key;
}

void hpke_open(byte_vector& plaintext, const e2e_identity& identity, const key_envelope& envelope, const byte_vector& info, const byte_vector& aad, std::error_code& error_code)
{
  byte_vector dh;
  x25519_dh(dh, identity.m_private_key, envelope.m_encapsulated_key, error_code);
  byte_vector kem_context = envelope.m_encapsulated_key;
  append(kem_context, identity.m_public_key);
  byte_vector shared_secret;
  dhkem_extract_and_expand(shared_secret, dh, kem_context, error_code);
  hpke_schedule schedule;
  hpke_key_schedule(schedule, shared_secret, info, error_code);
  aes_gcm_decrypt(plaintext, schedule.m_key, schedule.m_base_nonce, envelope.m_wrapped_key, aad, error_code);
}

class e2e_payload_crypto_impl : public payload_crypto {
 public:
  e2e_payload_crypto_impl(payload_cipher_suite payload_suite, byte_vector payload_key, byte_vector payload_key_id, byte_vector key_context, key_envelope_suite envelope_suite, std::vector<key_envelope> key_envelopes)
      : m_payload_suite(payload_suite),
        m_payload_key(std::move(payload_key)),
        m_payload_key_id(std::move(payload_key_id)),
        m_key_context(std::move(key_context)),
        m_key_envelope_suite(envelope_suite),
        m_key_envelopes(std::move(key_envelopes))
  {
  }

  void get_session_key_grant(session_key_grant& dst, std::error_code& error_code) const override
  {
    error_code.clear();
    dst.m_payload_suite      = m_payload_suite;
    dst.m_payload_key_id     = m_payload_key_id;
    dst.m_key_envelopes      = m_key_envelopes;
    dst.m_key_context        = m_key_context;
    dst.m_key_envelope_suite = m_key_envelope_suite;
  }

  void encrypt(payload_stream stream, const byte_vector& plaintext, encrypted_payload& dst, std::error_code& error_code) const override
  {
    error_code.clear();
    if (plaintext.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
      error_code = error::code::crypto_error;
      return;
    }
    byte_vector nonce;
    random_bytes(nonce, aes_gcm_nonce_size, error_code);
    if (error_code) {
      return;
    }
    const bool prefix_nonce               = m_payload_suite == payload_cipher_suite::aes_256_gcm_random_nonce;
    auto plain_length                     = static_cast<std::uint32_t>(plaintext.size());
    dst.m_plaintext_length                = plain_length;
    dst.m_payload_crypto.m_payload_suite  = m_payload_suite;
    dst.m_payload_crypto.m_payload_key_id = m_payload_key_id;
    dst.m_payload_crypto.m_nonce          = prefix_nonce ? byte_vector{} : nonce;
    dst.m_payload_crypto.m_aad_context    = m_key_context;
    auto aad                              = payload_aad(stream, m_payload_suite, m_payload_key_id, m_key_context, dst.m_payload_crypto.m_nonce, plain_length, error_code);
    if (error_code) {
      return;
    }
    aes_gcm_encrypt(dst.m_ciphertext, m_payload_key, nonce, plaintext, aad, error_code);
    if (prefix_nonce && !error_code) {
      dst.m_ciphertext.insert(dst.m_ciphertext.begin(), nonce.begin(), nonce.end());
    }
  }

  void decrypt(payload_stream stream, const encrypted_payload& src, byte_vector& plaintext, std::error_code& error_code) const override
  {
    error_code.clear();
    const bool prefix_nonce = m_payload_suite == payload_cipher_suite::aes_256_gcm_random_nonce;
    if (src.m_payload_crypto.m_payload_suite != m_payload_suite || !bytes_equal(src.m_payload_crypto.m_payload_key_id, m_payload_key_id) || !bytes_equal(src.m_payload_crypto.m_aad_context, m_key_context) || src.m_payload_crypto.m_nonce.size() != (prefix_nonce ? 0 : aes_gcm_nonce_size) || src.m_ciphertext.size() < aes_gcm_tag_size + (prefix_nonce ? aes_gcm_nonce_size : 0)) {
      error_code = error::code::crypto_error;
      return;
    }
    auto aad = payload_aad(stream, src.m_payload_crypto.m_payload_suite, src.m_payload_crypto.m_payload_key_id, src.m_payload_crypto.m_aad_context, src.m_payload_crypto.m_nonce, src.m_plaintext_length, error_code);
    if (error_code) {
      return;
    }
    if (prefix_nonce) {
      auto split = src.m_ciphertext.begin() + aes_gcm_nonce_size;
      aes_gcm_decrypt(plaintext, m_payload_key, byte_vector(src.m_ciphertext.begin(), split), byte_vector(split, src.m_ciphertext.end()), aad, error_code);
    }
    else {
      aes_gcm_decrypt(plaintext, m_payload_key, src.m_payload_crypto.m_nonce, src.m_ciphertext, aad, error_code);
    }
    if (!error_code && plaintext.size() != src.m_plaintext_length) {
      plaintext.clear();
      error_code = error::code::crypto_error;
    }
  }

 private:
  payload_cipher_suite m_payload_suite;
  byte_vector m_payload_key;
  byte_vector m_payload_key_id;
  byte_vector m_key_context;
  key_envelope_suite m_key_envelope_suite;
  std::vector<key_envelope> m_key_envelopes;
};

class e2e_payload_crypto_resolver_impl : public payload_crypto_resolver {
 public:
  explicit e2e_payload_crypto_resolver_impl(e2e_identity identity)
      : m_identity(std::move(identity))
  {
  }

  payload_crypto::ptr resolve(const session_key_grant& session_key_grant, std::error_code& error_code) const override
  {
    return make_e2e_server_payload_crypto(session_key_grant, m_identity, error_code);
  }

 private:
  e2e_identity m_identity;
};

}  // namespace

void generate_e2e_identity(e2e_identity& dst, std::error_code& error_code)
{
  generate_e2e_identity(dst, key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm, error_code);
}

void generate_e2e_identity(e2e_identity& dst, key_envelope_suite suite, std::error_code& error_code)
{
  error_code.clear();
  validate_key_envelope_suite(suite, error_code);
  if (error_code) {
    return;
  }
  if (suite != key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm) {
    byte_vector seed(envelope_provider::seed_size);
    if (suite == key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce) {
      if (!envelope_provider::rstream_webtty_p256_generate(envelope_provider::write(seed))) {
        set_crypto_error(error_code);
      }
    }
    else {
      random_bytes(seed, seed.size(), error_code);
    }
    if (!error_code) {
      e2e_identity_from_private_key(dst, seed, suite, error_code);
      OPENSSL_cleanse(seed.data(), seed.size());
    }
    return;
  }
  dst.m_key_envelope_suite = suite;
  openssl_ptr<EVP_PKEY_CTX, EVP_PKEY_CTX_free> ctx(EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr), EVP_PKEY_CTX_free);
  EVP_PKEY* raw_key = nullptr;
  if (!ctx || EVP_PKEY_keygen_init(ctx.get()) != 1 || EVP_PKEY_keygen(ctx.get(), &raw_key) != 1) {
    set_crypto_error(error_code);
    return;
  }
  openssl_ptr<EVP_PKEY, EVP_PKEY_free> key(raw_key, EVP_PKEY_free);
  x25519_get_raw_private_key(dst.m_private_key, key.get(), error_code);
  x25519_get_raw_public_key(dst.m_public_key, key.get(), error_code);
  e2e_key_id(dst.m_key_id, dst.m_public_key, error_code);
}

void e2e_identity_from_private_key(e2e_identity& dst, const byte_vector& private_key, std::error_code& error_code)
{
  e2e_identity_from_private_key(dst, private_key, key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm, error_code);
}

void e2e_identity_from_private_key(e2e_identity& dst, const byte_vector& private_key, key_envelope_suite suite, std::error_code& error_code)
{
  error_code.clear();
  e2e_identity identity;
  identity.m_key_envelope_suite = suite;
  identity.m_private_key = private_key;
  normalize_identity(dst, identity, error_code);
}

bool valid_encryption_public_key(key_envelope_suite suite, const byte_vector& public_key)
{
  if (public_key.empty() || public_key.size() != public_key_size(suite)) {
    return false;
  }
  if (suite == key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm) {
    return true;
  }
  return envelope_provider::rstream_webtty_valid_public(static_cast<std::uint32_t>(suite), envelope_provider::read(public_key)) == 1;
}

void e2e_key_id(byte_vector& dst, const byte_vector& public_key, std::error_code& error_code)
{
  error_code.clear();
  if (public_key.size() != x25519_public_key_size && public_key.size() != envelope_provider::p256_public_key_size && public_key.size() != envelope_provider::xwing_public_key_size) {
    error_code = error::code::crypto_error;
    return;
  }
  byte_vector input = bytes_from_string(key_id_domain);
  append(input, public_key);
  byte_vector digest;
  sha256(digest, input);
  dst.assign(digest.begin(), digest.begin() + payload_key_id_size);
}

payload_crypto::ptr make_e2e_client_payload_crypto(const e2e_payload_crypto_config& config, std::error_code& error_code)
{
  error_code.clear();
  validate_payload_suite(config.m_payload_suite, config.m_key_envelope_suite, error_code);
  validate_key_envelope_suite(config.m_key_envelope_suite, error_code);
  if (error_code) {
    return nullptr;
  }
  byte_vector payload_key = config.m_payload_key;
  if (payload_key.empty()) {
    random_bytes(payload_key, payload_key_size, error_code);
  }
  if (payload_key.size() != payload_key_size) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  byte_vector payload_key_id = config.m_payload_key_id;
  if (payload_key_id.empty()) {
    random_bytes(payload_key_id, payload_key_id_size, error_code);
  }
  if (payload_key_id.size() != payload_key_id_size || config.m_recipients.empty()) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  std::vector<key_envelope> key_envelopes;
  for (const auto& recipient : config.m_recipients) {
    if (recipient.m_public_key.size() != public_key_size(config.m_key_envelope_suite)) {
      set_crypto_error(error_code);
      return nullptr;
    }
    byte_vector recipient_key_id;
    e2e_key_id(recipient_key_id, recipient.m_public_key, error_code);
    if (error_code || (!recipient.m_key_id.empty() && !bytes_equal(recipient_key_id, recipient.m_key_id))
        || std::any_of(key_envelopes.begin(), key_envelopes.end(), [&](const auto& k) { return k.m_recipient_key_id == recipient_key_id; })) {
      set_crypto_error(error_code);
      return nullptr;
    }
    auto info = hpke_info(config.m_payload_suite, payload_key_id, config.m_key_context, config.m_key_envelope_suite, error_code);
    auto aad  = hpke_aad(recipient_key_id, config.m_payload_suite, payload_key_id, config.m_key_context, config.m_key_envelope_suite, error_code);
    if (error_code) {
      return nullptr;
    }
    key_envelope envelope;
    if (config.m_key_envelope_suite != key_envelope_suite::hpke_x25519_hkdf_sha256_aes_256_gcm) {
      const bool p256             = config.m_key_envelope_suite == key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce;
      const auto seal             = p256 ? envelope_provider::rstream_webtty_p256_seal : envelope_provider::rstream_webtty_xwing_seal;
      envelope.m_recipient_key_id = recipient_key_id;
      envelope.m_encapsulated_key.resize(p256 ? envelope_provider::p256_public_key_size : envelope_provider::xwing_encapsulated_key_size);
      envelope.m_wrapped_key.resize(payload_key_size + aes_gcm_tag_size + (p256 ? aes_gcm_nonce_size : 0));
      if (!seal(envelope_provider::read(recipient.m_public_key), envelope_provider::read(info), envelope_provider::read(aad), envelope_provider::read(payload_key), envelope_provider::write(envelope.m_encapsulated_key), envelope_provider::write(envelope.m_wrapped_key))) {
        set_crypto_error(error_code);
      }
    }
    else {
      hpke_seal(envelope, recipient_key_id, recipient.m_public_key, info, aad, payload_key, error_code);
    }
    if (error_code) {
      return nullptr;
    }
    key_envelopes.push_back(std::move(envelope));
  }
  return std::make_shared<e2e_payload_crypto_impl>(config.m_payload_suite, std::move(payload_key), std::move(payload_key_id), config.m_key_context, config.m_key_envelope_suite, std::move(key_envelopes));
}

payload_crypto::ptr make_e2e_server_payload_crypto(const session_key_grant& session_key_grant, const e2e_identity& identity, std::error_code& error_code)
{
  error_code.clear();
  validate_payload_suite(session_key_grant.m_payload_suite, session_key_grant.m_key_envelope_suite, error_code);
  validate_key_envelope_suite(session_key_grant.m_key_envelope_suite, error_code);
  if (error_code || session_key_grant.m_payload_key_id.size() != payload_key_id_size || session_key_grant.m_key_envelope_suite != identity.m_key_envelope_suite) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  e2e_identity normalized_identity;
  normalize_identity(normalized_identity, identity, error_code);
  if (error_code) {
    return nullptr;
  }
  const key_envelope* matched = nullptr;
  const bool hybrid           = identity.m_key_envelope_suite == key_envelope_suite::hpke_xwing_hkdf_sha256_aes_256_gcm;
  const bool p256             = identity.m_key_envelope_suite == key_envelope_suite::p256_hkdf_sha256_aes_256_gcm_random_nonce;
  std::set<byte_vector> recipients;
  for (const auto& envelope : session_key_grant.m_key_envelopes) {
    if (envelope.m_recipient_key_id.size() != payload_key_id_size || !recipients.insert(envelope.m_recipient_key_id).second
        || envelope.m_encapsulated_key.size() != (hybrid ? envelope_provider::xwing_encapsulated_key_size : public_key_size(identity.m_key_envelope_suite))
        || envelope.m_wrapped_key.size() != payload_key_size + aes_gcm_tag_size + (p256 ? aes_gcm_nonce_size : 0)) {
      set_crypto_error(error_code);
      return nullptr;
    }
    if (bytes_equal(envelope.m_recipient_key_id, normalized_identity.m_key_id)) {
      matched = &envelope;
    }
  }
  if (matched == nullptr) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  auto info = hpke_info(session_key_grant.m_payload_suite, session_key_grant.m_payload_key_id, session_key_grant.m_key_context, session_key_grant.m_key_envelope_suite, error_code);
  auto aad  = hpke_aad(matched->m_recipient_key_id, session_key_grant.m_payload_suite, session_key_grant.m_payload_key_id, session_key_grant.m_key_context, session_key_grant.m_key_envelope_suite, error_code);
  byte_vector payload_key;
  if (hybrid || p256) {
    const auto open = p256 ? envelope_provider::rstream_webtty_p256_open : envelope_provider::rstream_webtty_xwing_open;
    payload_key.resize(payload_key_size);
    if (!open(envelope_provider::read(normalized_identity.m_private_key), envelope_provider::read(matched->m_encapsulated_key), envelope_provider::read(info), envelope_provider::read(aad), envelope_provider::read(matched->m_wrapped_key), envelope_provider::write(payload_key))) {
      set_crypto_error(error_code);
    }
  }
  else {
    hpke_open(payload_key, normalized_identity, *matched, info, aad, error_code);
  }
  if (error_code || payload_key.size() != payload_key_size) {
    error_code = error::code::crypto_error;
    return nullptr;
  }
  return std::make_shared<e2e_payload_crypto_impl>(session_key_grant.m_payload_suite, std::move(payload_key), session_key_grant.m_payload_key_id, session_key_grant.m_key_context, session_key_grant.m_key_envelope_suite, std::vector<key_envelope>{});
}

payload_crypto_resolver::ptr make_e2e_server_payload_crypto_resolver(const e2e_identity& identity)
{
  return std::make_shared<e2e_payload_crypto_resolver_impl>(identity);
}

}  // namespace webtty
}  // namespace rstream
