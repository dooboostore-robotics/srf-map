#pragma once
// 3D 지도 탭 (Menu): 재구성 노드의 구멍 채우기 (fill_holes) 를 보고 바꾼다. 면은 web · Qt 가 그린다.
#include <chrono>
#include <map>
#include <string>

#include "core/map3d_topics.hpp"
#include "srf_viz/core/fill_choice.hpp"
#include "srf_viz/core/lifetime.hpp"
#include "srf_viz/core/topic_slot.hpp"
#include "srf_viz/tui/menus/menu.hpp"

namespace srf_viz::tui {
class App;
}

namespace srf_map::viz {

class MapSurfacePage final : public srf_viz::tui::Menu {
 public:
  MapSurfacePage(srf_viz::tui::App& app, const Map3dTopics& topics);
  [[nodiscard]] srf_viz::tui::Lines center_lines() override;
  void tick() override;  // 5 초마다 다시 읽는다 (다른 화면이 바꾼 것 · 늦게 붙은 노드)

 private:
  void read();
  void pick(const std::string& value);
  void set(const std::string& value, bool targets);

  srf_viz::tui::App& app_;
  std::string node_;
  srf_viz::core::TopicSlot<srf_engine::msgs::String>&map_list_, &map_name_;
  std::map<std::string, srf_viz::core::FillChoice> fills_;  // 로봇 이름 → 그 로봇의 칸
  srf_viz::core::FillChoice* fill_;                         // 기준 ★ 의 것
  std::string robot_;                                       // 그 앱 "이름#id"
  bool loaded_ = false;                                     // 불러온 지도에 면이 있다
  int turn_ = 0;  // 늦게 온 답이 새 값을 덮지 않게
  std::chrono::steady_clock::time_point next_{};
  srf_viz::core::Lifetime lifetime_;
};

}  // namespace srf_map::viz
