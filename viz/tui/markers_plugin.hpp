#pragma once
// srf-map 마커 · 구역 기능 (터미널): 지도에 마커 (점) · 구역 (다각형) 겹침, 경로 "markers" 로 MarkersPage, 메인 메뉴 한 줄.
#include <memory>
#include <string>

#include "srf_viz/core/i18n.hpp"
#include "srf_viz/tui/plugin.hpp"

namespace srf_map::viz {

class MarkerCatalog;

class MarkersTuiPlugin final : public srf_viz::tui::Plugin {
 public:
  explicit MarkersTuiPlugin(std::string menu_key = "k");
  ~MarkersTuiPlugin() override;
  [[nodiscard]] srf_viz::tui::PluginInfo info() const override { return {"markers", srf_viz::tr("srf-map.markers.markers_zones")}; }
  void install(srf_viz::tui::App& app) override;

 private:
  std::string menu_key_;
  std::unique_ptr<MarkerCatalog> catalog_;
};

}  // namespace srf_map::viz
