#include "tui/map_surface_plugin.hpp"

#include <memory>
#include <utility>

#include "srf_viz/core/i18n.hpp"
#include "srf_viz/tui/app.hpp"
#include "srf_viz/tui/menus/go_menu.hpp"
#include "tui/map_surface_page.hpp"

namespace srf_map::viz {

MapSurfaceTuiPlugin::MapSurfaceTuiPlugin(Map3dTopics topics, std::string menu_key) : topics_(std::move(topics)), menu_key_(std::move(menu_key)) {}

void MapSurfaceTuiPlugin::install(srf_viz::tui::App& app) {
  app.add_lang(SRF_MAP_LANG);
  app.navigator().route("map_surface", [&app, topics = topics_](const srf_viz::core::Params&) { return std::make_unique<MapSurfacePage>(app, topics); });
  app.window().main_menu().add<srf_viz::tui::GoMenu>(menu_key_, srf_viz::i18n::tr_later("srf-map.common.3d_map"), app.window(), [&app] { return app.navigator().make("map_surface"); });
}

}  // namespace srf_map::viz
