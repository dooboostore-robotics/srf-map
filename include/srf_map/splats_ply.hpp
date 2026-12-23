#pragma once
// 지도 폴더의 splats.ply (3D Gaussian Splatting 의 표준 .ply — gaussian_splatting/save 가 적는 것): 머리만 읽고, 몸은 적힌 그대로 토픽으로 나간다.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "srf_engine/msgs.hpp"

namespace srf_map {

inline constexpr const char* SPLATS_FILE_NAME = "splats.ply";

struct SplatsHeader {
  std::size_t count = 0;                            // 스플랫 수
  std::uint32_t step = 0;                           // 스플랫 하나의 바이트
  std::size_t begin = 0;                            // 몸이 시작하는 자리
  std::vector<srf_engine::msgs::PointField> fields;  // .ply 의 칸 이름 그대로 (x · f_dc_0 · scale_0 …)
};
// 없는 · 못 읽는 파일이거나, 칸이 float 이 아니거나, 스플랫에 꼭 있어야 할 칸이 없거나, 몸이 모자라면 nullopt
[[nodiscard]] std::optional<SplatsHeader> read_splats_header(const std::string& path);

}  // namespace srf_map
