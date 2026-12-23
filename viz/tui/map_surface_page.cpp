#include "tui/map_surface_page.hpp"

#include <cstdlib>
#include <utility>
#include <vector>

#include "srf_engine/msgs/rcl_interfaces.hpp"
#include "srf_engine/parameter_rpc.hpp"
#include "srf_viz/core/bus.hpp"
#include "srf_viz/tui/app.hpp"
#include "srf_viz/tui/fill_ask.hpp"
#include "srf_viz/tui/menus/action_item.hpp"

namespace srf_map::viz {

namespace core = srf_viz::core;
namespace tui = srf_viz::tui;
namespace rcl = srf_engine::msgs::rcl_interfaces;

MapSurfacePage::MapSurfacePage(tui::App& app, const Map3dTopics& topics) : Menu("3D 지도"), app_(app), splats_(app.store(), splats_status(topics.splats_node)), live_(app.store(), mesh_node(topics.mesh) + kLiveStatus) {
  fills_[0].label = "구멍 채우기", fills_[0].node = mesh_node(topics.mesh);
  fills_[1].label = "스플랫 구멍 채우기", fills_[1].node = topics.splats_node;
  for (std::size_t i = 0; i < fills_.size(); ++i) {
    add<tui::ActionItem>(i == 0 ? "h" : "g", fills_[i].label, [this, &fill = fills_[i]] {
      tui::ask_fill(app_.ui(), fill.label, *fill.now, [this, &fill](const std::string& value) {
        fill.now->picked = value;
        set(fill, value, true);
      });
    }, tui::PredicateFn{}, [&fill = fills_[i]] { return !fill.now->value.empty(); });
  }
}

void MapSurfacePage::tick() {
  const std::string focus = app_.bus().robots().focus(), robot = app_.bus().robots().label(focus);
  const bool changed = robot != std::exchange(robot_, robot);  // 다른 로봇이거나 앱이 다시 떴다 (새 id)
  for (Fill& fill : fills_) {
    if (changed) fill.now = &fill.by_robot[focus], fill.now->value.clear(), fill.next = {};
    if (std::chrono::steady_clock::now() >= fill.next) read(fill);
  }
}

void MapSurfacePage::read(Fill& fill) {
  fill.next = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  if (fill.node.empty()) return;
  app_.bus().call<rcl::GetParametersRequest, rcl::GetParametersResponse>(fill.node + "/get_parameters", {{kFillParameter, kFillInitial}}).then(lifetime_.guard(), [this, &fill, turn = ++fill.turn](const core::Result<rcl::GetParametersResponse>& reply) {
    if (turn != fill.turn) return;
    const auto text = [&](std::size_t i) { return reply && reply.value().values.size() > i ? reply.value().values[i].string_value : std::string(); };
    if (const std::string send = fill.now->read(text(0), text(1)); !send.empty()) set(fill, send, false);
  });
}

void MapSurfacePage::set(Fill& fill, const std::string& value, bool targets) {
  ++fill.turn;
  rcl::SetParametersRequest request;
  request.parameters.push_back({kFillParameter, srf_engine::parameter_value_message(value)});
  if (!targets) {  // 노드가 새로 생겼다: 기준 ★ 의 것에만
    app_.ui().run(fill.label, app_.bus().call<rcl::SetParametersRequest, rcl::SetParametersResponse>(fill.node + "/set_parameters", request), lifetime_.guard(), [this, &fill](const rcl::SetParametersResponse& reply) {
      if (!reply.results.empty() && !reply.results[0].successful) app_.ui().toast(fill.label + " 실패: " + reply.results[0].reason, core::Tone::Error);
      read(fill);
    });
    return;
  }
  using Replies = std::vector<core::Bus::TargetReply<rcl::SetParametersResponse>>;
  app_.ui().run(fill.label, app_.bus().call_targets<rcl::SetParametersRequest, rcl::SetParametersResponse>(fill.node + "/set_parameters", request), lifetime_.guard(), [this, &fill](const Replies& replies) {
    std::string failures;
    for (const auto& reply : replies) {
      const bool answered = reply.value && !reply.value->results.empty();
      if (answered && reply.value->results[0].successful) continue;
      const std::string why = answered ? reply.value->results[0].reason : reply.error.empty() ? "답이 없다" : reply.error;
      failures += (failures.empty() ? "" : " · ") + (reply.name.empty() ? "" : reply.name + ": ") + why;
    }
    app_.ui().toast(failures.empty() ? fill.label + "를 바꿨습니다" : fill.label + " 실패: " + failures, failures.empty() ? core::Tone::Info : core::Tone::Error);
    read(fill);
  });
}

tui::Lines MapSurfacePage::center_lines() {
  tui::Lines lines;
  for (const Fill& fill : fills_) {
    if (fill.now->value.empty()) continue;
    lines.push_back({.text = fill.label, .value = tui::fill_label(fill.now->value)});
    if (!fill.now->initial.empty()) lines.push_back({.text = "설정 파일 값", .tone = core::Tone::Dim, .value = tui::fill_label(fill.now->initial)});
  }
  const auto dim = [&](const std::string& text) { lines.push_back({text, core::Tone::Dim}); };
  if (const auto live = live_.current(); live && live->level > 0) lines.push_back({.text = "3D 지도", .tone = live->level >= 2 ? core::Tone::Error : core::Tone::Warn, .value = live->message});
  if (const auto splats = splats_.current(); splats && shows_splats(splats->level, splats->message)) {
    const double steps = std::atof(core::DeviceStatus::value(*splats, "steps").c_str()), total = std::atof(core::DeviceStatus::value(*splats, "steps_total").c_str());
    lines.push_back({.text = "스플랫", .tone = splats->level >= 2 ? core::Tone::Error : splats->level == 1 ? core::Tone::Warn : core::Tone::Normal, .figure = core::Progress{total > 0.0 ? steps / total : 0.0}, .value = splats->message});
    dim("지도를 저장하면 그때까지 만든 스플랫이 들어간다");
  }
  if (fills_[0].now->value.empty()) dim("면을 만드는 노드가 없다"), dim(fills_[0].node), dim("불러온 지도의 구멍은 web · Qt 의 3D 지도에서 메워 본다");
  else dim("구멍 채우기: 보기만 바뀐다"), dim("저장과 2D 지도는 그대로");
  if (!fills_[1].now->value.empty()) dim("스플랫 구멍 채우기: 저장하는 스플랫에 쓴다");
  dim("면 · 스플랫은 web · Qt 의 3D 지도에서 본다");
  return lines;
}

}  // namespace srf_map::viz
