// See LICENSE file in the project root for license information.

#pragma once

#include <algorithm>
#include <cctype>
#include <chrono>
#include <stdexcept>
#include <string>

#include <openssl/sha.h>

#include <rstream/webtty/webtty.hpp>

namespace rstream {
namespace webtty {
namespace cli {

inline std::string trim_copy(const std::string& value)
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

inline std::string base64url_encode(const byte_vector& bytes)
{
  static const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string out;
  out.reserve(((bytes.size() + 2) / 3) * 4);
  std::size_t i = 0;
  while (i + 3 <= bytes.size()) {
    auto v = (static_cast<unsigned int>(bytes[i]) << 16) | (static_cast<unsigned int>(bytes[i + 1]) << 8) | static_cast<unsigned int>(bytes[i + 2]);
    out.push_back(alphabet[(v >> 18) & 0x3f]);
    out.push_back(alphabet[(v >> 12) & 0x3f]);
    out.push_back(alphabet[(v >> 6) & 0x3f]);
    out.push_back(alphabet[v & 0x3f]);
    i += 3;
  }
  auto remaining = bytes.size() - i;
  if (remaining == 1) {
    auto v = static_cast<unsigned int>(bytes[i]) << 16;
    out.push_back(alphabet[(v >> 18) & 0x3f]);
    out.push_back(alphabet[(v >> 12) & 0x3f]);
  }
  else if (remaining == 2) {
    auto v = (static_cast<unsigned int>(bytes[i]) << 16) | (static_cast<unsigned int>(bytes[i + 1]) << 8);
    out.push_back(alphabet[(v >> 18) & 0x3f]);
    out.push_back(alphabet[(v >> 12) & 0x3f]);
    out.push_back(alphabet[(v >> 6) & 0x3f]);
  }
  return out;
}

inline int base64url_value(char c)
{
  if (c >= 'A' && c <= 'Z') {
    return c - 'A';
  }
  if (c >= 'a' && c <= 'z') {
    return c - 'a' + 26;
  }
  if (c >= '0' && c <= '9') {
    return c - '0' + 52;
  }
  if (c == '-') {
    return 62;
  }
  if (c == '_') {
    return 63;
  }
  return -1;
}

inline byte_vector base64url_decode(const std::string& raw, std::size_t expected_size, const std::string& field)
{
  auto value = trim_copy(raw);
  if (value.empty()) {
    throw std::runtime_error(field + " is empty");
  }
  if (value.find('=') != std::string::npos || value.size() % 4 == 1) {
    throw std::runtime_error("invalid " + field);
  }
  byte_vector out;
  std::size_t i = 0;
  while (i + 4 <= value.size()) {
    int a = base64url_value(value[i]);
    int b = base64url_value(value[i + 1]);
    int c = base64url_value(value[i + 2]);
    int d = base64url_value(value[i + 3]);
    if (a < 0 || b < 0 || c < 0 || d < 0) {
      throw std::runtime_error("invalid " + field);
    }
    auto v = (static_cast<unsigned int>(a) << 18) | (static_cast<unsigned int>(b) << 12) | (static_cast<unsigned int>(c) << 6) | static_cast<unsigned int>(d);
    out.push_back(static_cast<unsigned char>((v >> 16) & 0xff));
    out.push_back(static_cast<unsigned char>((v >> 8) & 0xff));
    out.push_back(static_cast<unsigned char>(v & 0xff));
    i += 4;
  }
  auto remaining = value.size() - i;
  if (remaining == 2) {
    int a = base64url_value(value[i]);
    int b = base64url_value(value[i + 1]);
    if (a < 0 || b < 0) {
      throw std::runtime_error("invalid " + field);
    }
    auto v = (static_cast<unsigned int>(a) << 18) | (static_cast<unsigned int>(b) << 12);
    out.push_back(static_cast<unsigned char>((v >> 16) & 0xff));
  }
  else if (remaining == 3) {
    int a = base64url_value(value[i]);
    int b = base64url_value(value[i + 1]);
    int c = base64url_value(value[i + 2]);
    if (a < 0 || b < 0 || c < 0) {
      throw std::runtime_error("invalid " + field);
    }
    auto v = (static_cast<unsigned int>(a) << 18) | (static_cast<unsigned int>(b) << 12) | (static_cast<unsigned int>(c) << 6);
    out.push_back(static_cast<unsigned char>((v >> 16) & 0xff));
    out.push_back(static_cast<unsigned char>((v >> 8) & 0xff));
  }
  if (expected_size > 0 && out.size() != expected_size) {
    throw std::runtime_error(field + " must decode to " + std::to_string(expected_size) + " bytes");
  }
  if (base64url_encode(out) != value) {
    throw std::runtime_error(field + " must be canonical base64url without padding");
  }
  return out;
}

inline std::string server_public_key_fingerprint(const byte_vector& public_key)
{
  unsigned char digest[SHA256_DIGEST_LENGTH] = {};
  SHA256(public_key.data(), public_key.size(), digest);
  return "sha256:" + base64url_encode(byte_vector(digest, digest + SHA256_DIGEST_LENGTH));
}

inline void append_uint32_be(byte_vector& dst, std::uint32_t value)
{
  dst.push_back(static_cast<unsigned char>((value >> 24) & 0xff));
  dst.push_back(static_cast<unsigned char>((value >> 16) & 0xff));
  dst.push_back(static_cast<unsigned char>((value >> 8) & 0xff));
  dst.push_back(static_cast<unsigned char>(value & 0xff));
}

inline void append_length_prefixed(byte_vector& dst, const byte_vector& value)
{
  append_uint32_be(dst, static_cast<std::uint32_t>(value.size()));
  dst.insert(dst.end(), value.begin(), value.end());
}

inline void append_length_prefixed(byte_vector& dst, const std::string& value)
{
  append_uint32_be(dst, static_cast<std::uint32_t>(value.size()));
  dst.insert(dst.end(), value.begin(), value.end());
}

}  // namespace cli
}  // namespace webtty
}  // namespace rstream
