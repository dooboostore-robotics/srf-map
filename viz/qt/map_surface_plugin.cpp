#include "map_surface_plugin.hpp"

#include <QCheckBox>
#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "srf_engine/msgs.hpp"
#include "srf_engine/msgs/nvblox_msgs.hpp"
#include "srf_engine/net/origin.hpp"
#include "srf_engine/qos.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/core/block_mesh.hpp"
#include "srf_viz/core/fill_choice.hpp"
#include "srf_viz/core/hole_fill.hpp"
#include "srf_viz/core/splats.hpp"
#include "srf_viz/qt/background.hpp"
#include "srf_viz/qt/fill_box.hpp"
#include "srf_viz/qt/point_cloud_view.hpp"
#include "srf_viz/qt/scene_view.hpp"
#include "srf_viz/qt/topic_picker.hpp"
#include "srf_viz/qt/viz_model.hpp"
#include "srf_viz/qt/translator.hpp"

namespace srf_map::viz {

using namespace srf_viz::qt;
using srf_viz::core::BlockMesh;
using srf_viz::core::ColorPoints;
using srf_viz::core::decode_points;
namespace msgs = srf_engine::msgs;

namespace {

// 불러온 면의 구멍 채우기 칸 — 화면 스레드만
struct LoadedFill {
  std::string app;                   // 지금 칸의 로봇 "이름#id"
  srf_viz::core::FillChoice choice;  // 값은 QSettings 의 map_surface/fill/<로봇>
  std::string done;                  // 메웠거나 메우는 중인 것 "면의 판 지름". "" = 저장된 그대로
  std::optional<std::size_t> holes;  // 메운 구멍의 수. nullopt = 메우는 중
  std::size_t revision = 0;          // 받은 불러온 면의 판 · 그것이 바뀐 때부터
  QElapsedTimer quiet;
  [[nodiscard]] QString key() const { return QString::fromStdString("map_surface/fill/" + app.substr(0, app.find('#'))); }
};

// 노드의 fill_holes 를 보고 바꾸는 칸 (재구성 노드 · 스플랫 노드). 값은 기준 ★ 의 노드에서 읽고 (5 초마다 — 다른 화면이 바꾼 것 · 늦게 붙은 노드), 바꾸기는 대상 모두에게. 노드가 없으면 칸이 없다
class NodeFill final : public QObject {
 public:
  // node() = 노드 이름, late() = 노드가 있는 것을 안다 (답이 늦은 것뿐이다)
  NodeFill(VizModel& model, const QString& label, const QString& help, std::function<std::string()> node, std::function<bool()> late, QWidget* parent)
      : QObject(parent), model_(model), node_(std::move(node)), late_(std::move(late)), box_(new FillBox(label, help, [this](std::string value) { pick(std::move(value)); }, parent)) {
    box_->hide();
  }
  [[nodiscard]] FillBox* box() const { return box_; }

  void restart() {  // 다른 로봇
    now_ = &by_robot_[model_.focus_robot()];
    now_->value.clear(), error_.clear();
    box_->reset();
    show();
    read();
  }
  void forget() { by_robot_.clear(), now_ = &by_robot_[""]; }  // 다른 노드

  void read() {
    if (box_->busy()) return;
    const std::string node = node_(), robot = model_.focus_robot();
    run_in_background(
        this, [&model = model_, node, to = filter_of(robot)] {
          std::pair<std::string, std::string> values;  // 지금 · 켤 때
          if (node.empty()) return values;
          const srf_engine::net::detail::PublishTargetScope scope(to);
          const auto text = [&](const char* name) {
            const auto value = model.get_parameter(node, name);
            const auto* found = value ? std::get_if<std::string>(&*value) : nullptr;
            return found != nullptr ? *found : std::string();
          };
          values.first = text(kFillParameter);
          if (!values.first.empty()) values.second = text(kFillInitial);
          return values;
        },
        [this, robot, turn = ++turn_](std::optional<std::pair<std::string, std::string>> values, const std::string&) {
          if (turn != turn_ || !values || (values->first.empty() && late_())) return;  // 답이 늦은 것이면 그대로 둔다
          const std::string send = now_->read(values->first, values->second);
          show();
          if (!send.empty()) this->send(send, {filter_of(robot)});
        });
  }

