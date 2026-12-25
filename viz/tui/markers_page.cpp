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

MarkersPage::MarkersPage(const MarkerCatalog& catalog, core::MapScene& map) : Menu(srf_viz::tr("Markers · zones"), Place::Main), catalog_(catalog) {
  for (const auto& [key, id] : {std::pair{"1", "markers"}, std::pair{"2", "zones"}}) {
    core::Layer* layer = map.layer(id);
    if (layer == nullptr) continue;
    add<tui::ToggleItem>(key, srf_viz::i18n::text("On the map: %s", layer->title().c_str()), [layer] { return layer->visible(); }, [layer](bool on) { layer->set_visible(on); });
  }
}

tui::Lines MarkersPage::center_lines() {
  if (!catalog_.received()) return {{srf_viz::tr("No markers or zones (no map_marker node, or nothing yet)"), core::Tone::Dim}};
  tui::Lines lines;
  lines.push_back({srf_viz::i18n::text("zones %zu · markers %zu", catalog_.zone_count(), catalog_.marker_count()), core::Tone::Normal, true});
  lines.push_back({""});
  const auto rows = catalog_.rows();
  if (rows.empty()) lines.push_back({srf_viz::tr("No markers or zones"), core::Tone::Dim});
  for (const auto& row : rows) lines.push_back({row.text(), row.persistent ? core::Tone::Normal : core::Tone::Dim});
  lines.push_back({""});
  lines.push_back({srf_viz::tr("Edit them (add · move · delete) in web · Qt"), core::Tone::Dim});
  return lines;
}

}  // namespace srf_map::viz
