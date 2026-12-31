#include "core/marker_catalog.hpp"

#include <cstdio>

#include "srf_engine/math.hpp"
#include "srf_engine/qos.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/core/services/topic_service.hpp"

namespace srf_map::viz {

namespace core = srf_viz::core;
namespace msgs = srf_engine::msgs;

namespace {
bool ground(const msgs::MapZone& zone) { return zone.shape == "polygon" || zone.shape == "path"; }

constexpr core::Color kZone{80, 200, 160};
}  // namespace

std::string MarkerCatalog::Row::text() const {
  char where[80];
  std::snprintf(where, sizeof(where), "(%.2f, %.2f, %.2f)", x, y, z);
  return shape + " " + name + "  ·  " + kind + (persistent ? "" : std::string(" ") + srf_viz::tr("srf-map.common.temporary")) + "  " + where;
}

MarkerCatalog::MarkerCatalog(core::TopicService& topics) : slot_(topics.subscribe<msgs::MapMarkers>("map_markers", srf_engine::QOS_LATCHED)) {}

std::vector<MarkerCatalog::Row> MarkerCatalog::rows() const {
  std::vector<Row> out;
  const auto data = slot_.latest();
  if (!data) return out;
  for (const auto& z : data->zones) {
    Row row{z.shape, z.name, z.kind, z.persistent, z.pose.position.x, z.pose.position.y, z.pose.position.z};
    if (ground(z) && !z.polygon.empty()) {
      row.x = row.y = 0.0;
      for (const auto& p : z.polygon) {
        row.x += p.x;
        row.y += p.y;
      }
      row.x /= static_cast<double>(z.polygon.size());
      row.y /= static_cast<double>(z.polygon.size());
      row.z = z.min_z;
    }
    out.push_back(std::move(row));
  }
  for (const auto& m : data->markers) {
    out.push_back({"●", m.name, m.kind, m.persistent, m.pose.position.x, m.pose.position.y, m.pose.position.z});
  }
  return out;
}

std::size_t MarkerCatalog::zone_count() const {
  const auto data = slot_.latest();
  return data ? data->zones.size() : 0;
}

std::size_t MarkerCatalog::marker_count() const {
  const auto data = slot_.latest();
  return data ? data->markers.size() : 0;
}

std::vector<core::PoseListLayer::Item> MarkerCatalog::points() const {
  std::vector<core::PoseListLayer::Item> out;
  const auto data = slot_.latest();
  if (!data) return out;
  for (const auto& m : data->markers) {
    out.push_back({{m.pose.position.x, m.pose.position.y, srf_engine::math::yaw_of(m.pose.orientation)}, m.name, true});
  }
  for (const auto& z : data->zones) {
    if (!ground(z)) out.push_back({{z.pose.position.x, z.pose.position.y, 0.0}, z.name, false});
  }
  return out;
}

std::vector<core::PolygonLayer::Item> MarkerCatalog::areas() const {
  std::vector<core::PolygonLayer::Item> out;
  const auto data = slot_.latest();
  if (!data) return out;
  for (const auto& z : data->zones) {
    if (!ground(z)) continue;
    core::PolygonLayer::Item item{{}, z.name, kZone};
    for (const auto& p : z.polygon) item.points.push_back({p.x, p.y});
    out.push_back(std::move(item));
  }
  return out;
}

}  // namespace srf_map::viz
