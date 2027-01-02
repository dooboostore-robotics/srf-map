#include "tui/maps_plugin.hpp"

#include <utility>

#include "core/map_catalog_model.hpp"
#include "tui/maps_page.hpp"
#include "srf_viz/tui/app.hpp"
#include "srf_viz/tui/menus/go_menu.hpp"

namespace srf_map::viz {

MapsTuiPlugin::MapsTuiPlugin(std::string menu_key) : menu_key_(std::move(menu_key)) {}
MapsTuiPlugin::~MapsTuiPlugin() = default;

void MapsTuiPlugin::install(srf_viz::tui::App& app) {
  app.add_lang(SRF_MAP_LANG);
  model_ = std::make_unique<MapCatalogModel>(app.topics(), app.services());
  MapCatalogModel& model = *model_;
  app.navigator().route("maps", [&app, &model](const srf_viz::core::Params&) { return std::make_unique<MapsPage>(app, model); });
  // "Map" 만 쓰면 지도를 그리는 화면 (srf-viz 의 "g") 과 메뉴에서 구별이 안 된다
  app.window().main_menu().add<srf_viz::tui::GoMenu>(menu_key_, srf_viz::i18n::tr_later("srf-map.maps.map_load_save_delete"), app.window(), [&app] { return app.navigator().make("maps"); });
}

}  // namespace srf_map::viz