 private:
  static srf_engine::net::AppFilter filter_of(const std::string& robot) { return robot.empty() ? srf_engine::net::AppFilter{} : srf_engine::net::app_named(robot); }
  void show() {
    box_->setVisible(!now_->value.empty());
    box_->render(*now_, error_);
  }
  void pick(std::string value) {
    now_->picked = value;
    error_.clear();
    send(value, model_.target_filters());
  }
  void send(const std::string& value, std::vector<srf_engine::net::AppFilter> filters) {
    box_->set_busy(true);
    run_in_background(
        this, [&model = model_, node = node_(), value, filters = std::move(filters)] {  // 대상들의 노드에 → 거절한 까닭
          std::string failures;
          for (const auto& filter : filters) {
            const srf_engine::net::detail::PublishTargetScope scope(filter);
            std::string error;
            if (!model.set_parameters(node, {{kFillParameter, value}}, error)) failures += (failures.empty() ? "" : " · ") + (filter.any() ? "" : srf_engine::net::to_string(filter) + ": ") + error;
          }
          return failures;
        },
        [this, value, turn = ++turn_](std::optional<std::string> failures, const std::string& error) {
          box_->set_busy(false);
          if (turn != turn_) return;  // 그 사이 로봇이 바뀌었다
          error_ = QString::fromStdString(failures ? *failures : error);
          if (error_.isEmpty()) now_->value = value;  // 받았다. 거절됐으면 옛 값
          show();
          read();
        });
  }

