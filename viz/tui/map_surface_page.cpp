#include "tui/map_surface_page.hpp"

#include <utility>
#include <vector>

#include "srf_engine/msgs/rcl_interfaces.hpp"
#include "srf_engine/parameter_rpc.hpp"
#include "srf_engine/qos.hpp"
#include "srf_viz/core/bus.hpp"
#include "srf_viz/core/store.hpp"
#include "srf_viz/tui/app.hpp"
#include "srf_viz/tui/fill_ask.hpp"
#include "srf_viz/tui/menus/action_item.hpp"

namespace srf_map::viz {

namespace core = srf_viz::core;
namespace msgs = srf_engine::msgs;
namespace tui = srf_viz::tui;
namespace rcl = srf_engine::msgs::rcl_interfaces;

MapSurfacePage::MapSurfacePage(tui::App& app, const Map3dTopics& topics)
    : Menu("3D 지도"),
      app_(app),
      node_(mesh_node(topics.mesh)),
      map_list_(app.store().topic<msgs::String>("map_list", srf_engine::QOS_LATCHED)),
      map_name_(app.store().topic<msgs::String>("map_name", srf_engine::QOS_LATCHED)),
      fill_(&fills_[""]) {
  add<tui::ActionItem>("h", "구멍 채우기", [this] {
    tui::ask_fill(app_.ui(), "구멍 채우기", *fill_, [this](const std::string& value) { pick(value); });
  }, tui::PredicateFn{}, [this] { return !fill_->node.empty() || loaded_; });
}

void MapSurfacePage::tick() {
  const std::string focus = app_.bus().robots().focus(), robot = app_.bus().robots().label(focus);
  if (robot != std::exchange(robot_, robot)) fill_ = &fills_[focus], fill_->node.clear(), next_ = {};  // 다른 로봇이거나 앱이 다시 떴다 (새 id)
  const auto list = map_list_.latest(), name = map_name_.latest();
  const auto saved = list && name ? saved_fill(list->data, name->data) : SavedFill{};
  fill_->filled = saved.filled, fill_->saved = saved.value;
  loaded_ = list && name && saved_mesh(list->data, name->data) == true;
  if (std::chrono::steady_clock::now() >= next_) read();
}

void MapSurfacePage::read() {
  next_ = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  if (node_.empty()) return;
  app_.bus().call<rcl::GetParametersRequest, rcl::GetParametersResponse>(node_ + "/get_parameters", {{kFillParameter, kFillInitial}}).then(lifetime_.guard(), [this, turn = ++turn_](const core::Result<rcl::GetParametersResponse>& reply) {
    if (turn != turn_) return;
    const auto text = [&](std::size_t i) { return reply && reply.value().values.size() > i ? reply.value().values[i].string_value : std::string(); };
    if (const std::string send = fill_->read(text(0), text(1)); !send.empty()) set(send, false);
  });
}

void MapSurfacePage::pick(const std::string& value) {
  fill_->picked = value;
  if (!fill_->node.empty()) return set(value, true);
  app_.ui().toast("골랐습니다 — 면을 만드는 노드가 생기면 보냅니다");
  read();
}

void MapSurfacePage::set(const std::string& value, bool targets) {
  ++turn_;
  rcl::SetParametersRequest request;
  request.parameters.push_back({kFillParameter, srf_engine::parameter_value_message(value)});
  if (!targets) {  // 노드가 새로 생겼다: 기준 ★ 의 것에만
    app_.ui().run("구멍 채우기", app_.bus().call<rcl::SetParametersRequest, rcl::SetParametersResponse>(node_ + "/set_parameters", request), lifetime_.guard(), [this](const rcl::SetParametersResponse& reply) {
      if (!reply.results.empty() && !reply.results[0].successful) app_.ui().toast("구멍 채우기 실패: " + reply.results[0].reason, core::Tone::Error);
      read();
    });
    return;
  }
  using Replies = std::vector<core::Bus::TargetReply<rcl::SetParametersResponse>>;
  app_.ui().run("구멍 채우기", app_.bus().call_targets<rcl::SetParametersRequest, rcl::SetParametersResponse>(node_ + "/set_parameters", request), lifetime_.guard(), [this](const Replies& replies) {
    std::string failures;
    for (const auto& reply : replies) {
      const bool answered = reply.value && !reply.value->results.empty();
      if (answered && reply.value->results[0].successful) continue;
      const std::string why = answered ? reply.value->results[0].reason : reply.error.empty() ? "답이 없다" : reply.error;
      failures += (failures.empty() ? "" : " · ") + (reply.name.empty() ? "" : reply.name + ": ") + why;
    }
    app_.ui().toast(failures.empty() ? "구멍 채우기를 바꿨습니다" : "구멍 채우기 실패: " + failures, failures.empty() ? core::Tone::Info : core::Tone::Error);
    read();
  });
}

tui::Lines MapSurfacePage::center_lines() {
  if (fill_->node.empty() && !loaded_) return {{"면을 만드는 노드가 없다", core::Tone::Dim}, {node_, core::Tone::Dim}};
  tui::Lines lines{{.text = "구멍 채우기", .value = tui::fill_label(fill_->shown())}};
  if (!fill_->node.empty() && !fill_->initial.empty()) lines.push_back({.text = "설정 파일 값", .tone = core::Tone::Dim, .value = tui::fill_label(fill_->initial)});
  if (const std::string saved = fill_->saved_text(); !saved.empty()) lines.push_back({saved, core::Tone::Dim});
  if (fill_->node.empty()) lines.push_back({"면을 만드는 노드가 없다 — 고른 값은 노드가 생길 때 보낸다", core::Tone::Dim});
  for (const char* text : {"보기만 바뀐다", "저장과 2D 지도는 그대로", "면은 web · Qt 의 3D 지도에서 본다"}) lines.push_back({text, core::Tone::Dim});
  return lines;
}

}  // namespace srf_map::viz
