// See LICENSE file in the project root for license information.

#pragma once

#include <rstream/webtty/protobuf/messages.pb.h>

#include "crypto_policy.hpp"

namespace rstream {
namespace webtty {

byte_vector negotiation_digest(const protobuf::CryptoSelection& selection);

std::error_code plan_session(const settings_client& settings, protobuf::CryptoOffer& offer);
std::error_code plan_session(const settings_server& settings, protobuf::CryptoOffer& offer);
std::error_code accept_offer(settings_server& settings, const protobuf::CryptoOffer& server, const protobuf::ClientHello& hello, protobuf::CryptoSelection& selection);
std::error_code accept_selection(settings_client& settings, const protobuf::CryptoOffer& sent, const protobuf::ServerHello& hello);
std::error_code prepare_grant(settings_client& settings);

}  // namespace webtty
}  // namespace rstream
