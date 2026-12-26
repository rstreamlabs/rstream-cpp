// See LICENSE file in the project root for license information.

#include "inventory_wire.hpp"

#include <algorithm>
#include <limits>
#include <type_traits>

#include "../error.hpp"

namespace rstream::io_rstrm::detail {
namespace {

[[noreturn]] void malformed()
{
  throw boost::system::system_error(error::code::protocol_error);
}

void require_object(const nlohmann::json& value)
{
  if (!value.is_object()) malformed();
}

template <typename T>
void read_field(const nlohmann::json& object, const char* name, std::optional<T>& out)
{
  const auto it = object.find(name);
  if (it == object.end()) return;
  if constexpr (std::is_same_v<T, inventory_status>) {
    if (*it == "online")
      out = inventory_status::online;
    else if (*it == "offline")
      out = inventory_status::offline;
    else
      malformed();
  }
  else if constexpr (std::is_same_v<T, std::uint16_t>) {
    if (!it->is_number_unsigned() || *it == 0 || it->get<std::uint64_t>() > std::numeric_limits<T>::max()) malformed();
    out = it->get<T>();
  }
  else if constexpr (std::is_same_v<T, http_cors>) {
    require_object(*it);
    http_cors cors;
    cors.m_allowed_origins   = it->value("allowed_origins", cors.m_allowed_origins);
    cors.m_allowed_methods   = it->value("allowed_methods", cors.m_allowed_methods);
    cors.m_allowed_headers   = it->value("allowed_headers", cors.m_allowed_headers);
    cors.m_exposed_headers   = it->value("exposed_headers", cors.m_exposed_headers);
    cors.m_allow_credentials = it->value("allow_credentials", false);
    cors.m_max_age           = it->value("max_age", std::int64_t{});
    out                      = std::move(cors);
  }
  else {
    out = it->template get<T>();
  }
}

void read_common(const nlohmann::json& object, inventory_row& row)
{
  require_object(object);
  read_field(object, "id", row.m_id);
  read_field(object, "user_id", row.m_user_id);
  read_field(object, "workspace_id", row.m_workspace_id);
  read_field(object, "project_id", row.m_project_id);
  read_field(object, "cluster_id", row.m_cluster_id);
  read_field(object, "plan", row.m_plan);
  read_field(object, "provider", row.m_provider);
  read_field(object, "region", row.m_region);
  read_field(object, "status", row.m_status);
  read_field(object, "labels", row.m_labels);
}

listed_client read_client(const nlohmann::json& object)
{
  listed_client row;
  read_common(object, row);
  read_field(object, "endpoint", row.m_endpoint);
  read_field(object, "agent", row.m_agent);
  read_field(object, "channel", row.m_channel);
  read_field(object, "version", row.m_version);
  read_field(object, "os", row.m_os);
  read_field(object, "arch", row.m_arch);
  read_field(object, "protocol_version", row.m_protocol_version);
  return row;
}

listed_tunnel read_tunnel(const nlohmann::json& object)
{
  listed_tunnel row;
  read_common(object, row);
  read_field(object, "client_id", row.m_client_id);
  read_field(object, "creation_date", row.m_creation_date);
  read_field(object, "name", row.m_name);
  read_field(object, "type", row.m_type);
  read_field(object, "protocol", row.m_protocol);
  read_field(object, "host", row.m_host);
  read_field(object, "hostname", row.m_hostname);
  read_field(object, "tls_mode", row.m_tls_mode);
  read_field(object, "tls_min_version", row.m_tls_min_version);
  read_field(object, "http_version", row.m_http_version);
  read_field(object, "geo_ip", row.m_geo_ip);
  read_field(object, "trusted_ips", row.m_trusted_ips);
  read_field(object, "tls_alpns", row.m_tls_alpns);
  read_field(object, "tls_ciphers", row.m_tls_ciphers);
  read_field(object, "publish", row.m_publish);
  read_field(object, "mtls_auth", row.m_mtls_auth);
  read_field(object, "http_use_tls", row.m_http_use_tls);
  read_field(object, "upstream_tls", row.m_upstream_tls);
  read_field(object, "token_auth", row.m_token_auth);
  read_field(object, "rstream_auth", row.m_rstream_auth);
  read_field(object, "guest_auth", row.m_guest_auth);
  read_field(object, "challenge_mode", row.m_challenge_mode);
  read_field(object, "datagram_guaranteed_delivery", row.m_datagram_guaranteed_delivery);
  read_field(object, "allow_cross_region_routing", row.m_allow_cross_region_routing);
  read_field(object, "port", row.m_port);
  read_field(object, "http_cors", row.m_http_cors);
  return row;
}

template <typename Row>
auto read_rows(const nlohmann::json& items, Row (*read)(const nlohmann::json&))
{
  if (!items.is_array()) malformed();
  std::vector<Row> result;
  result.reserve(items.size());
  for (const auto& item : items) result.emplace_back(read(item));
  return result;
}

template <typename T>
void put(nlohmann::json& object, const char* name, const std::optional<T>& value)
{
  if (!value) return;
  if constexpr (std::is_same_v<T, inventory_status>)
    object[name] = *value == inventory_status::online ? "online" : "offline";
  else if constexpr (std::is_same_v<T, inventory_label_filter>) {
    auto values = nlohmann::json::object();
    for (const auto& [key, expected] : *value) values[key] = expected ? nlohmann::json(*expected) : nlohmann::json(nullptr);
    object[name] = std::move(values);
  }
  else if constexpr (std::is_same_v<T, http_cors>) {
    object[name] = {{"allowed_origins", value->m_allowed_origins}, {"allowed_methods", value->m_allowed_methods}, {"allowed_headers", value->m_allowed_headers}, {"exposed_headers", value->m_exposed_headers}, {"allow_credentials", value->m_allow_credentials}, {"max_age", value->m_max_age}};
  }
  else
    object[name] = *value;
}

nlohmann::json fields(const client_filter& filters)
{
  auto object = nlohmann::json::object();
  put(object, "id", filters.m_id);
  put(object, "user_id", filters.m_user_id);
  put(object, "agent", filters.m_agent);
  put(object, "channel", filters.m_channel);
  put(object, "version", filters.m_version);
  put(object, "os", filters.m_os);
  put(object, "arch", filters.m_arch);
  put(object, "protocol_version", filters.m_protocol_version);
  put(object, "status", filters.m_status);
  put(object, "labels", filters.m_labels);
  return object;
}

nlohmann::json fields(const tunnel_filter& filters)
{
  auto object = nlohmann::json::object();
  put(object, "id", filters.m_id);
  put(object, "name", filters.m_name);
  put(object, "type", filters.m_type);
  put(object, "client_id", filters.m_client_id);
  put(object, "user_id", filters.m_user_id);
  put(object, "protocol", filters.m_protocol);
  put(object, "hostname", filters.m_hostname);
  put(object, "guest_auth", filters.m_guest_auth);
  put(object, "http_version", filters.m_http_version);
  put(object, "status", filters.m_status);
  put(object, "publish", filters.m_publish);
  put(object, "labels", filters.m_labels);
  return object;
}

nlohmann::json list_params(nlohmann::json filter, std::optional<unsigned> limit)
{
  auto object = nlohmann::json::object();
  if (!filter.empty()) object["filters"] = std::move(filter);
  if (limit == 0) throw boost::system::system_error(error::code::invalid_configuration);
  put(object, "limit", limit);
  return object;
}

template <typename T>
void apply(std::vector<T>& rows, inventory_row_change<T> change)
{
  if (!change.m_row.m_id || change.m_row.m_id->empty()) malformed();
  const auto match = std::find_if(rows.begin(), rows.end(), [&](const T& row) { return row.m_id == change.m_row.m_id; });
  if (change.m_change == inventory_change::deleted) {
    if (match != rows.end()) rows.erase(match);
  }
  else if (match == rows.end())
    rows.push_back(std::move(change.m_row));
  else
    *match = std::move(change.m_row);
}

}  // namespace

std::vector<listed_client> inventory_clients(const nlohmann::json& rows) { return read_rows(rows, read_client); }
std::vector<listed_tunnel> inventory_tunnels(const nlohmann::json& rows) { return read_rows(rows, read_tunnel); }

nlohmann::json inventory_params(const client_filter& filters, std::optional<unsigned> limit) { return list_params(fields(filters), limit); }
nlohmann::json inventory_params(const tunnel_filter& filters, std::optional<unsigned> limit) { return list_params(fields(filters), limit); }
nlohmann::json inventory_params(const inventory_filter& filters)
{
  auto object = nlohmann::json::object();
  if (filters.m_clients) object["clients"] = fields(*filters.m_clients);
  if (filters.m_tunnels) object["tunnels"] = fields(*filters.m_tunnels);
  return object;
}

std::optional<inventory_event> inventory_message(const nlohmann::json& message, const inventory_filter& filters)
{
  require_object(message);
  const auto type    = message.at("type").get<std::string>();
  const bool clients = filters.m_clients.has_value() || !filters.m_tunnels;
  const bool tunnels = filters.m_tunnels.has_value() || !filters.m_clients;
  inventory_event event;
  if (type == "state.initial") {
    const auto& object = message.at("object");
    inventory_initial initial;
    initial.m_snapshot_at = object.at("snapshot_at").get<std::string>();
    if (clients) initial.m_snapshot.m_clients = inventory_clients(object.at("clients"));
    if (tunnels) initial.m_snapshot.m_tunnels = inventory_tunnels(object.at("tunnels"));
    event.m_value = std::move(initial);
  }
  else {
    const auto dot = type.find('.');
    if (dot == std::string::npos) return std::nullopt;
    const auto kind   = type.substr(0, dot);
    const auto action = type.substr(dot + 1);
    if (!(kind == "client" && clients) && !(kind == "tunnel" && tunnels)) return std::nullopt;
    if (action != "created" && action != "updated" && action != "deleted") return std::nullopt;
    const auto change  = action == "created" ? inventory_change::created : action == "updated" ? inventory_change::updated
                                                                                               : inventory_change::deleted;
    const auto& object = message.at("object");
    const auto& id     = object.at("id");
    if (!id.is_string() || id.get_ref<const std::string&>().empty()) malformed();
    if (kind == "client")
      event.m_value = inventory_row_change<listed_client>{change, read_client(object)};
    else
      event.m_value = inventory_row_change<listed_tunnel>{change, read_tunnel(object)};
  }
  read_field(message, "id", event.m_id);
  read_field(message, "created_at", event.m_created_at);
  read_field(message, "user_id", event.m_user_id);
  read_field(message, "workspace_id", event.m_workspace_id);
  read_field(message, "project_id", event.m_project_id);
  read_field(message, "cluster_id", event.m_cluster_id);
  return event;
}

void apply_inventory_event(inventory_snapshot& state, bool& ready, inventory_event event)
{
  if (auto* initial = std::get_if<inventory_initial>(&event.m_value)) {
    state = std::move(initial->m_snapshot);
    ready = true;
    return;
  }
  if (!ready) malformed();
  if (auto* client = std::get_if<inventory_row_change<listed_client>>(&event.m_value))
    apply(state.m_clients, std::move(*client));
  else
    apply(state.m_tunnels, std::get<inventory_row_change<listed_tunnel>>(std::move(event.m_value)));
}

}  // namespace rstream::io_rstrm::detail

