#pragma once
// 3D 지도 기능 (터미널): 경로 "map_surface" 로 MapSurfacePage, 메인 메뉴 한 줄. 그리기는 없다 — 구멍 채우기 값만 보고 바꾼다.
#include <string>

#include "core/map3d_topics.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/tui/plugin.hpp"

namespace srf_map::viz {

class MapSurfaceTuiPlugin final : public srf_viz::tui::Plugin {
 public:
  explicit MapSurfaceTuiPlugin(Map3dTopics topics = {}, std::string menu_key = "3");
  [[nodiscard]] srf_viz::tui::PluginInfo info() const override { return {"map_surface", srf_viz::tr("srf-map.common.3d_map")}; }
  void install(srf_viz::tui::App& app) override;

 private:
  Map3dTopics topics_;
  std::string menu_key_;
};

}  // namespace srf_map::viz
