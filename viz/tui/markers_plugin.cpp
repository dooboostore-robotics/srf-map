#include "tui/markers_plugin.hpp"

#include <utility>

#include "core/marker_catalog.hpp"
#include "tui/markers_page.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/tui/app.hpp"
#include "srf_viz/tui/menus/go_menu.hpp"

namespace srf_map::viz {

namespace core = srf_viz::core;

MarkersTuiPlugin::MarkersTuiPlugin(std::string menu_key) : menu_key_(std::move(menu_key)) {}
MarkersTuiPlugin::~MarkersTuiPlugin() = default;

void MarkersTuiPlugin::install(srf_viz::tui::App& app) {
  app.add_lang(SRF_MAP_LANG);
  catalog_ = std::make_unique<MarkerCatalog>(app.topics());
  const MarkerCatalog& catalog = *catalog_;
  app.map().add_layer<core::PolygonLayer>("zones", srf_viz::i18n::tr_later("srf-map.markers.zones"), [&catalog] { return catalog.areas(); });
  app.map().add_layer<core::PoseListLayer>("markers", srf_viz::i18n::tr_later("srf-map.markers.markers"), [&catalog] { return catalog.points(); }, core::palette::kMarker);
  app.navigator().route("markers", [&app, &catalog](const core::Params&) { return std::make_unique<MarkersPage>(catalog, app.map()); });
  app.window().main_menu().add<srf_viz::tui::GoMenu>(menu_key_, srf_viz::i18n::tr_later("srf-map.markers.markers_zones"), app.window(), [&app] { return app.navigator().make("markers"); });
}

}  // namespace srf_map::viz
