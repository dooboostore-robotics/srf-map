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
};

// 전체 메시를 다시 달라는 서비스 (std_srvs/Trigger): 메시를 내는 노드의 <노드>/resend_mesh. 불러온 지도의 면은 이름에 노드가 없다
inline std::string resend_service(const std::string& mesh_topic) {
  if (mesh_topic == srf_engine::MAP_MESH_LOADED_TOPIC_NAME) return "map_server/resend_mesh";
  return mesh_topic.substr(0, mesh_topic.rfind('/') + 1) + "resend_mesh";  // '/' 가 없으면 npos + 1 = 0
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
inline std::string mesh_node(const std::string& mesh_topic) {
  const auto slash = mesh_topic.rfind('/');
  return slash == std::string::npos ? std::string() : mesh_topic.substr(0, slash);
}

// 면이 없을 때 화면에 적는 까닭 — 웹 map_surface.js 와 같다
inline constexpr const char* kNoMesh = "이 지도에는 면이 없다 — cartographer 의 map_surface_topic (또는 map_mesh_memory_mb) 을 켜고 다시 저장하면 생긴다";

}  // namespace srf_map::viz
