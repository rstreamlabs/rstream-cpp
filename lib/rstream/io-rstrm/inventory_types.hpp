// See LICENSE file in the project root for license information.

#pragma once

#include <optional>
#include <variant>

#include "io-rstrm.hpp"

namespace rstream::io_rstrm {

enum class inventory_status { online,
                              offline };

struct inventory_row {
  std::optional<std::string> m_id;
  std::optional<std::string> m_user_id;
  std::optional<std::string> m_workspace_id;
  std::optional<std::string> m_project_id;
  std::optional<std::string> m_cluster_id;
  std::optional<std::string> m_plan;
  std::optional<std::string> m_provider;
  std::optional<std::string> m_region;
  std::optional<inventory_status> m_status;
  std::optional<labels> m_labels;
};

struct listed_client : inventory_row {
  std::optional<std::string> m_endpoint;
  std::optional<std::string> m_agent;
  std::optional<std::string> m_channel;
  std::optional<std::string> m_version;
  std::optional<std::string> m_os;
  std::optional<std::string> m_arch;
  std::optional<std::string> m_protocol_version;
};

struct listed_tunnel : inventory_row {
  std::optional<std::string> m_client_id;
  std::optional<std::string> m_creation_date;
  std::optional<std::string> m_name;
  std::optional<std::string> m_type;
  std::optional<std::string> m_protocol;
  std::optional<std::string> m_host;
  std::optional<std::string> m_hostname;
  std::optional<std::string> m_tls_mode;
  std::optional<std::string> m_tls_min_version;
  std::optional<std::string> m_http_version;
  std::optional<std::vector<std::string>> m_geo_ip;
  std::optional<std::vector<std::string>> m_trusted_ips;
  std::optional<std::vector<std::string>> m_tls_alpns;
  std::optional<std::vector<std::string>> m_tls_ciphers;
  std::optional<bool> m_publish;
  std::optional<bool> m_mtls_auth;
  std::optional<bool> m_http_use_tls;
  std::optional<bool> m_upstream_tls;
  std::optional<bool> m_token_auth;
  std::optional<bool> m_rstream_auth;
  std::optional<bool> m_challenge_mode;
  std::optional<bool> m_datagram_guaranteed_delivery;
  std::optional<bool> m_allow_cross_region_routing;
  std::optional<std::uint16_t> m_port;
  std::optional<http_cors> m_http_cors;
  std::optional<std::string> m_guest_auth;
};

void to_json(nlohmann::json& out, const listed_client& row);
void to_json(nlohmann::json& out, const listed_tunnel& row);

using inventory_label_filter = std::map<std::string, std::optional<std::string>>;

struct client_filter {
  std::optional<std::string> m_id;
  std::optional<std::string> m_user_id;
  std::optional<std::string> m_agent;
  std::optional<std::string> m_channel;
  std::optional<std::string> m_version;
  std::optional<std::string> m_os;
  std::optional<std::string> m_arch;
  std::optional<std::string> m_protocol_version;
  std::optional<inventory_status> m_status;
  std::optional<inventory_label_filter> m_labels;
};

struct tunnel_filter {
  std::optional<std::string> m_id;
  std::optional<std::string> m_name;
  std::optional<std::string> m_type;
  std::optional<std::string> m_client_id;
  std::optional<std::string> m_user_id;
  std::optional<std::string> m_protocol;
  std::optional<std::string> m_hostname;
  std::optional<std::string> m_http_version;
  std::optional<inventory_status> m_status;
  std::optional<bool> m_publish;
  std::optional<inventory_label_filter> m_labels;
  std::optional<std::string> m_guest_auth;
};

struct inventory_filter {
  std::optional<client_filter> m_clients;
  std::optional<tunnel_filter> m_tunnels;
};

struct inventory_snapshot {
  std::vector<listed_client> m_clients;
  std::vector<listed_tunnel> m_tunnels;
  bool m_stale = false;
};

struct inventory_initial {
  std::string m_snapshot_at;
  inventory_snapshot m_snapshot;
};

enum class inventory_change { created,
                              updated,
                              deleted };

template <typename Row>
struct inventory_row_change {
  inventory_change m_change;
  Row m_row;
};

struct inventory_event {
  std::optional<std::string> m_id;
  std::optional<std::string> m_created_at;
  std::optional<std::string> m_user_id;
  std::optional<std::string> m_workspace_id;
  std::optional<std::string> m_project_id;
  std::optional<std::string> m_cluster_id;
  std::variant<inventory_initial, inventory_row_change<listed_client>, inventory_row_change<listed_tunnel>> m_value;
};

}  // namespace rstream::io_rstrm
