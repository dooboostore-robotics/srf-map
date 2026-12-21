#pragma once
// 마커 · 구역 탭 (Menu): 가운데 큰 보기 = 구역 · 마커 목록 (이름 · 종류 · 자리), 오른쪽 = 지도에 마커 · 구역 보이기 켜고 끄기.
#include "srf_viz/tui/menus/menu.hpp"

namespace srf_viz::core {
class MapScene;
}

namespace srf_map::viz {

class MarkerCatalog;

class MarkersPage final : public srf_viz::tui::Menu {
 public:
  MarkersPage(const MarkerCatalog& catalog, srf_viz::core::MapScene& map);
  [[nodiscard]] srf_viz::tui::Lines center_lines() override;

 private:
  const MarkerCatalog& catalog_;
};

}  // namespace srf_map::viz
