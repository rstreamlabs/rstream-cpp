// See LICENSE file in the project root for license information.

#pragma once

#include <algorithm>
#include <functional>

#include <rstream/webtty/webtty.hpp>

namespace rstream {
namespace webtty {
namespace detail {

// Compare public key identifiers byte by byte. GCC 13 can diagnose an
// oversized memcmp in the vector three-way comparison on optimized builds.
struct key_id_less {
  bool operator()(const byte_vector& lhs, const byte_vector& rhs) const
  {
    return std::lexicographical_compare(lhs.begin(), lhs.end(), rhs.begin(), rhs.end(), std::less<unsigned char>{});
  }
};

}  // namespace detail
}  // namespace webtty
}  // namespace rstream
