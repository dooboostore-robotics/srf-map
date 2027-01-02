#include "map_surface_plugin.hpp"

#include <QPainter>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <optional>
#include <utility>

#include "loaded_fill.hpp"
#include "map_surface_controls.hpp"
#include "srf_engine/context.hpp"
#include "srf_engine/net/net_peer.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/qt/point_style.hpp"
#include "srf_viz/qt/scene_view.hpp"
#include "srf_viz/qt/topic_picker.hpp"
#include "srf_viz/qt/viz_model.hpp"
#include "surface_topics.hpp"

namespace srf_map::viz {

using namespace srf_viz::qt;
using Part = AppSurfaceView::Part;

namespace {

constexpr int kRefreshMs = 200;
constexpr const char *kLive = "map_surface", *kLoaded = "map_surface_loaded";  // the switches above the views, as in the web

// "40 %" while a big message of this topic comes from this App, else ""
std::string receiving(VizModel& model, const std::string& topic, const std::string& app) {
  const auto* peers = model.node().context().peer_network();
  if (peers == nullptr) return {};
  for (const auto& message : peers->incoming())
    if (message.topic == topic && message.app == app) return std::to_string(100 * message.received / std::max<std::size_t>(message.total, 1)) + " %";
  return {};
}

}  // namespace

MapSurfacePlugin::MapSurfacePlugin(Map3dTopics topics) : VizPlugin({"map_surface", "srf-map.common.3d_map", "1.0", {"map_surface"}}), topics_(std::move(topics)) {}
MapSurfacePlugin::~MapSurfacePlugin() { shutdown(); }

void MapSurfacePlugin::initialize(VizHost& host) {
  host.add_lang(SRF_MAP_LANG);
  if (host_ != nullptr) return;
  host_ = &host;
  surfaces_ = std::make_shared<AppSurfaces>();
  subscriptions_ = std::make_unique<SurfaceTopics>(host.model().node(), surfaces_, topics_);
  controls_ = std::make_unique<MapSurfaceControls>(host, topics_);
  host.add_display_tool(kLive, srf_viz::i18n::tr_later("srf-map.map_surface.live_3d"));
  host.add_display_tool(kLoaded, srf_viz::i18n::tr_later("srf-map.map_surface.loaded_3d"));
  // under the ways and the robots: boxes and faces cover all that is behind them
  host.scene().add_underlay([guard = QPointer<MapSurfacePlugin>(this)](QPainter& painter, const QMatrix4x4& map_to_clip) {
    if (guard && guard->host_ != nullptr) guard->paint(painter, map_to_clip);
  });
  connect(&controls_->style(), &PointStyle::changed, this, &MapSurfacePlugin::listen);
  for (auto* picker : {&controls_->live_faces(), &controls_->loaded_faces(), &controls_->splats()}) connect(picker, &TopicPicker::changed, this, &MapSurfacePlugin::listen);
  connect(&controls_->points(), &TopicPicker::changed, this, [this](const QString& topic) { subscriptions_->points(topic.toStdString()); });
  subscriptions_->points(controls_->points().topic().toStdString());
  listen();
  timer_ = new QTimer(this);
  connect(timer_, &QTimer::timeout, this, &MapSurfacePlugin::refresh);
  timer_->start(kRefreshMs);
  refresh();
}

void MapSurfacePlugin::shutdown() {
  if (host_ == nullptr) return;
  host_ = nullptr;
  timer_->stop();
  subscriptions_.reset();
  views_.clear();  // they know the style of the controls
  controls_.reset();
}

std::vector<std::string> MapSurfacePlugin::apps() const {
  const VizModel& model = host_->model();
  const auto& floor = model.floor_map();
  if (!floor) return model.drawn_apps();
  return floor->app.empty() ? std::vector<std::string>{} : std::vector{floor->app};
}

AppSurfaceView& MapSurfacePlugin::view(const std::string& app) {
  auto& view = views_[app];
  if (!view) {
    view = std::make_unique<AppSurfaceView>(host_->model(), app, surfaces_->of(app), controls_->style());
    connect(view.get(), &AppSurfaceView::changed, this, [this] { canvas_.refresh(); });
  }
  return *view;
}

void MapSurfacePlugin::listen() {
  canvas_.refresh();
  const QString style = controls_->style().name();
  if (style != "Mesh") faces_since_.invalidate();
  else if (!faces_since_.isValid()) faces_since_.start();
  subscriptions_->live_faces(style == "Mesh" ? controls_->live_faces().topic().toStdString() : "");
  if (style == "Mesh") subscriptions_->loaded_faces(controls_->loaded_faces().topic().toStdString());
  if (style == "Splats") subscriptions_->splats(controls_->splats().topic().toStdString());
}

void MapSurfacePlugin::refresh() {
  VizModel& model = host_->model();
  const auto there = model.robots();
  surfaces_->keep(there);
  std::erase_if(views_, [&](const auto& view) { return !view.first.empty() && std::find(there.begin(), there.end(), view.first) == there.end(); });
  double boxes = 0.0;
  for (const auto& app : apps()) {
    auto& one = view(app);
    one.update();
    one.fill_holes(controls_->loaded_fill().diameter(app));
    if (controls_->style().name() == "Mesh") one.ask_for_faces(mesh_service(controls_->live_faces().topic().toStdString()));
    boxes = std::max(boxes, one.box_size());
  }
  controls_->style().show_drawn_size(controls_->style().cells() ? boxes : 0.0);
  const std::string reference = model.focus_robot();
  controls_->show(reference, view(reference));
  explain();
  if (++ticks_ % (5000 / kRefreshMs) == 0 && host_->scene().isVisible()) controls_->read_nodes();
}

void MapSurfacePlugin::explain() {
  VizModel& model = host_->model();
  PointStyle& style = controls_->style();
  const std::string reference = model.focus_robot();
  const AppSurface& mine = view(reference).surface();
  std::vector<const AppSurface*> drawn;
  for (const auto& app : apps()) drawn.push_back(&view(app).surface());
  if (drawn.empty()) {  // a saved map lies on the floor: nothing to say about a 3D map
    style.disable("Mesh", ""), style.disable("Splats", ""), style.tell("");
    return;
  }
  const std::string faces_come = receiving(model, controls_->loaded_faces().topic().toStdString(), reference);

  // Whether there are faces is known without receiving them: which topics there are, and what the catalog of maps says. Not known: it can be chosen, and when nothing comes for 4 s it says why
  const bool saved_none = mine.saved_faces() == false;
  bool no_faces = controls_->live_faces().available() == false && (controls_->loaded_faces().available() == false || saved_none);
  if (faces_since_.isValid()) {
    no_faces = faces_since_.elapsed() > 4000 && mine.saved_faces() != true && faces_come.empty() &&
               std::none_of(drawn.begin(), drawn.end(), [](const AppSurface* surface) { return surface->has_live_faces() || surface->has_loaded_faces(); });
  }
  style.disable("Mesh", no_faces ? QObject::tr(kNoMesh) : QString());

  const auto splats_of = [](const AppSurface& surface) -> std::optional<std::size_t> {  // nullopt = not known
    const auto splats = surface.splats();
    if (splats && splats->count() > 0) return splats->count();
    const auto saved = surface.saved_splat_count();
    return saved || !splats ? saved : 0;
  };
  style.disable("Splats", std::all_of(drawn.begin(), drawn.end(), [&](const AppSurface* surface) { return splats_of(*surface) == 0U; }) ? QObject::tr(kNoSplats) : QString());

  const auto coming = [](const char* what, const std::string& percent) { return QString::fromStdString(srf_viz::i18n::text("srf-map.map_surface.receiving", srf_viz::tr(what), percent.c_str())); };
  QString text;
  if (style.name() == "Mesh" && !faces_come.empty()) text = coming("srf-map.map_surface.loaded_faces_2", faces_come);
  if (style.name() == "Splats") {
    const std::string percent = receiving(model, controls_->splats().topic().toStdString(), reference);
    if (mine.splats_wrong()) text = QObject::tr("srf-map.map_surface.these_are_not_splats");
    else if (!percent.empty()) text = coming("srf-map.map_surface.splats_2", percent);
    else if (splats_of(mine) != 0U && !mine.splats()) text = QObject::tr("srf-map.map_surface.receiving_splats_2");
  }
  style.tell(text);
}

void MapSurfacePlugin::paint(QPainter& painter, const QMatrix4x4& map_to_clip) {
  const SceneView& scene = host_->scene();
  const bool live = scene.enabled(kLive), loaded = scene.enabled(kLoaded);
  if (!live && !loaded) return;
  std::vector<std::string> names;
  std::vector<AppSurfaceView*> views;
  std::vector<QMatrix4x4> to_clip;
  for (const auto& app : apps()) {
    const auto matrix = frame_to_clip(host_->model(), map_to_clip, app, "map");
    if (!matrix) continue;
    names.push_back(app), views.push_back(&view(app)), to_clip.push_back(*matrix);
  }
  if (views.empty()) return;
  if (auto now = std::tuple(std::move(names), live, loaded, scene.point_scale()); now != painted_) {
    painted_ = std::move(now);
    canvas_.refresh();
  }
  canvas_.paint(painter, to_clip, [&](const auto& screens, auto& canvas, bool moving) {
    bool rough = false;
    for (std::size_t i = 0; i < views.size(); ++i) {
      if (loaded) rough |= views[i]->draw(Part::loaded, screens[i], canvas, scene.point_scale(), moving);
      if (live) rough |= views[i]->draw(Part::live, screens[i], canvas, scene.point_scale(), moving);
    }
    return rough;
  });
}

}  // namespace srf_map::viz
