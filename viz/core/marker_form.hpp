#pragma once

// 마커 · 구역 입력 문자열 → map_marker/upsert 요청 (GUI 없는 순수 로직, web markers.ts 의 options · onClick 과 같은 규칙).
#include <cmath>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "srf_engine/msgs.hpp"
#include "srf_engine/util/i18n/text.hpp"

namespace srf_map::viz {

struct MarkerForm {
  std::string shape = "marker";  // marker | polygon | box | sphere
  std::string name;              // 비우면 자동
  std::string kind;
  std::string position;          // "x,y" — 마커 · 상자 · 구의 중심
  std::string points;            // 다각형: "x,y x,y x,y"
  std::string geometry;          // "z=0.1; yaw=90; size=0.3,0.3,0.2; min_z=0; max_z=2"
  std::string properties;        // "speed_limit=0.15; category=can"
};

inline std::string trim(std::string s) {
  const auto b = s.find_first_not_of(" \t");
  if (b == std::string::npos) return {};
  return s.substr(b, s.find_last_not_of(" \t") - b + 1);
}

// "a=1; b=2" → {{a,1},{b,2}}
inline std::vector<std::pair<std::string, std::string>> parse_fields(const std::string& text) {
  std::vector<std::pair<std::string, std::string>> out;
  std::istringstream stream(text);
  for (std::string part; std::getline(stream, part, ';');) {
    const auto eq = part.find('=');
    if (eq == std::string::npos) continue;
    out.emplace_back(trim(part.substr(0, eq)), trim(part.substr(eq + 1)));
  }
  return out;
}

inline double yaw_of(const srf_engine::msgs::Quaternion& q) {
  return std::atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.y * q.y + q.z * q.z));
}

inline std::string properties_text(const std::vector<srf_engine::msgs::KeyValue>& properties) {
  std::string out;
  for (const auto& kv : properties) out += (out.empty() ? "" : "; ") + kv.key + "=" + kv.value;
  return out;
}

namespace detail {
inline std::optional<std::pair<double, double>> parse_xy(const std::string& text) {
  double x = 0, y = 0;
  char comma = 0;
  std::istringstream in(text);
  if (in >> x >> comma >> y && comma == ',') return std::make_pair(x, y);
  return std::nullopt;
}
}  // namespace detail

// 실패하면 nullopt 와 error. used_names = 지금 있는 이름 (자동 이름이 겹치지 않게).
inline std::optional<srf_engine::msgs::MapMarkers> make_upsert(const MarkerForm& form, const std::set<std::string>& used_names, std::string& error) {
  using namespace srf_engine::msgs;
  double z = 0, yaw = 0, min_z = 0, max_z = 0;
  std::vector<double> size;
  for (const auto& [key, value] : parse_fields(form.geometry)) {
    try {
      if (key == "size") {
        std::istringstream in(value);
        for (std::string v; std::getline(in, v, ',');) size.push_back(std::stod(v));
      } else if (key == "z") z = std::stod(value);
      else if (key == "yaw") yaw = std::stod(value) * M_PI / 180.0;
      else if (key == "min_z") min_z = std::stod(value);
      else if (key == "max_z") max_z = std::stod(value);
    } catch (const std::exception&) {
      error = srf_engine::i18n::text("srf-map.marker_form.is_not_a_number", key.c_str(), value.c_str());
      return std::nullopt;
    }
  }
  std::vector<KeyValue> properties;
  for (const auto& [k, v] : parse_fields(form.properties)) properties.push_back({k, v});
  const std::string kind = trim(form.kind);
  std::string name = trim(form.name);
  const auto auto_name = [&](const std::string& prefix) {
    for (int i = 1;; ++i) {
      if (!used_names.count(prefix + "_" + std::to_string(i))) return prefix + "_" + std::to_string(i);
    }
  };
  const auto quat = [](double a) { return Quaternion{0, 0, std::sin(a / 2), std::cos(a / 2)}; };

  MapMarkers out;
  if (form.shape == "polygon") {
    MapZone zone;
    std::istringstream in(form.points);
    for (std::string token; in >> token;) {
      const auto xy = detail::parse_xy(token);
      if (!xy) {
        error = srf_engine::i18n::text("srf-map.marker_form.write_points_as_x_y", token.c_str());
        return std::nullopt;
      }
      zone.polygon.push_back({xy->first, xy->second, 0.0});
    }
    if (zone.polygon.size() < 3) {
      error = srf_engine::i18n::tr("srf-map.common.a_polygon_needs_at_least");
      return std::nullopt;
    }
    zone.name = name.empty() ? auto_name(kind.empty() ? "zone" : kind) : name;
    zone.kind = kind.empty() ? "info" : kind;
    zone.shape = "polygon";
    zone.min_z = min_z;
    zone.max_z = max_z;
    zone.properties = properties;
    out.zones.push_back(std::move(zone));
    return out;
  }
  const auto xy = detail::parse_xy(form.position);
  if (!xy) {
    error = srf_engine::i18n::tr("srf-map.marker_form.write_the_position_as_x");
    return std::nullopt;
  }
  const double sx = size.size() > 0 ? size[0] : 0, sy = size.size() > 1 ? size[1] : 0, sz = size.size() > 2 ? size[2] : 0;
  if (form.shape == "marker") {
    MapMarker m;
    m.name = name.empty() ? auto_name(kind.empty() ? "marker" : kind) : name;
    m.kind = kind.empty() ? "waypoint" : kind;
    m.pose.position = {xy->first, xy->second, z};
    m.pose.orientation = quat(yaw);
    m.scale = {sx, sy, sz};
    m.properties = properties;
    out.markers.push_back(std::move(m));
    return out;
  }
  if (form.shape != "box" && form.shape != "sphere") {
    error = srf_engine::i18n::text("srf-map.marker_form.unknown_tool", form.shape.c_str());
    return std::nullopt;
  }
  MapZone zone;
  zone.name = name.empty() ? auto_name(kind.empty() ? "zone" : kind) : name;
  zone.kind = kind.empty() ? "info" : kind;
  zone.shape = form.shape;
  zone.properties = properties;
  if (form.shape == "box") {
    const double height = sz > 0 ? sz : 1.0;
    zone.pose.position = {xy->first, xy->second, z + height / 2};
    zone.pose.orientation = quat(yaw);
    zone.size = {sx, sy, height};
  } else {
    zone.pose.position = {xy->first, xy->second, z};
    zone.size = {sx, 0, 0};  // 반지름
  }
  out.zones.push_back(std::move(zone));
  return out;
}

}  // namespace srf_map::viz