namespace rstream::io_rstrm {

void to_json(nlohmann::json& out, const listed_client& row)
{
  out = nlohmann::json::object();
  detail::put(out, "id", row.m_id);
  detail::put(out, "user_id", row.m_user_id);
  detail::put(out, "workspace_id", row.m_workspace_id);
  detail::put(out, "project_id", row.m_project_id);
  detail::put(out, "cluster_id", row.m_cluster_id);
  detail::put(out, "plan", row.m_plan);
  detail::put(out, "provider", row.m_provider);
  detail::put(out, "region", row.m_region);
  detail::put(out, "status", row.m_status);
  detail::put(out, "labels", row.m_labels);
  detail::put(out, "endpoint", row.m_endpoint);
  detail::put(out, "agent", row.m_agent);
  detail::put(out, "channel", row.m_channel);
  detail::put(out, "version", row.m_version);
  detail::put(out, "os", row.m_os);
  detail::put(out, "arch", row.m_arch);
  detail::put(out, "protocol_version", row.m_protocol_version);
}

void to_json(nlohmann::json& out, const listed_tunnel& row)
{
  out = nlohmann::json::object();
  detail::put(out, "id", row.m_id);
  detail::put(out, "user_id", row.m_user_id);
  detail::put(out, "workspace_id", row.m_workspace_id);
  detail::put(out, "project_id", row.m_project_id);
  detail::put(out, "cluster_id", row.m_cluster_id);
  detail::put(out, "plan", row.m_plan);
  detail::put(out, "provider", row.m_provider);
  detail::put(out, "region", row.m_region);
  detail::put(out, "status", row.m_status);
  detail::put(out, "labels", row.m_labels);
  detail::put(out, "client_id", row.m_client_id);
  detail::put(out, "creation_date", row.m_creation_date);
  detail::put(out, "name", row.m_name);
  detail::put(out, "type", row.m_type);
  detail::put(out, "protocol", row.m_protocol);
  detail::put(out, "host", row.m_host);
  detail::put(out, "hostname", row.m_hostname);
  detail::put(out, "tls_mode", row.m_tls_mode);
  detail::put(out, "tls_min_version", row.m_tls_min_version);
  detail::put(out, "http_version", row.m_http_version);
  detail::put(out, "geo_ip", row.m_geo_ip);
  detail::put(out, "trusted_ips", row.m_trusted_ips);
  detail::put(out, "tls_alpns", row.m_tls_alpns);
  detail::put(out, "tls_ciphers", row.m_tls_ciphers);
  detail::put(out, "publish", row.m_publish);
  detail::put(out, "mtls_auth", row.m_mtls_auth);
  detail::put(out, "http_use_tls", row.m_http_use_tls);
  detail::put(out, "upstream_tls", row.m_upstream_tls);
  detail::put(out, "token_auth", row.m_token_auth);
  detail::put(out, "rstream_auth", row.m_rstream_auth);
  detail::put(out, "guest_auth", row.m_guest_auth);
  detail::put(out, "challenge_mode", row.m_challenge_mode);
  detail::put(out, "datagram_guaranteed_delivery", row.m_datagram_guaranteed_delivery);
  detail::put(out, "allow_cross_region_routing", row.m_allow_cross_region_routing);
  detail::put(out, "port", row.m_port);
  detail::put(out, "http_cors", row.m_http_cors);
}

}  // namespace rstream::io_rstrm
