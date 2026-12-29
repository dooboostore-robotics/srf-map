#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "srf_map/map_srv.hpp"
#include "srf_engine/cloud_io.hpp"
#include "srf_engine/node.hpp"
#include "srf_tf/buffer.hpp"
#include "srf_tf/tf_topics.hpp"

namespace srf_map {

// srf map_catalog: 지도 목록/선택 UI를 담당하고, 실제 로드/저장은
// map_server(nav2)와 map_saver(nav2) 서비스에 맡긴다.
// - <name>/load_map (LoadMap): 지도 이름을 불러오고 localization 모드로.
// - <name>/save_map (SaveMap): maps_directory/<이름>/map.yaml + map.pgm 저장. 빈 이름이면 날짜/시각.
//   3D 지도 (map_surface) 가 오고 있으면 map_saver 가 같은 폴더에 surface.ply 도 적는다.
// - <name>/delete_map (DeleteMap): maps_directory/<이름> 폴더를 지운다.
// - <name>/get_map_image (String{name,offset,length} -> String{ok,total,yaml(offset 0 일 때),pgm(base64 조각)}): 지도 편집기용. map.pgm 을 그대로 준다.
//   서비스 문자열은 64KB 까지라 (u16 길이) 조각으로 주고받는다.
// - <name>/put_map_image (String{name,from?,offset,total,pgm(base64 조각)} -> String{ok,message}): 편집한 map.pgm 을 저장한다.
//   이미 있는 지도면 map.pgm.bak 으로 백업하고 덮어쓰고, 새 이름이면 from 지도의 map.yaml·markers.yaml 을 복사해 만든다.
//   지금 불러온 지도를 고쳤으면 바로 다시 불러온다 (자세는 이어서).
// - <name>/replace_map (String{from,to,files} -> String{ok,message}): put_map_file 로 다 받아 둔 지도 from ("<to>.<16 진수 8 자리>.copying") 을 to 로 옮긴다. 옛 to 의 파일은 .bak 으로.
// - <name>/unload_map (Empty): 지도만 내리고 폴더는 남긴다.
// - <name>/set_slam_mode (String -> Bool): mapping/localization/idle 전환.
//   CartographerNode의 mode 파라미터를 표준 set_parameters 서비스로 바꾼다.
// - map_list (String JSON, latch): maps_directory 아래 지도들 [{"name": "...", "origin": "...", "id": "...", "mesh": false, "splats": 0}, ...] 이름순 — origin · id 는 폴더의 map.id (없으면 ""), mesh = surface.ply 에 면이 있다, splats = splats.ply 의 스플랫 수 (0 = 없다).
//   origin = 만들 때 정하고 안 바뀐다 (복사 · 편집해도 같은 계보), id = 저장 · 편집할 때마다 새로 쓴다. 복사하면 둘 다 따라간다
// - map_name (String, latch): 지금 불러온 지도 이름. 없으면 빈 문자열
// - map_status (String, latch): 마지막 결과
// - 지도 마커(map_marker 노드)와 묶는다: 불러오면 <지도 폴더>/markers.yaml을 load, 저장하면 save,
//   내리거나 지우면 clear. 파라미터 map_marker(기본 "map_marker", 빈 문자열이면 묶지 않음).
// 영속 (state_file, 예: maps/map.json — 다시 켜면 마지막 지도·위치로 시작한다):
//   {"map": 지금 지도 이름, "pose": {"x","y","yaw","frame"}, "pose_source": initialpose|tracked|restored, "updated": 시각}
//   바로 저장: 지도 load·save·unload·delete·mapping 전환, initialpose, 움직일 때 (pose_save_period 마다 보고
//   pose_save_distance·pose_save_angle 넘게 바뀌었으면). 임시 파일 → 이름 바꾸기 (쓰다 꺼져도 앞 파일이 남는다).
//   켤 때 (restore): startup_map(강제) > 파일의 map > default_map 을 불러오고,
//     restore=map_and_pose 면 파일의 위치를 initialpose 로 (σ 10 cm · 5°, 꺼진 동안 밀렸을 수 있다),
//     restore=map 이면 지도의 출발 마커로 (시뮬레이터: 켤 때마다 로봇이 출발점에 다시 놓인다), off 면 안 불러온다.
// 지도 폴더의 map.id: origin (처음 정한 뒤 안 바뀐다) · id (고칠 때마다 새로)
struct MapIds {
  std::string origin;
  std::string id;
  bool operator==(const MapIds&) const = default;
};

class MapCatalogNode final : public srf_engine::Node {
 public:
  explicit MapCatalogNode(srf_engine::Context& context, std::string name = "map_catalog",
                      std::map<std::string, srf_engine::ParamValue> parameters = {});
  ~MapCatalogNode() override;

  MapCatalogNode(const MapCatalogNode&) = delete;
  MapCatalogNode& operator=(const MapCatalogNode&) = delete;

  [[nodiscard]] std::string loaded_name() const;
  [[nodiscard]] std::vector<std::string> names() const;
  [[nodiscard]] std::string status() const;

