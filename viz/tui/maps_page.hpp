#pragma once
// Map 탭 (Menu): 오른쪽 = 저장 · 저장할 때 채우기 · 내려놓기 · 지도마다 한 줄, 가운데 = 불러온 지도 · 상태 (web maps.js 와 같다).
// 지도 줄을 고르면 불러오기 / 지우기 를 묻는다 (지우기는 한 번 더 확인). 목록이 바뀌면 메뉴를 다시 만든다.
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "core/map_text.hpp"
#include "core/slam_config.hpp"
#include "srf_viz/core/lifetime.hpp"
#include "srf_viz/core/task.hpp"
#include "srf_viz/tui/menus/menu.hpp"

namespace srf_viz::tui {
class App;
}

namespace srf_map::viz {

class MapCatalogModel;

class MapsPage final : public srf_viz::tui::Menu {
 public:
  MapsPage(srf_viz::tui::App& app, MapCatalogModel& model);
  ~MapsPage() override;
  [[nodiscard]] srf_viz::tui::Lines center_lines() override;
  void tick() override;

 private:
  void rebuild();
  void open_map(const std::string& name);
  void save();
  void merge();  // 불러온 지도 + 고른 하나 이상 → 새 지도. 도는 동안 같은 줄이 취소가 된다
  void read_config(bool fresh);  // 채우기의 지금 값 (core/slam_config.hpp)
  void set_fill(const std::string& name, const std::string& value);
  void done(const std::string& label, srf_viz::core::Task<srf_viz::core::Unit> task, std::string ok_text);

  srf_viz::tui::App& app_;
  MapCatalogModel& model_;
  std::shared_ptr<SlamConfigReader> reader_;
  SlamConfig config_;
  std::string robot_;  // 구성을 읽은 앱 "이름#id"
  int turn_ = 0;       // 늦게 온 답이 새 값을 덮지 않게
  std::chrono::steady_clock::time_point next_{};
  std::vector<MapEntry> shown_maps_;
  struct Merging;
  std::shared_ptr<Merging> merging_;  // 비면 안 도는 중
  srf_viz::core::Lifetime lifetime_;
};

}  // namespace srf_map::viz
