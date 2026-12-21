#pragma once

// map_surface (PointCloud2: x y z [rgb], map 좌표) 를 색 점으로 푼다 — web map_surface.js 의 decode 와 같은 규칙.
// rgb 의 맨 위 바이트가 0 이 아니면 "불러온 지도의 점" (point_cloud_reconstruction 이 표시한다).
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

#include "srf_engine/msgs.hpp"

namespace srf_map::viz {

struct SurfacePoints {
  std::vector<float> xyz;           // 점마다 3개
  std::vector<std::uint32_t> rgb;   // 0xRRGGBB
  [[nodiscard]] std::size_t count() const { return rgb.size(); }
};

// [0] = 지금 쌓은 점, [1] = 불러온 점. 모양이 맞지 않으면 nullopt.
inline std::optional<std::array<SurfacePoints, 2>> decode_surface(const srf_engine::msgs::PointCloud2& cloud) {
  const srf_engine::msgs::PointField *fx = nullptr, *fy = nullptr, *fz = nullptr, *frgb = nullptr;
  for (const auto& f : cloud.fields) {
    if (f.name == "x") fx = &f;
    else if (f.name == "y") fy = &f;
    else if (f.name == "z") fz = &f;
    else if (f.name == "rgb") frgb = &f;
  }
  const std::size_t count = static_cast<std::size_t>(cloud.width) * cloud.height, step = cloud.point_step;
  if (!fx || !fy || !fz || step < 12 || cloud.is_bigendian || cloud.data.size() < count * step) return std::nullopt;
  const auto f32 = [&](std::size_t at) {
    float v;
    std::memcpy(&v, cloud.data.data() + at, sizeof v);
    return v;
  };
  std::array<SurfacePoints, 2> out;
  for (std::size_t k = 0; k < count; ++k) {
    const std::size_t at = k * step;
    std::uint32_t rgb = 0xb4b4b4;
    std::size_t part = 0;
    if (frgb) {
      std::memcpy(&rgb, cloud.data.data() + at + frgb->offset, sizeof rgb);
      part = (rgb >> 24) ? 1 : 0;
    }
    auto& set = out[part];
    set.xyz.insert(set.xyz.end(), {f32(at + fx->offset), f32(at + fy->offset), f32(at + fz->offset)});
    set.rgb.push_back(rgb & 0xffffff);
  }
  return out;
}

}  // namespace srf_map::viz