 private:
  void refresh();
  srf_map::LoadMapResponse on_load(const srf_map::LoadMapRequest& request);
  srf_map::SaveMapResponse on_save(const srf_map::SaveMapRequest& request);
  srf_map::DeleteMapResponse on_delete(const srf_map::DeleteMapRequest& request);
  srf_engine::msgs::Empty on_unload(const srf_engine::msgs::Empty& request);
  srf_engine::msgs::String on_get_image(const srf_engine::msgs::String& request);
  srf_engine::msgs::String on_put_image(const srf_engine::msgs::String& request);
  // 지도 폴더의 파일 하나를 조각으로 주고받는다 (다른 로봇에서 지도를 가져올 때 — viz-web 의 map/copy 가 부른다)
  GetMapFileResponse on_get_file(const GetMapFileRequest& request);
  PutMapFileResponse on_put_file(const PutMapFileRequest& request);
  srf_engine::msgs::String on_replace(const srf_engine::msgs::String& request);
  std::mutex image_mutex_;
  std::string image_name_, image_bytes_;  // put_map_image 가 조각을 모으는 중인 것
  srf_engine::msgs::Bool on_set_slam_mode(const srf_engine::msgs::String& request);
  void publish_status(const std::string& text);
  void publish_map_name();
  void publish_list();
  bool set_slam_mode(const std::string& mode);
  [[nodiscard]] std::string slam_mode();  // SLAM 노드가 없으면 빈 글
  void sync_markers(const std::string& action, const std::string& name);
  void sync_slam_state(const std::string& action, const std::string& name);  // SLAM 노드의 write_state · load_state (영상 랜드마크)
  [[nodiscard]] std::filesystem::path directory() const;
  [[nodiscard]] std::filesystem::path map_path(const std::string& name) const;
  [[nodiscard]] static bool safe_name(const std::string& name);

  srf_engine::Parameter<std::string> maps_directory_;
  srf_engine::Parameter<std::string> map_frame_;
  srf_engine::Parameter<double> list_period_;
  srf_engine::Timer list_timer_;
  srf_engine::Parameter<std::string> map_server_;
  srf_engine::Parameter<std::string> map_saver_;
  srf_engine::Parameter<std::string> map_list_topic_;
  srf_engine::Parameter<std::string> map_name_topic_;
  srf_engine::Parameter<std::string> map_status_topic_;
  srf_engine::Parameter<std::string> cartographer_node_;
  srf_engine::Parameter<std::string> map_marker_;
  // 지도를 불러오면 이 role 의 마커(properties.role) 자리를 initialpose 로 알린다 ("" = 끈다). 출발 위치를 지도와 같이 기억한다.
  srf_engine::Parameter<std::string> start_marker_role_;
  srf_engine::Timer initial_pose_timer_;
  std::atomic<int> initial_pose_sends_{0};
  std::atomic<int> initial_pose_generation_{0};  // announce_start 호출 번호 (옛 타이머를 멈춘다)
  bool marker_warned_ = false;
  void announce_start(const std::string& name, const std::optional<srf_engine::msgs::Pose>& restored = std::nullopt);
  // 영속
  srf_map::LoadMapResponse load_map(const std::string& name, const std::optional<srf_engine::msgs::Pose>& restored);
  void restore();
  void track_pose();
  [[nodiscard]] std::optional<srf_engine::msgs::Pose> current_pose() const;  // map → 로봇 베이스 TF (없으면 nullopt)
  void set_state_map(const std::string& name);
  void set_state_pose(const srf_engine::msgs::Pose& pose, const std::string& source);
  void save_state();
  srf_engine::Parameter<std::string> state_file_;
  srf_engine::Parameter<std::string> restore_;
  srf_engine::Parameter<std::string> startup_map_;
  srf_engine::Parameter<std::string> default_map_;
  srf_engine::Parameter<std::string> robot_base_frame_;
  srf_engine::Parameter<double> pose_save_period_;
  srf_engine::Parameter<double> pose_save_distance_;
  srf_engine::Parameter<double> pose_save_angle_;
  srf_engine::Parameter<double> pose_settle_;  // load·initialpose 뒤 이만큼은 TF 위치를 적지 않는다 (위치 추정이 자리 잡는 동안)
  srf_engine::Timer restore_timer_;
  std::atomic<bool> restore_started_{false};
  srf_engine::Timer track_timer_;
  std::mutex state_mutex_;
  std::string state_map_;
  std::optional<srf_engine::msgs::Pose> state_pose_;
  std::string state_pose_source_;
  double settle_until_ = 0.0;  // load·initialpose 직후 TF 가 자리 잡을 때까지 위치를 적지 않는다
  std::unique_ptr<srf_tf::Buffer> tf_buffer_;
  std::unique_ptr<srf_tf::TransformListener> tf_listener_;
  srf_engine::Subscription<srf_engine::msgs::PoseWithCovarianceStamped> initial_pose_subscription_;

  mutable std::mutex mutex_;
  std::string loaded_name_;
  std::vector<std::string> names_;
  std::map<std::string, MapIds> ids_;  // 지도 이름 → map.id (origin · id)
  std::map<std::string, std::size_t> splats_;  // splats.ply 가 있는 지도 → 스플랫 수 (mutex_)
  std::map<std::string, srf_engine::PlyFaces> meshes_;  // surface.ply 에 면이 있는 지도 (mutex_)
  std::string status_ = "no map loaded";
};

}  // namespace srf_map
