#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include <map>
#include <string>

#include "srf_engine/msgs.hpp"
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
// 점이 max 개를 넘으면 칸 (1 cm 부터 1.5 배씩) 마다 한 점만 남겨 max 이하로 솎는다
void thin_cloud(std::vector<std::array<float, 3>>& points, std::vector<std::array<std::uint8_t, 3>>& colors, std::size_t max);

class MapServerNode final : public srf_engine::Node {
 public:
  explicit MapServerNode(srf_engine::Context& context, std::string name = "map_server",
                     std::map<std::string, srf_engine::ParamValue> parameters = {});

  [[nodiscard]] srf_map::LoadMapResponse load(const std::string& url);
  void unload();

 private:
  [[nodiscard]] std::string resolve(const std::string& url) const;
  void publish_grid(srf_engine::msgs::OccupancyGrid grid);
  void publish_surface(const std::string& ply);  // "" = 빈 것

  srf_engine::Parameter<std::string> yaml_filename_;
  srf_engine::Parameter<std::string> topic_name_;
  srf_engine::Parameter<std::string> frame_id_;
  srf_engine::Parameter<std::string> maps_directory_;
  srf_engine::Parameter<std::string> loaded_surface_topic_;
  srf_engine::ServiceServer load_service_;
  srf_engine::ServiceServer unload_service_;
};

}  // namespace srf_map
