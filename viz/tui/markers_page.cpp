#include "tui/markers_page.hpp"

#include <string>
#include <utility>

#include "core/marker_catalog.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/core/map/map_scene.hpp"
#include "srf_viz/tui/menus/toggle_item.hpp"

namespace srf_map::viz {

namespace core = srf_viz::core;
namespace tui = srf_viz::tui;

MarkersPage::MarkersPage(const MarkerCatalog& catalog, core::MapScene& map) : Menu(srf_viz::i18n::tr_later("srf-map.markers.markers_zones"), Place::Main), catalog_(catalog) {
  for (const auto& [key, id] : {std::pair{"1", "markers"}, std::pair{"2", "zones"}}) {
    core::Layer* layer = map.layer(id);
    if (layer == nullptr) continue;
    add<tui::ToggleItem>(key, tui::LabelFn([layer] { return srf_viz::i18n::text("srf-map.markers.on_the_map", layer->title().c_str()); }), [layer] { return layer->visible(); }, [layer](bool on) { layer->set_visible(on); });
  }
}

tui::Lines MarkersPage::center_lines() {
  if (!catalog_.received()) return {{srf_viz::tr("srf-map.markers.no_markers_or_zones_no"), core::Tone::Dim}};
  tui::Lines lines;
  lines.push_back({srf_viz::i18n::text("srf-map.markers.zones_markers", catalog_.zone_count(), catalog_.marker_count()), core::Tone::Normal, true});
  lines.push_back({""});
  const auto rows = catalog_.rows();
  if (rows.empty()) lines.push_back({srf_viz::tr("srf-map.markers.no_markers_or_zones"), core::Tone::Dim});
  for (const auto& row : rows) lines.push_back({row.text(), row.persistent ? core::Tone::Normal : core::Tone::Dim});
  lines.push_back({""});
  lines.push_back({srf_viz::tr("srf-map.markers.edit_them_add_move_delete"), core::Tone::Dim});
  return lines;
}

}  // namespace srf_map::viz
