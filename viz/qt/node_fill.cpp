#include "node_fill.hpp"

#include <optional>
#include <utility>
#include <variant>

#include "core/map3d_topics.hpp"
#include "srf_engine/net/publish_target_scope.hpp"
#include "srf_viz/qt/background.hpp"
#include "srf_viz/qt/fill_box.hpp"
#include "srf_viz/qt/viz_model.hpp"

namespace srf_map::viz {

using srf_engine::net::AppFilter;
using srf_engine::net::detail::PublishTargetScope;
using srf_viz::qt::run_in_background;

namespace {
AppFilter filter_of(const std::string& app) { return app.empty() ? AppFilter{} : srf_engine::net::app_named(app); }
}  // namespace

NodeFill::NodeFill(srf_viz::qt::VizModel& model, const QString& label, const QString& help, std::function<std::string()> node, std::function<bool()> late, QObject* parent)
    : QObject(parent), model_(model), node_(std::move(node)), late_(std::move(late)), box_(new srf_viz::qt::FillBox(label, help, [this](std::string value) { pick(std::move(value)); })) {
  box_->hide();
}

void NodeFill::restart() {
  now_ = &by_app_[model_.focus_robot()];
  now_->value.clear(), error_.clear();
  box_->reset();
  show();
  read();
}

void NodeFill::forget() { by_app_.clear(), now_ = &by_app_[""]; }

void NodeFill::read() {
  if (box_->busy()) return;
  const std::string node = node_(), app = model_.focus_robot();
  run_in_background(
      this,
      [&model = model_, node, to = filter_of(app)] {
        std::pair<std::string, std::string> values;  // now · when it started
        if (node.empty()) return values;
        const PublishTargetScope scope(to);
        const auto text = [&](const char* name) {
          const auto value = model.get_parameter(node, name);
          const auto* found = value ? std::get_if<std::string>(&*value) : nullptr;
          return found != nullptr ? *found : std::string();
        };
        values.first = text(kFillParameter);
        if (!values.first.empty()) values.second = text(kFillInitial);
        return values;
      },
      [this, app, turn = ++turn_](std::optional<std::pair<std::string, std::string>> values, const std::string&) {
        if (turn != turn_ || !values || (values->first.empty() && late_())) return;  // only late: it stays as it is
        const std::string wanted = now_->read(values->first, values->second);
        show();
        if (!wanted.empty()) send(wanted, {filter_of(app)});
      });
}

void NodeFill::show() {
  box_->setVisible(!now_->value.empty());
  box_->render(*now_, error_);
}

void NodeFill::pick(std::string value) {
  now_->picked = value;
  error_.clear();
  send(value, model_.target_filters());
}

void NodeFill::send(const std::string& value, std::vector<AppFilter> filters) {
  box_->set_busy(true);
  run_in_background(
      this,
      [&model = model_, node = node_(), value, filters = std::move(filters)] {  // → why it was refused
        std::string failures;
        for (const auto& filter : filters) {
          const PublishTargetScope scope(filter);
          std::string error;
          if (!model.set_parameters(node, {{kFillParameter, value}}, error)) failures += (failures.empty() ? "" : " · ") + (filter.any() ? "" : srf_engine::net::to_string(filter) + ": ") + error;
        }
        return failures;
      },
      [this, value, turn = ++turn_](std::optional<std::string> failures, const std::string& error) {
        box_->set_busy(false);
        if (turn != turn_) return;  // another App is the reference now
        error_ = QString::fromStdString(failures ? *failures : error);
        if (error_.isEmpty()) now_->value = value;  // refused: the old value
        show();
        read();
      });
}

}  // namespace srf_map::viz
