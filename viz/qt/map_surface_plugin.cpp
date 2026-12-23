#include "map_surface_plugin.hpp"

#include <QCheckBox>
#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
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
#include "srf_viz/core/block_mesh.hpp"
#include "srf_viz/core/fill_choice.hpp"
#include "srf_viz/qt/background.hpp"
#include "srf_viz/qt/fill_box.hpp"
#include "srf_viz/qt/point_cloud_view.hpp"
#include "srf_viz/qt/scene_view.hpp"
#include "srf_viz/qt/topic_picker.hpp"
#include "srf_viz/qt/viz_model.hpp"

namespace srf_map::viz {

using namespace srf_viz::qt;
using srf_viz::core::BlockMesh;
using srf_viz::core::ColorPoints;
using srf_viz::core::decode_points;
namespace msgs = srf_engine::msgs;

namespace {

// 구멍 채우기 칸 (기준 ★ 의 재구성 노드 · 불러온 면) — 화면 스레드만
struct Fill {
  std::map<std::string, srf_viz::core::FillChoice> by_robot;  // 로봇 이름 → 그 로봇의 칸 (앱이 [시작] 에서 새 id 로 다시 떠도 고른 값이 남는다)
  srf_viz::core::FillChoice* now = &by_robot[""];
  std::string app;                // 지금 칸의 로봇 "이름#id"
  QString error;                  // 노드가 거절한 까닭
  int turn = 0;                   // 늦게 온 답이 새 값을 덮지 않게
  std::size_t faces = 0;          // 받은 불러온 면의 수 · 그것이 바뀐 때부터
  QElapsedTimer quiet;
};

constexpr std::size_t kLive = 0, kLoaded = 1;  // PointCloudView 의 층

// 구독 스레드가 푼 점 · 화면이 같이 본다.
struct Surface {
  std::mutex mutex;
  std::array<ColorPoints, 2> live;  // [0] 지금 쌓은 것 [1] map_surface 안의 불러온 점
  ColorPoints loaded;               // map_surface_loaded
  BlockMesh live_mesh, loaded_mesh;  // 재구성 노드의 메시 · map_mesh_loaded
  std::string map_list;  // map_catalog: 저장된 지도들 · 지금 불러온 지도
  std::optional<std::string> map_name;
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

MapSurfacePlugin::MapSurfacePlugin(Map3dTopics topics) : VizPlugin({"map_surface", "3D map surface", "1.0", {"map_surface"}}), topics_(std::move(topics)) {}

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
    if (!message.clear) return ((*surface).*into).apply(message);
    (*surface).*into = std::move(fresh);
    return true;
  };
  // 바뀐 블록만, 여러 장으로 나뉘어 오므로 처음 · 빠졌을 때는 전체를 달라고 한다 (그 노드가 없으면 답이 없을 뿐이다). topic 이 비면 그만 받는다
  const auto listen_to = [this, surface, take_mesh, &model](BlockMesh Surface::*into) {
    return [this, surface, take_mesh, &model, into, subscription = std::make_shared<srf_engine::Subscription<msgs::nvblox_msgs::Mesh>>()](const QString& topic) {
      subscription->cancel();
      {
        std::lock_guard<std::mutex> lock(surface->mutex);
        ((*surface).*into).clear();
        surface->mesh_dirty = true;
      }
      if (topic.isEmpty()) return;
      auto resend = [this, &model, service = resend_service(topic.toStdString())] {
        run_in_background(
            this, [&model, service] { return model.node().call_service<msgs::TriggerRequest, msgs::TriggerResponse>(service, {}).success; }, [](std::optional<bool>, const std::string&) {});
      };
      *subscription = model.node().subscribe<msgs::nvblox_msgs::Mesh>(
          topic.toStdString(),
          [take_mesh, resend, into](const msgs::nvblox_msgs::Mesh& message) {
            if (!take_mesh(into, message)) resend();
          },
          srf_engine::QOS_KEEP_ALL);
      resend();
    };
  };
  const auto listen_live = listen_to(&Surface::live_mesh), listen_loaded = listen_to(&Surface::loaded_mesh);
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

