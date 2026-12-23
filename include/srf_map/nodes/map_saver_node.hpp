#pragma once

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "srf_engine/msgs.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_engine/node.hpp"
#include "srf_engine/parameter.hpp"
#include "srf_engine/qos.hpp"
#include "srf_engine/service.hpp"
#include "srf_engine/topic.hpp"

namespace srf_map {

// nav2 map_saver_server 흉내: map_saver/save_map 서비스로 map 토픽의 지도를 yaml+pgm으로 저장한다.
// 3D 지도 (map_surface_topic, 기본 map_surface — PointCloud2. "" = 안 받는다) 가 오고 있으면 그 마지막 것을 같은 폴더의 surface.ply 로 같이 적는다
// (latch 가 아니라 흐르는 토픽이라 늘 받아 둔다).
// 스플랫 (splats_save_service, 기본 "" = 안 쓴다. 예: gaussian_splatting/save): 이 저장의 면이 surface.ply 에 들어온 뒤 (3D 재료가 splats_save_wait 초, 기본 30, 안에 안 생기면 면을 안 만드는 앱이다: 그때)
//   지도 옆에 splats.ply 를 적어 달라고 뒤에서 부른다. 답은 기다리지 않고, 안 되거나 늦어도 지도 저장은 성공이다: 까닭은 진단 (<노드>: 스플랫 저장), 서비스가 없으면 답의 message 에도. 같은 폴더에 있던 앞 지도의 splats.ply 는 splats.ply.bak 로 치운다 (자리가 다를 수 있다)
class MapSaverNode final : public srf_engine::Node {
 public:
  explicit MapSaverNode(srf_engine::Context& context, std::string name = "map_saver",
                    std::map<std::string, srf_engine::ParamValue> parameters = {});
  ~MapSaverNode() override {
    shutdown();
    {
      std::lock_guard<std::mutex> lock(splats_mutex_);
      closing_ = true;
    }
    splats_changed_.notify_all();
    if (splats_job_.valid()) splats_job_.wait();
  }  // 타이머·구독 콜백이 멤버를 만지기 전에 멈춘다

  [[nodiscard]] srf_map::SaveMapResponse save(const srf_map::SaveMapRequest& request);

 private:
  [[nodiscard]] std::string resolve(const std::string& url) const;
  std::string save_splats(const std::filesystem::path& directory, std::filesystem::file_time_type before);  // before = 저장을 시작한 때
  void publish_diagnostics();

  srf_engine::Parameter<double> save_map_timeout_;
  srf_engine::Parameter<double> free_thresh_default_;
  srf_engine::Parameter<double> occupied_thresh_default_;
  srf_engine::Parameter<std::string> maps_directory_;
  srf_engine::Parameter<std::string> splats_save_service_;
  srf_engine::Parameter<double> splats_save_wait_;  // s
  std::mutex splats_mutex_;
  std::condition_variable splats_changed_;             // 새 저장 · 끝낼 때
  bool closing_ = false;                               // 아래까지 (splats_mutex_)
  std::uint64_t splats_turn_ = 0;                      // 몇 번째 저장인가
  std::map<std::string, std::uint64_t> splats_turns_;  // 폴더마다 마지막 저장
  std::string splats_of_, splats_why_;                 // 마지막 지도 · 스플랫이 빠진 까닭 ("" = 저장했다)
  std::future<void> splats_job_;                       // 저장 하나에서만 만진다 (save_mutex_)
  std::mutex save_mutex_;
  srf_engine::ServiceServer save_service_;
  srf_engine::Subscription<srf_engine::msgs::PointCloud2> surface_subscription_;
  std::mutex surface_mutex_;
  std::shared_ptr<const srf_engine::msgs::PointCloud2> surface_;  // 마지막 3D 지도
};

}  // namespace srf_map
