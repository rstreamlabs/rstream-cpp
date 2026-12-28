// See LICENSE file in the project root for license information.

#pragma once

#include <cstddef>

#include "webtty.hpp"

namespace rstream {
namespace webtty {
namespace crypto_provider {

constexpr std::size_t p256_public_key_size        = 65;
constexpr std::size_t xwing_public_key_size       = 1216;
constexpr std::size_t seed_size                   = 32;
constexpr std::size_t xwing_encapsulated_key_size = 1120;

struct input {
  const unsigned char* data;
  std::size_t size;
};

struct output {
  unsigned char* data;
  std::size_t size;
};

inline input read(const byte_vector& bytes)
{
  return {bytes.data(), bytes.size()};
}

inline output write(byte_vector& bytes)
{
  return {bytes.data(), bytes.size()};
}

extern "C" int rstream_webtty_composite_generate(output private_key);
extern "C" int rstream_webtty_composite_public(input private_key, output public_key);
extern "C" int rstream_webtty_composite_validate(input public_key);
extern "C" int rstream_webtty_composite_sign(input private_key, input public_key, input digest, output signature);
extern "C" int rstream_workspace_composite_verify(input public_key, input payload, input signature);
extern "C" int rstream_webtty_composite_verify(input public_key, input digest, input signature);

extern "C" int rstream_webtty_xwing_public(input seed, output public_key);
extern "C" int rstream_webtty_xwing_seal(input public_key, input info, input aad, input key, output enc, output wrapped);
extern "C" int rstream_webtty_xwing_open(input seed, input enc, input info, input aad, input wrapped, output key);

extern "C" int rstream_webtty_valid_public(std::uint32_t suite, input public_key);
extern "C" int rstream_webtty_p256_generate(output secret);
extern "C" int rstream_webtty_p256_public(input seed, output public_key);
extern "C" int rstream_webtty_p256_seal(input public_key, input info, input aad, input key, output enc, output wrapped);
extern "C" int rstream_webtty_p256_open(input seed, input enc, input info, input aad, input wrapped, output key);

}  // namespace crypto_provider
}  // namespace webtty
}  // namespace rstream
