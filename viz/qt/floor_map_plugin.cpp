#include "floor_map_plugin.hpp"

#include <QSettings>
#include <QStringList>
#include <QTimer>

#include <map>
#include <mutex>
#include <string>
#include <utility>

#include "core/saved_map.hpp"
#include "floor_map_box.hpp"
#include "srf_engine/net/app_filter.hpp"
#include "srf_engine/qos.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/qt/app_overlays.hpp"
#include "srf_viz/qt/background.hpp"
#include "srf_viz/qt/viz_model.hpp"

namespace srf_map::viz {

using namespace srf_viz::qt;
using srf_viz::i18n::text;
using Kind = FloorChoice::Kind;
namespace msgs = srf_engine::msgs;

namespace {

constexpr char kSetting[] = "floor";  // as in the address of the web: live, App · map, App, name, origin, id

FloorChoice stored_choice() {
  const QStringList kept = QSettings("srf", "viz").value(kSetting).toStringList();
  const auto part = [&](int i) { return kept.value(i).toStdString(); };
  if (kept.size() > 1 && part(0) == "live") return {Kind::live, part(1)};
  if (kept.size() > 2 && part(0) == "map") return {Kind::saved, part(1), {part(2), part(3), part(4)}};
  return {};
}

void store_choice(const FloorChoice& choice) {
  QStringList kept;
  const auto add = [&](const std::string& part) { kept << QString::fromStdString(part); };
  if (choice.kind != Kind::own) add(choice.kind == Kind::live ? "live" : "map"), add(choice.app);
  if (choice.kind == Kind::saved) add(choice.map.name), add(choice.map.origin), add(choice.map.id);
  QSettings("srf", "viz").setValue(kSetting, kept);
}

}  // namespace

struct FloorMapPlugin::State {
  std::mutex mutex;
  std::map<std::string, std::string> lists, loaded;  // App → its map_list · map_name
};

FloorMapPlugin::FloorMapPlugin() : VizPlugin({"map", "srf-map.common.map", "1.0", {"map"}}), choice_(stored_choice()) {}
FloorMapPlugin::~FloorMapPlugin() { shutdown(); }

void FloorMapPlugin::initialize(VizHost& host) {
  host.add_lang(SRF_MAP_LANG);
  if (host_ != nullptr) return;
  host_ = &host;
  state_ = std::make_shared<State>();
  VizModel& model = host.model();
  for (const char* topic : {"map", "map_list", "map_name"}) model.reception().from_all(topic);  // the map of an App that is not chosen can lie on the floor
  const auto listen = [&](const char* topic, std::map<std::string, std::string> State::*into) {
    model.node().subscribe<msgs::String>(topic, [state = state_, into](const msgs::String& message) {
      std::lock_guard<std::mutex> lock(state->mutex);
      ((*state).*into)[srf_engine::net::message_origin().name] = message.data;
    }, srf_engine::QOS_LATCHED);
  };
  listen("map_list", &State::lists);
  listen("map_name", &State::loaded);
  host.add_scene_control([this](QWidget* view) {
    auto* box = new FloorMapBox(view);
    connect(box, &FloorMapBox::chosen, this, &FloorMapPlugin::choose);
    boxes_.emplace_back(box);
    return box;
  });
  if (auto* overlays = host.app_overlays()) {
    overlays->set_note([guard = QPointer<FloorMapPlugin>(this)](const std::string& app) {
      if (!guard || guard->host_ == nullptr) return AppOverlays::Note{};
      const auto note = guard->maps().note(app, guard->choice_);
      return AppOverlays::Note{QString::fromStdString(note.text), QString::fromStdString(note.tone)};
    });
  }
  timer_ = new QTimer(this);
  connect(timer_, &QTimer::timeout, this, &FloorMapPlugin::refresh);
  timer_->start(1000);
  refresh();
}

void FloorMapPlugin::shutdown() {
  if (host_ == nullptr) return;
  timer_->stop();
  for (const auto& box : boxes_)
    if (box) box->deleteLater();
  boxes_.clear();
  host_->model().set_floor_map(std::nullopt);
  host_ = nullptr;
}

FloorMaps FloorMapPlugin::maps() const {
  const VizModel& model = host_->model();
  std::vector<FloorMaps::App> apps;
  std::lock_guard<std::mutex> lock(state_->mutex);
  const auto of = [](const std::map<std::string, std::string>& values, const std::string& app) {
    const auto found = values.find(app);
    return found == values.end() ? std::string() : found->second;
  };
  for (const auto& name : model.robots()) apps.push_back({name, model.app_label(name), map_entries(of(state_->lists, name)), of(state_->loaded, name)});
  return FloorMaps(std::move(apps));
}

void FloorMapPlugin::refresh() {
  const FloorMaps now = maps();
  const auto groups = now.groups();
  const FloorChoice choice = now.owners(choice_).empty() ? FloorChoice{} : choice_;
  for (const auto& box : boxes_) {
    if (!box) continue;
    box->setVisible(!groups.empty());
    box->show_choices(groups, choice);
  }
  lay(now, choice);
}

void FloorMapPlugin::choose(const FloorChoice& choice) {
  choice_ = choice;
  store_choice(choice);
  refresh();
}

void FloorMapPlugin::say(const std::string& note, bool common) {
  for (const auto& box : boxes_)
    if (box) box->show_note(QString::fromStdString(note), common);
}

void FloorMapPlugin::lay(const FloorMaps& maps, const FloorChoice& choice) {
  VizModel& model = host_->model();
  if (choice.kind == Kind::own) {
    model.set_floor_map(std::nullopt);
    return say(text("srf-map.map.draws_each_robots_own_map"), false);
  }
  const auto owners = maps.owners(choice);
  if (choice.kind == Kind::live) {
    const auto& app = *owners.front();
    model.set_floor_map(FloorMap{app.name, nullptr});
    return say(text("srf-map.map.the_map_uses_now", app.label.c_str(), app.loaded.empty() ? text("srf-map.map.slam_running").c_str() : app.loaded.c_str()), false);
  }
  const bool common = owners.size() > 1;
  const std::string prefix = common ? text("srf-map.map.common_map") + " · " : "";
  if (const auto users = maps.users(choice); !users.empty()) {
    std::string who;
    for (const auto* app : users) who += (who.empty() ? "" : ", ") + app->label;
    model.set_floor_map(FloorMap{users.front()->name, nullptr});
    return say(prefix + text("srf-map.map.robots_using_this_map_drawn", who.c_str()), common);
  }
  if (saved_ && FloorMaps::same(saved_->choice, choice)) {
    model.set_floor_map(FloorMap{"", saved_->grid});
    return say(prefix + text("srf-map.map.no_robot_uses_this_map"), common);
  }
  model.set_floor_map(FloorMap{});  // nothing until it is here
  if (!fetching_ || !FloorMaps::same(*fetching_, choice)) fetch(*owners.front(), choice);
}

void FloorMapPlugin::fetch(const FloorMaps::App& owner, const FloorChoice& choice) {
  fetching_ = choice;
  say(text("srf-map.map.getting_the_saved_map"), false);
  std::string name = choice.map.name;  // another App may have the same map under another name
  for (const auto& map : owner.maps)
    if (FloorMaps::same(choice, {Kind::saved, owner.name, map})) name = map.name;
  run_in_background(
      this, [&context = host_->model().node().context(), from = srf_engine::net::app_named(owner.name), name] { return saved_map(context, from, name); },
      [this, choice](std::optional<msgs::OccupancyGrid> grid, const std::string& error) {
        if (!fetching_ || !FloorMaps::same(*fetching_, choice) || host_ == nullptr) return;  // another one was chosen meanwhile
        fetching_.reset();
        if (!grid) return say(text("srf-map.map.cannot_get_the_map", error.c_str()), false);  // the timer asks again
        saved_ = Saved{choice, std::make_shared<const msgs::OccupancyGrid>(std::move(*grid))};
        refresh();
      });
}

}  // namespace srf_map::viz
