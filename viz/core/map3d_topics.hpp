#pragma once
// 3D 지도가 받는 토픽의 기본 이름 (App 이 자기 설정에서 읽어 플러그인에 준다). 화면에서 고른 것이 이것을 이긴다.
#include <optional>
#include <string>

#include "srf_engine/util/i18n.hpp"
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
inline constexpr const char* kFillHelp = srf_engine::i18n::tr_later("Changes fill_holes of the reconstruction node, for the faces being built. Saved files and the 2D map stay as they are (filling for a save: SLAM / Map panel)");
inline constexpr const char* kLoadedFillHelp = srf_engine::i18n::tr_later("Closes the holes left in the saved faces up to this diameter, on this screen only. The file and the robot stay as they are. Holes with more than 1000 edges around them stay. To fill all of them, choose it when saving (SLAM / Map panel)");
inline constexpr const char* kSplatsFillHelp = srf_engine::i18n::tr_later("Changes fill_holes of the splat node: fills the holes of the splats that get saved (splats.ply). Separate from the settings of the 3D faces and the 2D map");
// 스플랫을 얼마나 만들었나 = 그 노드의 진단 (diagnostics) 의 글 ("building: 35 % · ~4 min"). 1 초마다 온다 — 웹 map_surface.js 와 같다
inline std::string splats_status(const std::string& splats_node) { return splats_node + ": splats"; }
//   만드는 중이거나 탈이 났을 때 (level > 0: 멈췄다 · 맞는 사진이 없다 …) 만 보인다: 불러온 스플랫이 떠 있는데 "사진을 기다린다" 가 나오면 안 온 것처럼 읽힌다
inline bool shows_splats(int level, const std::string& message) { return level > 0 || message.starts_with("building: "); }
// 그 글 "무엇: 자세한 것" 의 앞부분을 화면의 언어로 — 웹 map_surface.js 와 같다
inline std::string status_text(const std::string& message) {
  using srf_engine::i18n::tr_later;
  static constexpr const char* kHeads[] = {tr_later("building"), tr_later("stopped"), tr_later("no photo fits"), tr_later("now on the cpu"), tr_later("the GPU failed, the map until then is lost"), tr_later("the GPU failed, building the map again")};
  const auto end = message.find(": ");
  for (const char* head : kHeads) if (message.substr(0, end) == head) return srf_engine::i18n::tr(head) + (end == std::string::npos ? std::string() : message.substr(end));
  return message;
}
inline constexpr const char* kSplatsProgressHelp = srf_engine::i18n::tr_later("Saving the map keeps the splats made so far (no need to wait for the end)");
inline std::string mesh_node(const std::string& mesh_topic) {
  const auto slash = mesh_topic.rfind('/');
  return slash == std::string::npos ? std::string() : mesh_topic.substr(0, slash);
}

// 지금 쌓는 3D 지도의 탈 = 재구성 노드 (mesh_node) 의 진단의 글 ("now on the cpu: 까닭"): level > 0 일 때만 보인다
inline constexpr const char* kLiveStatus = ": 3D map";
inline constexpr const char* kLiveStatusHelp = srf_engine::i18n::tr_later("Diagnostics of the node that builds the 3D map");

// 면이 없을 때 화면에 적는 까닭 — 웹 map_surface.js 와 같다
inline constexpr const char* kNoMesh = srf_engine::i18n::tr_later("This map has no faces. Turn on map_surface_topic (or map_mesh_memory_mb) of cartographer and save it again");

inline constexpr const char* kNoSplats = srf_engine::i18n::tr_later("This map has no splats. Turn on the splat node and splats_save_service of map_saver, then save (splats.ply)");

}  // namespace srf_map::viz
