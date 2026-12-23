#pragma once

#include <condition_variable>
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
class MapSaverNode final : public srf_engine::Node {
 public:
  explicit MapSaverNode(srf_engine::Context& context, std::string name = "map_saver",
                    std::map<std::string, srf_engine::ParamValue> parameters = {});
  ~MapSaverNode() override { shutdown(); }  // 타이머·구독 콜백이 멤버를 만지기 전에 멈춘다

  [[nodiscard]] bool save(const srf_map::SaveMapRequest& request);

 private:
  [[nodiscard]] std::string resolve(const std::string& url) const;

  srf_engine::Parameter<double> save_map_timeout_;
  srf_engine::Parameter<double> free_thresh_default_;
  srf_engine::Parameter<double> occupied_thresh_default_;
  srf_engine::Parameter<std::string> maps_directory_;
  srf_engine::ServiceServer save_service_;
  srf_engine::Subscription<srf_engine::msgs::PointCloud2> surface_subscription_;
  std::mutex surface_mutex_;
  std::shared_ptr<const srf_engine::msgs::PointCloud2> surface_;  // 마지막 3D 지도
};

}  // namespace srf_map
