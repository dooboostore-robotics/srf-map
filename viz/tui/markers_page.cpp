#include "tui/markers_page.hpp"

#include <string>
#include <utility>

#include "core/marker_catalog.hpp"
#include "srf_viz/core/map/map_scene.hpp"
#include "srf_viz/tui/menus/toggle_item.hpp"

namespace srf_map::viz {

namespace core = srf_viz::core;
namespace tui = srf_viz::tui;

MarkersPage::MarkersPage(const MarkerCatalog& catalog, core::MapScene& map) : Menu("마커 · 구역", Place::Main), catalog_(catalog) {
  for (const auto& [key, id] : {std::pair{"1", "markers"}, std::pair{"2", "zones"}}) {
    core::Layer* layer = map.layer(id);
    if (layer == nullptr) continue;
    add<tui::ToggleItem>(key, "지도에 " + layer->title(), [layer] { return layer->visible(); }, [layer](bool on) { layer->set_visible(on); });
  }
}

tui::Lines MarkersPage::center_lines() {
  if (!catalog_.received()) return {{"마커 · 구역 없음 (map_marker 노드가 없거나 아직 안 왔다)", core::Tone::Dim}};
  tui::Lines lines;
  lines.push_back({"구역 " + std::to_string(catalog_.zone_count()) + " · 마커 " + std::to_string(catalog_.marker_count()), core::Tone::Normal, true});
  lines.push_back({""});
  const auto rows = catalog_.rows();
  if (rows.empty()) lines.push_back({"마커 · 구역 없음", core::Tone::Dim});
  for (const auto& row : rows) lines.push_back({row.text(), row.persistent ? core::Tone::Normal : core::Tone::Dim});
  lines.push_back({""});
  lines.push_back({"편집 (더하기 · 옮기기 · 지우기) 은 web · Qt 에서", core::Tone::Dim});
  return lines;
}

}  // namespace srf_map::viz
