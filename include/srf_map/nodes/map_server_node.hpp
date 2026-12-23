#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>

#include "srf_engine/msgs.hpp"
#include "srf_engine/msgs/nvblox_msgs.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_engine/node.hpp"
#include "srf_engine/parameter.hpp"
#include "srf_engine/service.hpp"
#include "srf_engine/topic.hpp"

namespace srf_map {

// nav2 map_server 흉내: yaml+pgm을 읽어 map 토픽(latch)으로 내고,
// map_server/load_map, map_server/unload_map 서비스를 제공한다.
// 3D 지도: load 때 같은 폴더의 surface.ply (map_saver 가 적은 것) 를 읽어 loaded_surface_topic (기본 map_surface_loaded, latch. "" = 안 낸다) 으로 내고,
// 그 파일이 없거나 unload 하면 빈 것을 낸다 — 3D 지도를 쌓는 쪽이 받아 바탕으로 깔거나 비운다.
// 면: 그 파일에 면이 있으면 loaded_mesh_topic (기본 map_mesh_loaded, QOS_KEEP_ALL. "" = 안 낸다) 으로 낸다 — 재구성 노드가 없어도 화면이 면을 그린다.
//   수십 MB 라 받는 쪽이 있을 때만 읽어 2 MB 씩 나눠 0.1 초에 한 장 (첫 장만 clear, seq 는 1 씩). 면이 없으면 clear 를 켠 빈 한 장.
//   받는 쪽이 늘거나 <노드>/resend_mesh (std_srvs/Trigger) 를 부르면 처음부터 다시. cartographer 는 저장한 뒤 뒤에서 면을 더하므로, 불러온 뒤에 파일이 바뀌어도 다시 낸다
// 점이 max 개를 넘으면 칸 (1 cm 부터 1.5 배씩) 마다 한 점만 남겨 max 이하로 솎는다
void thin_cloud(std::vector<std::array<float, 3>>& points, std::vector<std::array<std::uint8_t, 3>>& colors, std::size_t max);

class MapServerNode final : public srf_engine::Node {
 public:
  explicit MapServerNode(srf_engine::Context& context, std::string name = "map_server",
                     std::map<std::string, srf_engine::ParamValue> parameters = {});
  ~MapServerNode() override { shutdown(); }  // 타이머·구독 콜백이 멤버를 만지기 전에 멈춘다

  [[nodiscard]] srf_map::LoadMapResponse load(const std::string& url);
  void unload();

 private:
  [[nodiscard]] std::string resolve(const std::string& url) const;
  void publish_grid(srf_engine::msgs::OccupancyGrid grid);
  void publish_surface(const std::string& ply);  // "" = 빈 것
  void set_mesh_file(const std::string& ply);    // 이 파일의 면을 낼 차례로 ("" = 없음: 빈 것)
  void publish_mesh();                           // 타이머마다 한 장
  [[nodiscard]] srf_engine::msgs::nvblox_msgs::Mesh read_mesh(const std::string& ply);  // clear 를 켠 전체, 면이 없으면 빈 것

  srf_engine::Parameter<std::string> yaml_filename_;
  srf_engine::Parameter<std::string> topic_name_;
  srf_engine::Parameter<std::string> frame_id_;
  srf_engine::Parameter<std::string> maps_directory_;
  srf_engine::Parameter<std::string> loaded_surface_topic_;
  srf_engine::Parameter<std::string> loaded_mesh_topic_;
  srf_engine::Publisher<srf_engine::msgs::nvblox_msgs::Mesh> mesh_publisher_;
  std::mutex mesh_mutex_;
  std::string mesh_file_;  // 아래는 (mesh_mutex_)
  std::filesystem::file_time_type mesh_time_{};  // 마지막으로 읽은 파일의 시각
  bool mesh_resend_ = true;                      // 다음 타이머에 처음부터
  std::size_t mesh_receivers_ = 0;
  std::uint32_t mesh_seq_ = 0;
  std::deque<srf_engine::msgs::nvblox_msgs::Mesh> mesh_parts_;  // 아직 안 낸 장
  srf_engine::ServiceServer load_service_;
  srf_engine::ServiceServer unload_service_;
};

}  // namespace srf_map