  VizModel& model_;
  std::function<std::string()> node_;
  std::function<bool()> late_;
  std::map<std::string, srf_viz::core::FillChoice> by_robot_;  // 로봇 이름 → 그 로봇의 칸 (앱이 [시작] 에서 새 id 로 다시 떠도 고른 값이 남는다)
  srf_viz::core::FillChoice* now_ = &by_robot_[""];
  QString error_;  // 노드가 거절한 까닭
  int turn_ = 0;   // 늦게 온 답이 새 값을 덮지 않게
  FillBox* box_;
};

constexpr std::size_t kLive = 0, kLoaded = 1;  // PointCloudView 의 층

// 그 토픽의 큰 메시지를 받고 있으면 "40 %", 아니면 ""
QString receiving(VizModel& model, const QString& topic) {
  const auto* peers = model.node().context().peer_network();
  if (peers == nullptr) return {};
  for (const auto& message : peers->incoming())
    if (message.topic == topic.toStdString()) return QString("%1 %").arg(100 * message.received / std::max<std::size_t>(message.total, 1));
  return {};
}

// 구독 스레드가 푼 점 · 화면이 같이 본다.
struct Surface {
  std::mutex mutex;
  std::array<ColorPoints, 2> live;  // [0] 지금 쌓은 것 [1] map_surface 안의 불러온 점
  ColorPoints loaded;               // map_surface_loaded
  BlockMesh live_mesh, loaded_mesh;  // 재구성 노드의 메시 · map_mesh_loaded
  BlockMesh loaded_holes;            // loaded_mesh 에 남은 구멍을 이 화면에서 메운 것
  std::size_t loaded_revision = 0;   // loaded_mesh 가 바뀔 때마다 는다
  std::shared_ptr<const srf_viz::core::Splats> splats;  // map_splats_loaded. nullptr = 아직 안 왔다, 0 개 = 스플랫이 없는 지도
  bool splats_wrong = false;  // 스플랫의 모양이 아니다
  std::string map_list;  // map_catalog: 저장된 지도들 · 지금 불러온 지도
  std::optional<std::string> map_name;
  std::string splats_progress;  // 스플랫 노드의 진단의 글 · 온 때
  std::chrono::steady_clock::time_point splats_progress_at{};
  std::map<std::string, std::pair<std::string, std::chrono::steady_clock::time_point>> live_troubles;  // 진단 이름 "<노드>: 3D map" → 그 글 (탈이 없으면 "") · 온 때
  bool dirty = false, mesh_dirty = false;
};

// 메인 3D 장면에 점으로 겹쳐 그리기 (web 'Live 3D' · 'Loaded 3D' 도구). 색을 4비트로 묶어 묶음마다 한 번 그린다 (web CPU 길과 같다).
// shortcut: 장면에는 최대 kScenePoints 점만 (stride) — SceneView 가 CPU QPainter 라 점마다 투영이 든다, 코어에 점 묶음 그리기가 생기면 다 그린다.
void draw_scene_points(const PointCloudView& view, QPainter& painter, const std::function<std::optional<QPointF>(double, double, double)>& at) {
  constexpr std::size_t kScenePoints = 30000;
  std::size_t total = 0;
  for (const std::size_t layer : {kLoaded, kLive}) total += view.layer_visible(layer) ? view.layer(layer).count() : 0;
  if (total == 0) return;
  const std::size_t stride = std::max<std::size_t>(1, total / kScenePoints);
  QHash<std::uint32_t, QVector<QPointF>> buckets;
  for (const std::size_t layer : {kLoaded, kLive}) {
    if (!view.layer_visible(layer)) continue;
    const ColorPoints& s = view.layer(layer);
    for (std::size_t i = 0; i < s.count(); i += stride) {
      if (const auto p = at(s.xyz[i * 3], s.xyz[i * 3 + 1], s.xyz[i * 3 + 2])) buckets[s.rgb[i] & 0xf0f0f0u].push_back(*p);
    }
  }
  for (auto it = buckets.cbegin(); it != buckets.cend(); ++it) {
    painter.setPen(QPen(QColor::fromRgb(it.key() | 0x080808u), 2));
    painter.drawPoints(it.value().constData(), static_cast<int>(it.value().size()));
  }
}

}  // namespace

MapSurfacePlugin::MapSurfacePlugin(Map3dTopics topics) : VizPlugin({"map_surface", srf_viz::i18n::english("srf-map.common.3d_map"), "1.0", {"map_surface"}}), topics_(std::move(topics)) {}

void MapSurfacePlugin::initialize(VizHost& host) {
  if (tab_ != nullptr) return;
  auto surface = std::make_shared<Surface>();
  VizModel& model = host.model();
  const auto listen_points = [surface, &model, subscription = std::make_shared<srf_engine::Subscription<msgs::PointCloud2>>()](const QString& topic) {
    subscription->cancel();
    *subscription = model.node().subscribe<msgs::PointCloud2>(
        topic.toStdString(),
        [surface, &model](const msgs::PointCloud2& cloud) {
          if (!model.from_focus()) return;
          auto parts = decode_points(cloud);
          if (!parts) return;
          std::lock_guard<std::mutex> lock(surface->mutex);
          surface->live = std::move(*parts);
          surface->dirty = true;
        },
        srf_engine::QOS_LATCHED);
  };
  // 면 하나를 넣는다. 전체 (clear) 는 잠그기 전에 만들어 화면을 세우지 않는다. 바뀐 블록이 빠졌으면 false
  const auto take_mesh = [surface, &model](BlockMesh Surface::*into, const msgs::nvblox_msgs::Mesh& message) {
    if (!model.from_focus()) return true;
    BlockMesh fresh;
    if (message.clear) fresh.apply(message);
    std::lock_guard<std::mutex> lock(surface->mutex);
    surface->mesh_dirty = true;
    if (into == &Surface::loaded_mesh) ++surface->loaded_revision, surface->loaded_holes.clear();
    if (!message.clear) return ((*surface).*into).apply(message);
    (*surface).*into = std::move(fresh);
    return true;
  };
  // 지금 쌓는 면: 바뀐 블록만 오므로 처음 · 빠졌을 때는 전체를 받아 온다 (그 노드가 없으면 답이 없을 뿐이다: 5 초 뒤에 다시). topic 이 비면 그만 받는다. 다른 로봇이면 다시 부른다
  const auto listen_live = [this, surface, take_mesh, &model, subscription = std::make_shared<srf_engine::Subscription<msgs::nvblox_msgs::Mesh>>(), turn = std::make_shared<std::atomic<int>>(0)](const QString& topic) {
    subscription->cancel();
    const int mine = ++*turn;
    {
      std::lock_guard<std::mutex> lock(surface->mutex);
      surface->live_mesh.wait_whole();
      surface->mesh_dirty = true;
    }
    if (topic.isEmpty()) return;
    const auto get_mesh = std::make_shared<std::function<void()>>();
    *get_mesh = [this, surface, &model, service = mesh_service(topic.toStdString()), turn, mine, robot = model.focus_robot(), weak = std::weak_ptr(get_mesh)] {
      const auto again = weak.lock();
      if (!again || mine != *turn) return;
      run_in_background(
          this,
          [surface, &model, service, turn, mine, robot] {  // 빠진 것 없이 받았나
            const srf_engine::net::detail::PublishTargetScope scope(robot.empty() ? srf_engine::net::AppFilter{} : srf_engine::net::app_named(robot));
            BlockMesh whole;
            whole.apply(model.node().call_service<msgs::Empty, msgs::nvblox_msgs::Mesh>(service, {}));
            std::lock_guard<std::mutex> lock(surface->mutex);
            if (mine != *turn) return true;
            surface->mesh_dirty = true;
            return surface->live_mesh.apply_whole(std::move(whole));
          },
          [this, again](std::optional<bool> all, const std::string&) {
            if (all == true) return;
            QTimer::singleShot(all ? 0 : 5000, this, [again] { (*again)(); });
          });
    };
    *subscription = model.node().subscribe<msgs::nvblox_msgs::Mesh>(
        topic.toStdString(),
        [take_mesh, get_mesh](const msgs::nvblox_msgs::Mesh& message) {
          if (!take_mesh(&Surface::live_mesh, message)) (*get_mesh)();
        },
        srf_engine::QOS_KEEP_ALL);
    (*get_mesh)();
  };
  // 불러온 면 · 스플랫 (메시지 하나가 수십 MB): 처음 고를 때 구독하고, 그 뒤로는 다른 Style 을 봐도 끊지 않는다 — 끊었다 다시 붙으면 로봇이 전부 다시 보낸다. 토픽 · 로봇이 바뀌면 새로
  const auto listen_loaded = [surface, take_mesh, &model, now = std::make_shared<QString>(), subscription = std::make_shared<srf_engine::Subscription<msgs::nvblox_msgs::Mesh>>()](const QString& topic) {
    const QString want = topic + ' ' + QString::fromStdString(model.focus_robot());
    if (topic.isEmpty() || std::exchange(*now, want) == want) return;
    subscription->cancel();
    {
      std::lock_guard<std::mutex> lock(surface->mutex);
      surface->loaded_mesh.clear(), surface->loaded_holes.clear(), ++surface->loaded_revision;
      surface->mesh_dirty = true;
    }
    *subscription = model.node().subscribe<msgs::nvblox_msgs::Mesh>(
        topic.toStdString(), [take_mesh](const msgs::nvblox_msgs::Mesh& message) { take_mesh(&Surface::loaded_mesh, message); }, srf_engine::QOS_LATCHED);
  };
  const auto listen_splats = [surface, &model, now = std::make_shared<QString>(), subscription = std::make_shared<srf_engine::Subscription<msgs::PointCloud2>>()](const QString& topic) {
    const QString want = topic + ' ' + QString::fromStdString(model.focus_robot());
    if (topic.isEmpty() || std::exchange(*now, want) == want) return;
    subscription->cancel();
    {
      std::lock_guard<std::mutex> lock(surface->mutex);
      surface->splats.reset(), surface->splats_wrong = false;
      surface->mesh_dirty = true;
    }
    *subscription = model.node().subscribe<msgs::PointCloud2>(
        topic.toStdString(),
        [surface, &model](const msgs::PointCloud2& cloud) {
          if (!model.from_focus()) return;
          auto splats = srf_viz::core::decode_splats(cloud);
          std::lock_guard<std::mutex> lock(surface->mutex);
          surface->splats_wrong = !splats;
          surface->splats = splats ? std::make_shared<const srf_viz::core::Splats>(std::move(*splats)) : nullptr;
          surface->mesh_dirty = true;
        },
        srf_engine::QOS_LATCHED);
  };
  model.node().subscribe<msgs::PointCloud2>(
      srf_engine::MAP_SURFACE_LOADED_TOPIC_NAME,
      [surface, &model](const msgs::PointCloud2& cloud) {
        if (!model.from_focus()) return;
        auto parts = decode_points(cloud);
        if (!parts) return;
        std::lock_guard<std::mutex> lock(surface->mutex);
        surface->loaded = std::move((*parts)[0]);  // 모두 "불러온" 점이다 (색 표시 바이트가 없어 [0] 에 들어온다)
        surface->loaded.xyz.insert(surface->loaded.xyz.end(), (*parts)[1].xyz.begin(), (*parts)[1].xyz.end());
        surface->loaded.rgb.insert(surface->loaded.rgb.end(), (*parts)[1].rgb.begin(), (*parts)[1].rgb.end());
        surface->dirty = true;
      },
      srf_engine::QOS_LATCHED);

  model.node().subscribe<msgs::String>("map_list", [surface, &model](const msgs::String& list) {
    if (!model.from_focus()) return;
    std::lock_guard<std::mutex> lock(surface->mutex);
    surface->map_list = list.data;
  }, srf_engine::QOS_LATCHED);
  model.node().subscribe<msgs::String>("map_name", [surface, &model](const msgs::String& name) {
    if (!model.from_focus()) return;
    std::lock_guard<std::mutex> lock(surface->mutex);
    surface->map_name = name.data;
  }, srf_engine::QOS_LATCHED);

  model.node().subscribe<msgs::DiagnosticArray>(srf_engine::DIAGNOSTICS_TOPIC_NAME, [surface, &model, name = splats_status(topics_.splats_node)](const msgs::DiagnosticArray& array) {
    for (const auto& status : array.status) {
      if (!model.from_focus()) continue;
      std::lock_guard<std::mutex> lock(surface->mutex);
      if (status.name.ends_with(kLiveStatus)) surface->live_troubles[status.name] = {status.level > 0 ? status.message : std::string(), std::chrono::steady_clock::now()};
      if (status.name != name) continue;
      surface->splats_progress = shows_splats(status.level, status.message) ? status.message : std::string(), surface->splats_progress_at = std::chrono::steady_clock::now();
    }
  });

  auto* view = new PointCloudView();
  const auto fill = std::make_shared<LoadedFill>();
  auto* timer = new QTimer(view);
  QObject::connect(timer, &QTimer::timeout, view, [view, surface] {
    std::lock_guard<std::mutex> lock(surface->mutex);
    if (std::exchange(surface->mesh_dirty, false)) {
      view->set_layer_painted(kLive, !surface->live_mesh.empty());
      view->set_layer_painted(kLoaded, !surface->loaded_mesh.empty() || (surface->splats && surface->splats->count() > 0));
      view->refresh();
    }
    if (!std::exchange(surface->dirty, false)) return;
    // 불러온 지도: map_surface_loaded 가 비지 않으면 그것, 아니면 map_surface 안의 표시된 점 (web 과 같다)
    view->set_layer(kLoaded, surface->loaded.count() ? surface->loaded : surface->live[1]);
    view->set_layer(kLive, surface->live[0]);
    view->set_caption(QObject::tr("srf-map.map_surface.live_loaded_points").arg(view->layer(kLive).count()).arg(view->layer(kLoaded).count()));
  });
  timer->start(200);
  // 면 · 스플랫은 그 Style 을 고른 동안에만 있다
  view->set_painter([view, surface](const srf_viz::core::ScreenMatrix& screen, srf_viz::core::PointCanvas& canvas, bool moving) {
    std::unique_lock<std::mutex> lock(surface->mutex);
    if (view->style_name() == "Mesh") {
      if (view->layer_visible(kLoaded)) surface->loaded_mesh.draw(screen, canvas), surface->loaded_holes.draw(screen, canvas);
      if (view->layer_visible(kLive)) surface->live_mesh.draw(screen, canvas);
    }
    const auto splats = surface->splats;
    lock.unlock();
    if (view->style_name() != "Splats" || !splats || splats->count() == 0 || !view->layer_visible(kLoaded)) return false;
    splats->draw(screen, canvas, moving ? 2 : 1);  // 50 만 개 · 1280 x 800: 다 그리면 초에 5 장, 반으로 줄이면 10 장 (24 스레드)
    return moving;
  });
  auto in_scene = std::make_shared<bool>(true);
  const QPointer<PointCloudView> guard(view);
  host.scene().add_overlay([guard, in_scene](QPainter& painter, const std::function<std::optional<QPointF>(double, double, double)>& at) {
    if (guard && *in_scene && !guard->solid_ready()) draw_scene_points(*guard, painter, at);
  });
  // 상자 · 면은 뒤를 다 가리므로 경로 · 로봇 아래에
  host.scene().add_underlay([guard, in_scene, scene = &host.scene()](QPainter& painter, const QMatrix4x4& map_to_clip) {
    if (guard && *in_scene && guard->solid_ready()) guard->draw_solid_in(painter, map_to_clip, scene->size());
  });
  tab_ = new QWidget();
  auto* box = new QVBoxLayout(tab_);
  auto* bar = new QHBoxLayout();
  auto* live = srf_viz::qt::say(new QCheckBox(tab_), "srf-map.map_surface.live_3d_being_built");
  auto* loaded = srf_viz::qt::say(new QCheckBox(tab_), "srf-map.map_surface.loaded_3d_saved_map");
  auto* also = srf_viz::qt::say(new QCheckBox(tab_), "srf-map.map_surface.in_the_3d_view_too");
  srf_viz::qt::say(also, "srf-map.map_surface.also_drawn_in_the_main", "toolTip");
  also->setChecked(true);
  auto* fit = srf_viz::qt::say(new QPushButton(tab_), "srf-map.map_surface.fit");
  live->setChecked(true);
  loaded->setChecked(true);
  bar->addWidget(live);
  bar->addWidget(loaded);
  bar->addWidget(also);
  bar->addWidget(view->style_controls("map_surface", {"Points", "Boxes", "Voxels", "Mesh", "Splats"}));
  const auto pick_loaded = std::make_shared<std::function<void(std::string)>>();
  auto* loaded_holes = new FillBox(srf_viz::i18n::tr_later("srf-map.map_surface.fill_holes_of_the_loaded"), kLoadedFillHelp, [pick_loaded](std::string value) { (*pick_loaded)(std::move(value)); }, tab_);
  loaded_holes->hide();
  bar->addWidget(fit);
  bar->addStretch();
  auto* topics = new QHBoxLayout();
  auto* points = new TopicPicker(model, {srf_viz::i18n::tr_later("srf-map.common.points"), "sensor_msgs/PointCloud2", QString::fromStdString(topics_.points), "map.points"}, tab_);
  auto* mesh = new TopicPicker(model, {srf_viz::i18n::tr_later("srf-map.map_surface.faces"), "nvblox_msgs/Mesh", QString::fromStdString(topics_.mesh), "map.mesh"}, tab_);
  auto* loaded_mesh = new TopicPicker(model, {srf_viz::i18n::tr_later("srf-map.map_surface.loaded_faces"), "nvblox_msgs/Mesh", srf_engine::MAP_MESH_LOADED_TOPIC_NAME, "map.mesh_loaded"}, tab_);
  topics->addWidget(points, 1);
  topics->addWidget(mesh, 1);
  auto* loaded_splats = new TopicPicker(model, {srf_viz::i18n::tr_later("srf-map.map_surface.loaded_splats"), "sensor_msgs/PointCloud2", srf_engine::MAP_SPLATS_LOADED_TOPIC_NAME, "map.splats"}, tab_);
  topics->addWidget(loaded_mesh, 1);
  topics->addWidget(loaded_splats, 1);
  auto* live_fill = new NodeFill(model, srf_viz::i18n::tr_later("srf-map.map_surface.fill_holes"), kFillHelp, [mesh] { return mesh_node(mesh->topic().toStdString()); }, [mesh] { return mesh->available() == true; }, tab_);
  auto* splats_fill = new NodeFill(model, srf_viz::i18n::tr_later("srf-map.map_surface.fill_holes_of_the_splats"), kSplatsFillHelp, [node = topics_.splats_node] { return node; }, [] { return false; }, tab_);
  int place = bar->indexOf(fit);
  for (QWidget* holes : {static_cast<QWidget*>(live_fill->box()), static_cast<QWidget*>(loaded_holes), static_cast<QWidget*>(splats_fill->box())}) bar->insertWidget(place++, holes);
  auto* splats_progress = new QLabel(tab_);
  srf_viz::qt::say(splats_progress, kSplatsProgressHelp, "toolTip");
  splats_progress->hide();
  bar->insertWidget(place, splats_progress);
  auto* live_trouble = new QLabel(tab_);
  srf_viz::qt::say(live_trouble, kLiveStatusHelp, "toolTip");
  live_trouble->hide();
  bar->insertWidget(place, live_trouble);
  QObject::connect(timer, &QTimer::timeout, view, [surface, splats_progress, live_trouble, mesh] {  // 3 초 넘게 없으면 (노드가 없다 · 꺼졌다) 감춘다
    std::lock_guard<std::mutex> lock(surface->mutex);
    const auto& [trouble, at] = surface->live_troubles[mesh_node(mesh->topic().toStdString()) + kLiveStatus];
    live_trouble->setVisible(!trouble.empty() && std::chrono::steady_clock::now() - at < std::chrono::seconds(3));
    live_trouble->setText(QObject::tr("srf-map.common.3d_map") + " " + QString::fromStdString(status_text(trouble)));
    splats_progress->setVisible(!surface->splats_progress.empty() && std::chrono::steady_clock::now() - surface->splats_progress_at < std::chrono::seconds(3));
    splats_progress->setText(QObject::tr("srf-map.map_surface.splats") + " " + QString::fromStdString(status_text(surface->splats_progress)));
  });
  // 불러온 면의 칸은 이 화면만: 남은 구멍을 작업 스레드에서 메운다
  const auto show_loaded_fill = [view, surface, loaded_holes, fill, scene = &host.scene()] {
    const std::string& value = fill->choice.value;
    const double diameter = QString::fromStdString(value).toDouble();  // "none" → 0
    bool known_mesh = false, faces = false;
    std::size_t revision = 0;
    {
      std::lock_guard<std::mutex> lock(surface->mutex);
      faces = !surface->loaded_mesh.empty(), revision = surface->loaded_revision;
      known_mesh = surface->map_name && saved_mesh(surface->map_list, *surface->map_name) == true;
      if (diameter <= 0.0 && !fill->done.empty()) surface->loaded_holes.clear(), surface->mesh_dirty = true;
    }
    if (std::exchange(fill->revision, revision) != revision || !fill->quiet.isValid()) fill->quiet.start();
    const std::string want = diameter > 0.0 && faces ? std::to_string(revision) + " " + value : "";
    loaded_holes->setVisible(known_mesh || faces);
    if (want != fill->done && (want.empty() || fill->quiet.elapsed() > 1000)) {
      fill->done = want, fill->holes.reset();
      if (!want.empty())
        run_in_background(
            view,
            [surface, diameter] {
              std::unique_lock<std::mutex> lock(surface->mutex);
              const auto [vertices, triangles] = surface->loaded_mesh.gather();
              lock.unlock();
              return srf_viz::core::fill_holes(vertices, triangles, diameter);
            },
            [surface, fill, want, revision, scene](std::optional<srf_viz::core::HolePatch> patch, const std::string&) {
              if (!patch || want != fill->done) return;  // 그 사이 지름이나 면이 바뀌었다
              fill->holes = patch->holes;
              std::lock_guard<std::mutex> lock(surface->mutex);
              if (revision != surface->loaded_revision) return;
              surface->loaded_holes.clear();
              surface->loaded_holes.set_block({0, 0, 0}, 1.0, std::move(patch->vertices), std::move(patch->triangles));
              surface->mesh_dirty = true;
              scene->update();
            });
    }
    loaded_holes->render(fill->choice, diameter <= 0.0 || !faces ? QString() : fill->holes ? QObject::tr("srf-map.map_surface.filled").arg(*fill->holes) : QObject::tr("srf-map.map_surface.filling"));
  };
  *pick_loaded = [fill, show_loaded_fill](std::string value) {
    fill->choice.value = value;
    QSettings("srf", "viz").setValue(fill->key(), QString::fromStdString(value));
    show_loaded_fill();
  };
  fill->choice.full = false;
  const auto show_splats = [view, loaded_splats, listen_splats] { listen_splats(view->style_name() == "Splats" ? loaded_splats->topic() : QString()); };
  const auto show_live = [view, mesh, listen_live] { listen_live(view->style_name() == "Mesh" ? mesh->topic() : QString()); };
  const auto restart_fill = [&model, loaded_holes, live_fill, splats_fill, fill, show_loaded_fill, show_splats, show_live] {  // 다른 로봇
    fill->app = model.app_label(model.focus_robot());
    std::string error;
    fill->choice.value = srf_viz::core::fill_diameter(QSettings("srf", "viz").value(fill->key()).toString().toStdString(), error).value_or("none");
    loaded_holes->reset();
    show_loaded_fill();
    live_fill->restart(), splats_fill->restart();
    show_splats(), show_live();
  };
  auto* fill_timer = new QTimer(view);
  QObject::connect(fill_timer, &QTimer::timeout, view, [&model, live_fill, splats_fill, fill, show_loaded_fill, restart_fill, ticks = 0]() mutable {
    if (fill->app != model.app_label(model.focus_robot())) return restart_fill();
    if (++ticks % 10 == 0) live_fill->read(), splats_fill->read();
    show_loaded_fill();
  });
  fill_timer->start(500);
  QObject::connect(mesh, &TopicPicker::changed, view, [live_fill] { live_fill->forget(), live_fill->restart(); });  // 다른 노드다
  restart_fill();
  QObject::connect(view, &PointCloudView::style_changed, view, show_splats);
  QObject::connect(loaded_splats, &TopicPicker::changed, view, show_splats);
  // 스플랫은 고르기 전에는 받지 않는다 (50 만 개 = 52 MB). 다 오기 전에는 점으로 보이고 몇 % 인지 적는다 (web 과 같다)
  QObject::connect(timer, &QTimer::timeout, view, [&model, view, surface, loaded_splats, scene = &host.scene(), shown = std::shared_ptr<const srf_viz::core::Splats>()]() mutable {
    std::lock_guard<std::mutex> lock(surface->mutex);
    const auto here = surface->splats ? std::optional(surface->splats->count()) : std::nullopt;
    const auto total = here.value_or(0) == 0 && surface->map_name ? saved_splats(surface->map_list, *surface->map_name) : here;
    view->disable_style("Splats", total == 0U ? QObject::tr(kNoSplats) : QString());
    if (view->style_name() != "Splats") return view->tell("");
    if (std::exchange(shown, surface->splats) != surface->splats) scene->update();
    const QString coming = receiving(model, loaded_splats->topic());
    view->tell(surface->splats_wrong                                                     ? QObject::tr("srf-map.map_surface.these_are_not_splats")
               : !coming.isEmpty()                                                       ? QObject::tr("srf-map.map_surface.receiving_splats").arg(coming)
               : total == 0U || surface->splats                                          ? QString()
                                                                                         : QObject::tr("srf-map.map_surface.receiving_splats_2"));
  });
  QObject::connect(points, &TopicPicker::changed, view, [surface, listen_points](const QString& topic) {
    {
      std::lock_guard<std::mutex> lock(surface->mutex);
      surface->live = {};
      surface->dirty = true;
    }
    listen_points(topic);
  });
  // 지금 쌓는 면은 Mesh 를 고른 동안만 (받는 쪽이 있으면 재구성 노드가 면을 만든다: CPU), 불러온 면은 처음 고를 때부터 받는다.
  //   면이 있는지는 받지 않고 안다: 내는 토픽의 목록 · map_list 의 "mesh" 칸. 모르면 고를 수 있고, 골라서 4 초 안에 안 오면 까닭을 적고 점으로 보인다 (web 과 같다)
  const auto wanted = std::make_shared<QElapsedTimer>();
  const auto listen_meshes = [view, loaded_mesh, show_live, listen_loaded, wanted] {
    const bool on = view->style_name() == "Mesh";
    if (on) wanted->start();
    else wanted->invalidate();
    show_live();
    listen_loaded(on ? loaded_mesh->topic() : QString());
  };
  QObject::connect(view, &PointCloudView::style_changed, view, listen_meshes);
  QObject::connect(mesh, &TopicPicker::changed, view, listen_meshes);
  QObject::connect(loaded_mesh, &TopicPicker::changed, view, listen_meshes);
  QObject::connect(timer, &QTimer::timeout, view, [view, surface, mesh, loaded_mesh, wanted] {
    std::lock_guard<std::mutex> lock(surface->mutex);
    bool none = mesh->available() == false && (loaded_mesh->available() == false || (surface->map_name && saved_mesh(surface->map_list, *surface->map_name) == false));
    if (wanted->isValid()) {
      none = wanted->elapsed() > 4000 && !(surface->map_name && saved_mesh(surface->map_list, *surface->map_name) == true) && surface->live_mesh.empty() && surface->loaded_mesh.empty();
    }
    view->disable_style("Mesh", none ? QObject::tr(kNoMesh) : QString());
  });
  listen_points(points->topic());
  if (view->style_name() == "Mesh") listen_meshes();
  box->addLayout(bar);
  box->addLayout(topics);
  box->addWidget(view, 1);
  QWidget* scene = &host.scene();
  QObject::connect(live, &QCheckBox::toggled, view, [view, scene](bool on) { view->set_layer_visible(kLive, on); scene->update(); });
  QObject::connect(loaded, &QCheckBox::toggled, view, [view, scene](bool on) { view->set_layer_visible(kLoaded, on); scene->update(); });
  QObject::connect(also, &QCheckBox::toggled, view, [in_scene, scene](bool on) { *in_scene = on; scene->update(); });
  QObject::connect(fit, &QPushButton::clicked, view, [view] { view->fit(); });
  host.add_tab(tab_, srf_viz::i18n::english("srf-map.common.3d_map"));
}

void MapSurfacePlugin::shutdown() {
  if (tab_ != nullptr) {
    tab_->deleteLater();
    tab_ = nullptr;
  }
}

}  // namespace srf_map::viz
