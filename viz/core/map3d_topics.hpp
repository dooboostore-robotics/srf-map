#pragma once
// 3D 지도가 받는 토픽의 기본 이름 (App 이 자기 설정에서 읽어 플러그인에 준다). 화면에서 고른 것이 이것을 이긴다.
#include <optional>
#include <string>

#include "srf_engine/msgs.hpp"
#include "srf_engine/util/json.hpp"

namespace srf_map::viz {

struct Map3dTopics {
  std::string points = srf_engine::MAP_SURFACE_TOPIC_NAME;  // sensor_msgs/PointCloud2, 지금 쌓는 점
  std::string mesh = "point_cloud_reconstruction/mesh";     // nvblox_msgs/Mesh, 지금 쌓는 면 (재구성 노드)
  std::string splats_node = "gaussian_splatting";           // 스플랫을 만드는 노드: 있으면 그 fill_holes 의 칸 · 얼마나 만들었는지가 보인다
};

// 지금 쌓는 메시 전체를 받는 서비스 (Empty → nvblox_msgs/Mesh): 메시를 내는 노드의 <노드>/get_mesh
inline std::string mesh_service(const std::string& mesh_topic) {
  return mesh_topic.substr(0, mesh_topic.rfind('/') + 1) + "get_mesh";  // '/' 가 없으면 npos + 1 = 0
}

// 지금 불러온 지도 (map_name) 의 스플랫 수 — map_list 의 "splats" 칸. 불러온 지도가 없으면 0, 모르면 nullopt
inline std::optional<std::size_t> saved_splats(const std::string& map_list, const std::string& map_name) {
  if (map_name.empty()) return 0;
  const auto maps = srf_engine::Json::parse(map_list);
  if (!maps || !maps->is_array()) return std::nullopt;
  for (const auto& map : maps->as_array())
    if (map["name"].as_string() == map_name && map["splats"].is_number()) return static_cast<std::size_t>(map["splats"].as_double());
  return std::nullopt;
}

// 지금 불러온 지도 (map_name) 에 면이 있나 — map_list 의 "mesh" 칸. 불러온 지도가 없으면 false, 모르면 nullopt (면 토픽을 받아 보지 않고 안다)
inline std::optional<bool> saved_mesh(const std::string& map_list, const std::string& map_name) {
  if (map_name.empty()) return false;
  const auto maps = srf_engine::Json::parse(map_list);
  if (!maps || !maps->is_array()) return std::nullopt;
  for (const auto& map : maps->as_array())
    if (map["name"].as_string() == map_name && map["mesh"].is_bool()) return map["mesh"].as_bool();
  return std::nullopt;
}

// 구멍 채우기 칸 (규칙: srf_viz core/fill_choice.hpp) = 메시를 내는 노드 (토픽 이름의 '/' 앞) 의 fill_holes — 웹 map_surface.js 와 같다
inline constexpr const char* kFillParameter = "fill_holes";
inline constexpr const char* kFillInitial = "fill_holes_initial";  // 그 노드가 켜질 때의 값 (설정 파일)
inline constexpr const char* kFillHelp = "지금 쌓는 면: 재구성 노드의 fill_holes 를 바꾼다. 저장과 2D 지도는 그대로다 (저장할 때의 채우기는 SLAM / Map 패널)";
inline constexpr const char* kLoadedFillHelp = "저장된 면에 남은 구멍을 이 지름까지 이 화면에서만 메워 보인다. 파일과 로봇은 그대로다. 둘레의 모서리가 1000 개를 넘는 구멍은 남는다. 전부 채우려면 저장할 때 고른다 (SLAM / Map 패널)";
inline constexpr const char* kSplatsFillHelp = "스플랫 노드의 fill_holes 를 바꾼다: 저장하는 스플랫 (splats.ply) 의 구멍을 채운다. 3D 면 · 2D 지도의 설정과 따로다";
// 스플랫을 얼마나 만들었나 = 그 노드의 진단 (diagnostics) 의 글 ("만드는 중 35 % · 약 4 분"). 1 초마다 온다 — 웹 map_surface.js 와 같다
inline std::string splats_status(const std::string& splats_node) { return splats_node + ": 스플랫"; }
//   만드는 중이거나 탈이 났을 때 (level > 0: 멈췄다 · 맞는 사진이 없다 …) 만 보인다: 불러온 스플랫이 떠 있는데 "사진을 기다린다" 가 나오면 안 온 것처럼 읽힌다
inline bool shows_splats(int level, const std::string& message) { return level > 0 || message.starts_with("만드는 중"); }
inline constexpr const char* kSplatsProgressHelp = "지도를 저장하면 그때까지 만든 스플랫이 들어간다 (끝까지 기다리지 않아도 된다)";
inline std::string mesh_node(const std::string& mesh_topic) {
  const auto slash = mesh_topic.rfind('/');
  return slash == std::string::npos ? std::string() : mesh_topic.substr(0, slash);
}

// 지금 쌓는 3D 지도의 탈 = 재구성 노드 (mesh_node) 의 진단의 글 ("cpu 로 바뀌었다 — 까닭"): level > 0 일 때만 보인다
inline constexpr const char* kLiveStatus = ": 3D 지도";
inline constexpr const char* kLiveStatusHelp = "지금 쌓는 3D 지도를 만드는 노드의 진단";

// 면이 없을 때 화면에 적는 까닭 — 웹 map_surface.js 와 같다
inline constexpr const char* kNoMesh = "이 지도에는 면이 없다 — cartographer 의 map_surface_topic (또는 map_mesh_memory_mb) 을 켜고 다시 저장하면 생긴다";

inline constexpr const char* kNoSplats = "이 지도에는 스플랫이 없다 — 스플랫 노드와 map_saver 의 splats_save_service 를 켜고 저장하면 생긴다 (splats.ply)";

}  // namespace srf_map::viz
