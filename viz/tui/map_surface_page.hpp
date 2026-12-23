#pragma once
// 3D 지도 탭 (Menu): 재구성 노드 · 스플랫 노드의 구멍 채우기 (fill_holes) 를 보고 바꾼다. 면 · 스플랫은 web · Qt 가 그린다.
#include <array>
#include <chrono>
#include <map>
#include <string>

#include "core/map3d_topics.hpp"
#include "srf_viz/core/fill_choice.hpp"
#include "srf_viz/core/lifetime.hpp"
#include "srf_viz/core/models/diagnostics/device_status.hpp"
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
  struct Fill {
    std::string label, node;
    std::map<std::string, srf_viz::core::FillChoice> by_robot;  // 로봇 이름 → 그 로봇의 칸
    srf_viz::core::FillChoice* now = &by_robot[""];             // 기준 ★ 의 것
    int turn = 0;  // 늦게 온 답이 새 값을 덮지 않게
    std::chrono::steady_clock::time_point next{};
  };
  void read(Fill& fill);
  void set(Fill& fill, const std::string& value, bool targets);

  srf_viz::tui::App& app_;
  srf_viz::core::DeviceStatus splats_;  // 스플랫 노드의 진단: 얼마나 만들었나
  srf_viz::core::DeviceStatus live_;    // 재구성 노드의 진단: 지금 쌓는 3D 지도의 탈
  std::array<Fill, 2> fills_;  // 재구성 노드 (지금 쌓는 면) · 스플랫 노드
  std::string robot_;          // 기준 ★ 의 앱 "이름#id"
  srf_viz::core::Lifetime lifetime_;
};

}  // namespace srf_map::viz
