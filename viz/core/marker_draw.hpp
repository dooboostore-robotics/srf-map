#pragma once

// 마커 · 구역을 지도 · 3D 에 그릴 때 쓰는 GUI 없는 규칙 (web markers/marker.ts · MarkerOverlay.ts 와 같다).
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "srf_engine/util/i18n/text.hpp"
#include "marker_form.hpp"

namespace srf_map::viz {

inline std::string property(const std::vector<srf_engine::msgs::KeyValue>& properties, const std::string& key) {
  for (const auto& kv : properties) {
    if (kv.key == key) return kv.value;
  }
  return {};
}

// 색: properties.color ("#rrggbb" 또는 "r,g,b") → kind 기본색 → 보라
inline std::array<int, 3> item_color(const std::string& kind, const std::vector<srf_engine::msgs::KeyValue>& properties) {
  const std::string own = property(properties, "color");
  unsigned hex[3] = {0, 0, 0};
  if (own.size() == 7 && own[0] == '#' && std::sscanf(own.c_str() + 1, "%2x%2x%2x", &hex[0], &hex[1], &hex[2]) == 3)
    return {static_cast<int>(hex[0]), static_cast<int>(hex[1]), static_cast<int>(hex[2])};
  std::array<int, 3> rgb{};
  char tail = 0;
  if (std::sscanf(own.c_str(), "%d,%d,%d%c", &rgb[0], &rgb[1], &rgb[2], &tail) == 3 &&
      rgb[0] >= 0 && rgb[0] <= 255 && rgb[1] >= 0 && rgb[1] <= 255 && rgb[2] >= 0 && rgb[2] <= 255)
    return rgb;
  static const std::pair<const char*, std::array<int, 3>> kinds[] = {
      {"keepout", {255, 82, 72}}, {"speed", {255, 176, 46}}, {"info", {92, 156, 255}}, {"cell", {120, 170, 255}},
      {"gate", {255, 209, 102}},  {"bin", {92, 200, 120}},   {"dynamic", {255, 122, 182}}};
  for (const auto& [name, color] : kinds) {
    if (kind == name) return color;
  }
  return {176, 132, 255};
}

// 구역의 바닥 투영 (상자 = 회전한 네 모서리, 구 = 32각형, 다각형 · path = 그 점들)
inline std::vector<std::pair<double, double>> footprint(const srf_engine::msgs::MapZone& zone) {
  std::vector<std::pair<double, double>> out;
  if (zone.shape == "polygon" || zone.shape == "path") {
    for (const auto& p : zone.polygon) out.emplace_back(p.x, p.y);
    return out;
  }
  const auto& c = zone.pose.position;
  if (zone.shape == "sphere") {
    for (int i = 0; i < 32; ++i) {
      const double a = i / 32.0 * 2 * M_PI;
      out.emplace_back(c.x + zone.size.x * std::cos(a), c.y + zone.size.x * std::sin(a));
    }
    return out;
  }
  const double yaw = yaw_of(zone.pose.orientation), hx = zone.size.x / 2, hy = zone.size.y / 2;
  for (const auto& [x, y] : {std::pair{-hx, -hy}, {hx, -hy}, {hx, hy}, {-hx, hy}})
    out.emplace_back(c.x + x * std::cos(yaw) - y * std::sin(yaw), c.y + x * std::sin(yaw) + y * std::cos(yaw));
  return out;
}

// 부피가 있는 마커 크기 " 17×7×4 cm" (scale x·y·z 가 모두 있을 때만)
inline std::string size_text(const srf_engine::msgs::MapMarker& m) {
  if (!(m.scale.x > 0 && m.scale.y > 0 && m.scale.z > 0)) return {};
  char text[64];
  std::snprintf(text, sizeof text, " %.0f×%.0f×%.0f cm", m.scale.x * 100, m.scale.y * 100, m.scale.z * 100);
  return text;
}

// 2D 라벨: [🔒 ]이름[ class][ 크기][ z0.00][ 누움 N° | 섬]
inline std::string marker_label(const srf_engine::msgs::MapMarker& m) {
  const std::string pose = property(m.properties, "pose"), klass = property(m.properties, "class");
  std::string out = (property(m.properties, "locked") == "yes" ? "🔒 " : "") + m.name + (klass.empty() ? "" : " " + klass) + size_text(m);
  char text[48];
  if (m.pose.position.z != 0) {
    std::snprintf(text, sizeof text, " z%.2f", m.pose.position.z);
    out += text;
  }
  if (pose == "lying") {
    out += " " + srf_engine::i18n::text("srf-map.marker_draw.lying", std::lround(std::fmod(yaw_of(m.pose.orientation) * 180 / M_PI + 360, 180)));
  } else if (pose == "standing") {
    out += std::string(" ") + srf_engine::i18n::tr("srf-map.common.standing");
  }
  return out;
}

// "k=v; ..." 의 key 값을 바꾸거나 끝에 붙인다 (지도 클릭으로 크기를 정할 때)
inline std::string set_field(const std::string& text, const std::string& key, const std::string& value) {
  std::string out;
  bool done = false;
  for (auto [k, v] : parse_fields(text)) {
    if (k == key) {
      v = value;
      done = true;
    }
    out += (out.empty() ? "" : "; ") + k + "=" + v;
  }
  return done ? out : out + (out.empty() ? "" : "; ") + key + "=" + value;
}

}  // namespace srf_map::viz
