// See LICENSE file in the project root for license information.

#pragma once

#include "../inventory_types.hpp"

namespace rstream::io_rstrm::detail {

std::vector<listed_client> inventory_clients(const nlohmann::json& rows);
std::vector<listed_tunnel> inventory_tunnels(const nlohmann::json& rows);
nlohmann::json inventory_params(const client_filter& filters, std::optional<unsigned> limit);
nlohmann::json inventory_params(const tunnel_filter& filters, std::optional<unsigned> limit);
nlohmann::json inventory_params(const inventory_filter& filters);
std::optional<inventory_event> inventory_message(const nlohmann::json& message, const inventory_filter& filters);
void apply_inventory_event(inventory_snapshot& state, bool& ready, inventory_event event);

}  // namespace rstream::io_rstrm::detail
