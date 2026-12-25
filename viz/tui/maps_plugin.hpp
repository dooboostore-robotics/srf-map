#pragma once
// srf-map 저장된 지도 기능 (터미널): 경로 "maps" 로 MapsPage, 메인 메뉴 한 줄.
#include <memory>
#include <string>

#include "srf_viz/core/i18n.hpp"
#include "srf_viz/tui/plugin.hpp"

namespace srf_map::viz {

class MapCatalogModel;

class MapsTuiPlugin final : public srf_viz::tui::Plugin {
 public:
  explicit MapsTuiPlugin(std::string menu_key = "b");
  ~MapsTuiPlugin() override;
  [[nodiscard]] srf_viz::tui::PluginInfo info() const override { return {"maps", srf_viz::tr("srf-map.common.map")}; }
  void install(srf_viz::tui::App& app) override;

 private:
  std::string menu_key_;
  std::unique_ptr<MapCatalogModel> model_;
};

}  // namespace srf_map::viz