  auto* view = new PointCloudView();
  const auto fill = std::make_shared<Fill>();
  auto* timer = new QTimer(view);
  QObject::connect(timer, &QTimer::timeout, view, [view, surface] {
    std::lock_guard<std::mutex> lock(surface->mutex);
    if (std::exchange(surface->mesh_dirty, false)) {
      view->set_layer_painted(kLive, !surface->live_mesh.empty());
      view->set_layer_painted(kLoaded, !surface->loaded_mesh.empty());
      view->refresh();
    }
    if (!std::exchange(surface->dirty, false)) return;
    // 불러온 지도: map_surface_loaded 가 비지 않으면 그것, 아니면 map_surface 안의 표시된 점 (web 과 같다)
    view->set_layer(kLoaded, surface->loaded.count() ? surface->loaded : surface->live[1]);
    view->set_layer(kLive, surface->live[0]);
    view->set_caption(QString("live %1 · loaded %2 점").arg(view->layer(kLive).count()).arg(view->layer(kLoaded).count()));
  });
  timer->start(200);
  view->set_painter([view, surface, fill](const srf_viz::core::ScreenMatrix& screen, srf_viz::core::PointCanvas& canvas) {
    if (view->style_name() != "Mesh") return;
    std::lock_guard<std::mutex> lock(surface->mutex);
    if (view->layer_visible(kLoaded)) surface->loaded_mesh.draw(screen, canvas, {.loaded_filled = fill->now->limit()});
    if (view->layer_visible(kLive)) surface->live_mesh.draw(screen, canvas);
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
  auto* live = new QCheckBox("Live 3D (지금 쌓은 것)", tab_);
  auto* loaded = new QCheckBox("Loaded 3D (불러온 지도)", tab_);
  auto* also = new QCheckBox("3D 화면에도", tab_);
  also->setToolTip("메인 3D 장면에 겹쳐 그린다 (web 의 Live 3D · Loaded 3D 도구)");
  also->setChecked(true);
  auto* fit = new QPushButton("맞춤", tab_);
  live->setChecked(true);
  loaded->setChecked(true);
  bar->addWidget(live);
  bar->addWidget(loaded);
  bar->addWidget(also);
  bar->addWidget(view->style_controls("map_surface", {"Points", "Boxes", "Mesh"}));
  const auto pick_fill = std::make_shared<std::function<void(std::string)>>();
  auto* holes = new FillBox("구멍 채우기", kFillHelp, [pick_fill](std::string value) { (*pick_fill)(std::move(value)); }, tab_);
  holes->hide();
  bar->addWidget(holes);
  bar->addWidget(fit);
  bar->addStretch();
  auto* topics = new QHBoxLayout();
  auto* points = new TopicPicker(model, {"점", "sensor_msgs/PointCloud2", QString::fromStdString(topics_.points), "map.points"}, tab_);
  auto* mesh = new TopicPicker(model, {"면", "nvblox_msgs/Mesh", QString::fromStdString(topics_.mesh), "map.mesh"}, tab_);
  auto* loaded_mesh = new TopicPicker(model, {"불러온 면", "nvblox_msgs/Mesh", srf_engine::MAP_MESH_LOADED_TOPIC_NAME, "map.mesh_loaded"}, tab_);
  topics->addWidget(points, 1);
  topics->addWidget(mesh, 1);
  topics->addWidget(loaded_mesh, 1);
  // 구멍 채우기: 값은 기준 ★ 의 노드에서 읽고 (5 초마다 — 다른 화면이 바꾼 것 · 늦게 붙은 노드), 바꾸기는 대상 모두에게. 노드가 없으면 이 화면의 불러온 면만
  const auto show_fill = [view, surface, holes, fill, limit = -1.0, scene = &host.scene()]() mutable {
    std::size_t faces = 0, filled = 0;
    bool known_mesh = false;
    SavedFill saved;
    {
      std::lock_guard<std::mutex> lock(surface->mutex);
      faces = surface->loaded_mesh.triangles(), filled = surface->loaded_mesh.filled();
      fill->now->sizes = surface->loaded_mesh.sizes();
      const std::string name = surface->map_name.value_or("");
      saved = saved_fill(surface->map_list, name);
      known_mesh = surface->map_name && saved_mesh(surface->map_list, name) == true;
    }
    if (std::exchange(fill->faces, faces) != faces) fill->quiet.start();
    // 지도에 적힌 것이 먼저. 적혀 있지 않으면 받은 면에서: 채운 면이 하나라도 왔거나, 다 왔는데 (2 초 조용하다) 없다
    if (!saved.filled && filled > 0) saved.filled = true;
    if (!saved.filled && faces > 0 && fill->quiet.elapsed() > 2000) saved.filled = false;
    fill->now->filled = saved.filled, fill->now->saved = saved.value;
    holes->setVisible(!fill->now->node.empty() || known_mesh || faces > 0);
    holes->render(*fill->now, fill->error.isEmpty() ? QString::fromStdString(fill->now->faces_text(filled, faces)) : fill->error, fill->error.isEmpty() ? QString::fromStdString(fill->now->saved_text()) : QString());
    if (std::exchange(limit, fill->now->limit()) == fill->now->limit()) return;
    view->refresh();
    scene->update();
  };
  const auto show = std::make_shared<std::function<void()>>(show_fill);
  const auto filter_of = [](const std::string& robot) { return robot.empty() ? srf_engine::net::AppFilter{} : srf_engine::net::app_named(robot); };
  // 대상들의 노드에 → 거절한 까닭 (작업 스레드)
  const auto set_nodes = [&model](const std::string& node, const std::string& value, const std::vector<srf_engine::net::AppFilter>& filters) {
    std::string failures;
    for (const auto& filter : filters) {
      const srf_engine::net::detail::PublishTargetScope scope(filter);
      std::string error;
      if (!model.set_parameters(node, {{kFillParameter, value}}, error)) failures += (failures.empty() ? "" : " · ") + (filter.name.empty() ? "" : filter.name + ": ") + error;
    }
    return failures;
  };
  const auto read_fill = std::make_shared<std::function<void()>>();
  const auto send_fill = [view, mesh, holes, fill, show, read = std::weak_ptr(read_fill), set_nodes](const std::string& value, std::vector<srf_engine::net::AppFilter> filters) {
    holes->set_busy(true);
    run_in_background(
        view, [set_nodes, node = mesh_node(mesh->topic().toStdString()), value, filters = std::move(filters)] { return set_nodes(node, value, filters); },
        [holes, fill, show, read, value, turn = ++fill->turn](std::optional<std::string> failures, const std::string& error) {
          holes->set_busy(false);
          if (turn != fill->turn) return;  // 그 사이 로봇이 바뀌었다
          fill->error = QString::fromStdString(failures ? *failures : error);
          if (fill->error.isEmpty()) fill->now->node = value;  // 받았다. 거절됐으면 옛 값
          (*show)();
          if (const auto again = read.lock()) (*again)();
        });
  };
  *read_fill = [&model, view, mesh, fill, show, filter_of, send_fill] {
    const std::string node = mesh_node(mesh->topic().toStdString()), robot = model.focus_robot();
    run_in_background(
        view, [&model, node, to = filter_of(robot)] {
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
        [mesh, fill, show, filter_of, send_fill, robot, turn = ++fill->turn](std::optional<std::pair<std::string, std::string>> values, const std::string&) {
          if (turn != fill->turn || !values) return;
          if (values->first.empty() && mesh->available() == true) return;  // 노드가 있는데 답이 늦은 것이면 그대로 둔다
          const std::string send = fill->now->read(values->first, values->second);
          (*show)();
          if (!send.empty()) send_fill(send, {filter_of(robot)});
        });
  };
  *pick_fill = [&model, fill, show, read_fill, send_fill](std::string value) {
    fill->now->picked = value;
    fill->error.clear();
    if (!fill->now->node.empty()) return send_fill(value, model.target_filters());
    (*show)();  // 화면만. 그 사이 노드가 생겼으면 read 가 보낸다
    (*read_fill)();
  };
  const auto restart_fill = [&model, holes, fill, show, read_fill] {
    fill->app = model.app_label(model.focus_robot());
    fill->now = &fill->by_robot[model.focus_robot()];
    fill->now->node.clear(), fill->error.clear();
    holes->reset();
    (*show)();
    (*read_fill)();
  };
  auto* fill_timer = new QTimer(view);
  QObject::connect(fill_timer, &QTimer::timeout, view, [&model, holes, fill, show, read_fill, restart_fill, ticks = 0]() mutable {
    if (fill->app != model.app_label(model.focus_robot())) return restart_fill();
    if (++ticks % 10 == 0 && !holes->busy()) return (*read_fill)();
    (*show)();
  });
  fill_timer->start(500);
  QObject::connect(mesh, &TopicPicker::changed, view, [fill, restart_fill] {  // 다른 노드다
    fill->by_robot.clear();
    restart_fill();
  });
  restart_fill();
  QObject::connect(points, &TopicPicker::changed, view, [surface, listen_points](const QString& topic) {
    {
      std::lock_guard<std::mutex> lock(surface->mutex);
      surface->live = {};
      surface->dirty = true;
    }
    listen_points(topic);
  });
  // 면은 Mesh 를 고른 동안만 받는다: 받는 쪽이 있으면 재구성 노드는 면을 만들고 (CPU), map_server 는 지도의 면 전체 (수십 MB) 를 보낸다.
  //   면이 있는지는 받지 않고 안다: 내는 토픽의 목록 · map_list 의 "mesh" 칸. 모르면 고를 수 있고, 골라서 4 초 안에 안 오면 까닭을 적고 점으로 보인다 (web 과 같다)
  const auto wanted = std::make_shared<QElapsedTimer>();
  const auto listen_meshes = [view, mesh, loaded_mesh, listen_live, listen_loaded, wanted] {
    const bool on = view->style_name() == "Mesh";
    if (on) wanted->start();
    else wanted->invalidate();
    listen_live(on ? mesh->topic() : QString());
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
    view->disable_style("Mesh", none ? kNoMesh : "");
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
  host.add_tab(tab_, "3D 지도");
}

void MapSurfacePlugin::shutdown() {
  if (tab_ != nullptr) {
    tab_->deleteLater();
    tab_ = nullptr;
  }
}

}  // namespace srf_map::viz
