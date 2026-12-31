#include "tui/maps_page.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <utility>

#include "core/map_catalog_model.hpp"
#include "core/map_merge.hpp"
#include "srf_engine/util/strings.hpp"
#include "srf_viz/core/bus.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/tui/app.hpp"
#include "srf_viz/tui/fill_ask.hpp"
#include "srf_viz/tui/menus/action_item.hpp"
#include "srf_viz/tui/menus/info_item.hpp"

namespace srf_map::viz {

namespace core = srf_viz::core;
namespace tui = srf_viz::tui;

struct MapsPage::Merging {
  std::atomic<bool> stop{false};
  std::mutex mutex;
  std::string said;
};

MapsPage::~MapsPage() {
  if (merging_) merging_->stop = true;
}

MapsPage::MapsPage(tui::App& app, MapCatalogModel& model)
    : Menu(srf_viz::i18n::tr_later("srf-map.common.map")), app_(app), model_(model), reader_(std::make_shared<SlamConfigReader>(app.bus().node().context())) {
  rebuild();
}

void MapsPage::tick() {
  if (model_.maps() != shown_maps_) rebuild();
  const std::string robot = app_.bus().robots().label(app_.bus().robots().focus());
  if (robot != std::exchange(robot_, robot)) config_ = {}, next_ = {};
  if (std::chrono::steady_clock::now() >= next_) read_config(false);
}

void MapsPage::read_config(bool fresh) {
  next_ = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  app_.bus().run([reader = reader_, robot = robot_, fresh] { return reader->read(robot, fresh); }).then(lifetime_.guard(), [this, turn = ++turn_](const core::Result<SlamConfig>& config) {
    if (turn == turn_ && config) config_ = config.value();
  });
}

void MapsPage::set_fill(const std::string& name, const std::string& value) {
  auto filters = app_.bus().robots().target_filters();
  auto task = app_.bus().run([&context = app_.bus().node().context(), filters, node = config_.save->node, name, value] { return set_text_parameter(context, filters, node, name, value); });
  app_.ui().run(srf_viz::tr("srf-map.maps.fill"), task, lifetime_.guard(), [this](const std::string& failure) {
    app_.ui().toast(failure.empty() ? std::string(srf_viz::tr("srf-map.maps.filling_for_saves_changed")) : srf_viz::i18n::text("srf-map.maps.filling_not_changed_2", failure.c_str()), failure.empty() ? core::Tone::Info : core::Tone::Error);
    read_config(true);
  });
}

void MapsPage::rebuild() {
  clear_items();
  add<tui::ActionItem>("s", srf_viz::i18n::tr_later("srf-map.maps.save_the_current_map"), [this] { save(); });
  const auto fills = [this] { return config_.save && config_.save->faces; };
  add<tui::ActionItem>("f", tui::LabelFn([this] { return std::string(srf_viz::tr("srf-map.maps.fill_3d_on_save")) + ": " + tui::fill_label(config_.save ? config_.save->fill_3d : ""); }), [this] {
    core::FillChoice fill;
    fill.read(config_.save->fill_3d, config_.save->initial_3d);
    tui::ask_fill(app_.ui(), srf_viz::tr("srf-map.maps.fill_3d_on_save"), fill, [this](const std::string& value) { set_fill("fill_holes_3d", value); });
  }, tui::PredicateFn{}, fills);
  add<tui::ActionItem>("g", tui::LabelFn([this] { return std::string(srf_viz::tr("srf-map.maps.2d_on_save")) + ": " + (config_.save && config_.save->fill_2d == "surface" ? srf_viz::tr("srf-map.maps.from_the_3d_faces") : config_.save && config_.save->fill_2d == "none" ? srf_viz::tr("srf-map.common.seen_only") : srf_viz::tr("srf-map.maps.small_gaps")); }), [this] {
    const auto choices = fill_2d_choices(*config_.save);
    std::vector<std::string> labels;
    std::size_t now = 0;
    for (std::size_t i = 0; i < choices.size(); ++i) {
      labels.push_back(choices[i].second + (choices[i].first == "surface" ? std::string(" · ") + srf_viz::tr("srf-map.common.only_faces_the_camera_saw") : ""));
      if (choices[i].first == config_.save->fill_2d) now = i;
    }
    app_.ui().select(srf_viz::tr("srf-map.maps.2d_on_save"), labels, [this, choices](std::optional<std::size_t> picked) {
      if (picked) set_fill("fill_holes_2d", choices[*picked].first);
    }, now);
  }, tui::PredicateFn{}, fills);
  add<tui::ActionItem>("u", srf_viz::i18n::tr_later("srf-map.maps.unload_the_map"), [this] { done(srf_viz::tr("srf-map.maps.unload"), model_.unload(), srf_viz::tr("srf-map.maps.the_map_is_unloaded")); });
  add<tui::ActionItem>("j", tui::LabelFn([this] { return std::string(merging_ ? srf_viz::tr("srf-map.merge.cancel_merging") : srf_viz::tr("srf-map.merge.merge_maps")); }), [this] { merge(); }, tui::PredicateFn{}, [this] {
    const auto to = app_.bus().robots().target();
    return merging_ != nullptr || can_merge_maps(app_.bus().node().context(), to);
  });
  shown_maps_ = model_.maps();
  if (shown_maps_.empty()) add<tui::InfoItem>(srf_viz::i18n::tr_later("srf-map.maps.no_saved_maps_map_list"));
  for (std::size_t i = 0; i < shown_maps_.size(); ++i) {
    const std::string name = shown_maps_[i].name;  // 글 = 이름 · origin/id (web · Qt 와 같다)
    add<tui::ActionItem>(i < 9 ? std::to_string(i + 1) : std::string(), name + map_id_text(shown_maps_, name, false), [this, name] { open_map(name); });
  }
}

tui::Lines MapsPage::center_lines() {
  const auto value = [](const std::string& s) { return s.empty() ? std::string("-") : s; };
  tui::Lines lines;
  lines.push_back({.text = srf_viz::tr("srf-map.maps.loaded_map_2"), .value = value(model_.loaded_map())});
  lines.push_back({.text = srf_viz::tr("srf-map.maps.map_state"), .value = value(model_.map_status())});
  if (merging_) {
    const std::lock_guard<std::mutex> lock(merging_->mutex);
    lines.push_back({.text = srf_viz::tr("srf-map.merge.merging"), .value = merging_->said});
  }
  lines.push_back({""});
  lines.push_back({srf_viz::i18n::text("srf-map.maps.maps_choose_one_to_load", shown_maps_.size()), core::Tone::Dim});
  return lines;
}

void MapsPage::open_map(const std::string& name) {
  const std::string star = app_.bus().robots().focus();  // 묻는 사이 ★ 가 바뀌면 (기억한 로봇이 붙는다) 그 로봇의 지도는 묻지 않은 것
  app_.ui().select(name, {srf_viz::tr("srf-map.maps.load"), srf_viz::tr("srf-map.common.delete")}, [this, name, star](std::optional<std::size_t> picked) {
    if (!picked) return;
    if (*picked == 0) {
      done(srf_viz::tr("srf-map.maps.load"), model_.load(name), srf_viz::i18n::text("srf-map.maps.loading_2", name.c_str()));
      return;
    }
    core::ConfirmSpec spec;
    spec.title = srf_viz::tr("srf-map.maps.delete_the_map_2");
    spec.body = {srf_viz::i18n::text("srf-map.maps.deletes_the_map_saved_on", name.c_str())};
    spec.question = srf_viz::tr("srf-map.maps.delete_it");
    spec.danger = true;
    app_.ui().confirm(spec, [this, name, star](bool yes) {
      if (yes && app_.bus().robots().focus() == star) done(srf_viz::tr("srf-map.common.delete"), model_.remove(name), srf_viz::i18n::text("srf-map.maps.deleted", name.c_str()));
    });
  });
}

void MapsPage::save() {
  core::InputSpec spec;
  spec.title = srf_viz::tr("srf-map.maps.save_the_map");
  spec.body = {srf_viz::tr("srf-map.maps.empty_the_robot_names_it")};
  spec.prompt = srf_viz::tr("srf-map.common.name");
  spec.initial = default_map_name(std::time(nullptr));
  app_.ui().input(spec, [this](std::optional<std::string> typed) {
    if (!typed) return;
    const std::string name = srf_engine::strings::trim(*typed);
    if (name.find_first_of("/\\") != std::string::npos) return app_.ui().toast(srf_viz::tr("srf-map.maps.the_name_is_empty_or"), core::Tone::Error);
    const auto send = [this, name] { done(srf_viz::tr("srf-map.maps.save"), model_.save(name), srf_viz::tr("srf-map.maps.saved_2") + (name.empty() ? std::string() : ": " + name)); };
    const auto maps = model_.maps();
    if (std::none_of(maps.begin(), maps.end(), [&](const MapEntry& map) { return map.name == name; })) return send();
    core::ConfirmSpec ask;
    ask.title = srf_viz::tr("srf-map.maps.save_the_map");
    ask.question = srf_viz::i18n::text("srf-map.maps.is_already_there_overwrite_it_2", name.c_str());
    ask.danger = true;
    app_.ui().confirm(ask, [this, send, star = app_.bus().robots().focus()](bool yes) {
      if (yes && app_.bus().robots().focus() == star) send();  // ★ 가 바뀌었으면 그 로봇의 지도는 묻지 않은 것
    });
  });
}

void MapsPage::merge() {
  if (merging_) {
    merging_->stop = true;
    return;
  }
  const std::string loaded = model_.loaded_map();
  if (loaded.empty()) return app_.ui().toast(srf_viz::tr("srf-map.merge.load_first"), core::Tone::Error);
  const auto to = app_.bus().robots().target();  // 줄을 고르는 사이 ★ 가 바뀌어도 이 로봇에
  std::vector<std::string> mine, others;
  for (const auto& map : shown_maps_) {
    mine.push_back(map.name);
    if (map.name != loaded) others.push_back(map.name);  // shortcut: 이 로봇의 지도만 — 터미널에는 지도 복사 화면이 없다, 다른 로봇의 것까지 고르려면 앱마다의 map_list 를 받는다
  }
  if (others.empty()) return app_.ui().toast(srf_viz::tr("srf-map.merge.no_other_map"), core::Tone::Error);
  std::vector<std::string> labels;
  for (const auto& name : others) labels.push_back(name + map_id_text(shown_maps_, name, false));
  app_.ui().choose_many(srf_viz::i18n::text("srf-map.merge.maps_to_add", loaded.c_str()), labels, std::vector<bool>(labels.size(), false), [this, to, loaded, mine, others](std::optional<std::vector<std::size_t>> picked) {
    if (!picked) return;
    if (picked->empty()) return app_.ui().toast(srf_viz::tr("srf-map.merge.choose_one"), core::Tone::Error);
    std::vector<MergeMap> maps{{"", loaded}};
    for (const auto i : *picked) maps.push_back({"", others[i]});
    core::InputSpec spec;
    spec.title = srf_viz::tr("srf-map.merge.merge_maps");
    spec.body = {srf_viz::i18n::text("srf-map.merge.stays", loaded.c_str())};
    spec.prompt = srf_viz::tr("srf-map.maps.save_as");
    spec.initial = suggest_copy_name(loaded + "-merged", mine);
    app_.ui().input(spec, [this, to, maps, mine](std::optional<std::string> name) {
      if (!name || name->empty()) return;
      if (std::find(mine.begin(), mine.end(), *name) != mine.end()) return app_.ui().toast(srf_viz::i18n::text("srf-map.merge.name_taken", name->c_str()), core::Tone::Error);
      merging_ = std::make_shared<Merging>();
      app_.bus().run([&context = app_.bus().node().context(), to, maps, mine, name = *name, merging = merging_] {
        return merge_maps(context, to, maps, mine, name, [&](double progress, const std::string& stage) {
          const std::lock_guard<std::mutex> lock(merging->mutex);
          merging->said = std::to_string(std::lround(100.0 * progress)) + " % · " + stage;
          return !merging->stop;
        });
      }).then(lifetime_.guard(), [this](const core::Result<std::string>& done) {
        merging_.reset();
        if (done) app_.ui().toast(done.value());
        else app_.ui().toast(srf_viz::i18n::text("srf-map.merge.not_merged", done.error().c_str()), core::Tone::Error);
      });
    });
  });
}

void MapsPage::done(const std::string& label, core::Task<core::Unit> task, std::string ok_text) {
  app_.ui().run(label, task, lifetime_.guard(), [this, ok_text = std::move(ok_text)](const core::Unit&) { app_.ui().toast(ok_text); });
}

}  // namespace srf_map::viz
