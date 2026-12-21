#include "map_surface_plugin.hpp"

#include <QCheckBox>
#include <QHash>
#include <QPointer>
#include <QHBoxLayout>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <mutex>

#include "srf_engine/msgs.hpp"
#include "srf_engine/qos.hpp"
#include "srf_viz/qt/scene_view.hpp"
#include "srf_viz/qt/viz_model.hpp"
#include "core/surface_decode.hpp"

namespace srf_map::viz {

using namespace srf_viz::qt;
namespace msgs = srf_engine::msgs;

namespace {

// 구독 스레드가 푼 점 · 화면이 같이 본다.
struct Surface {
  std::mutex mutex;
  std::array<SurfacePoints, 2> live;  // [0] 지금 쌓은 것 [1] map_surface 안의 불러온 점
  SurfacePoints loaded;               // map_surface_loaded
  bool dirty = false;
};

class SurfaceView final : public QWidget {
 public:
  SurfaceView(std::shared_ptr<Surface> surface, QWidget* scene) : surface_(std::move(surface)), scene_(scene) {
    setMinimumSize(320, 240);
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] {
      std::lock_guard<std::mutex> lock(surface_->mutex);
      if (!surface_->dirty) return;
      surface_->dirty = false;
      // 불러온 지도: map_surface_loaded 가 비지 않으면 그것, 아니면 map_surface 안의 표시된 점 (web 과 같다)
      loaded_ = surface_->loaded.count() ? surface_->loaded : surface_->live[1];
      live_ = surface_->live[0];
      if (!fitted_ && (live_.count() || loaded_.count())) fit();
      update();
      if (in_scene) scene_->update();
    });
    timer->start(200);
  }

  bool show_live = true, show_loaded = true, in_scene = true;

  // 메인 3D 장면에 겹쳐 그리기 (web 'Live 3D' · 'Loaded 3D' 도구). 색을 4비트로 묶어 묶음마다 한 번 그린다 (web CPU 길과 같다).
  // shortcut: 장면에는 최대 kScenePoints 점만 (stride) — SceneView 가 CPU QPainter 라 점마다 투영이 든다, 코어에 점 묶음 그리기가 생기면 다 그린다.
  void draw_scene(QPainter& painter, const std::function<std::optional<QPointF>(double, double, double)>& at) const {
    if (!in_scene) return;
    constexpr std::size_t kScenePoints = 30000;
    const std::size_t total = (show_live ? live_.count() : 0) + (show_loaded ? loaded_.count() : 0);
    if (total == 0) return;
    const std::size_t stride = std::max<std::size_t>(1, total / kScenePoints);
    QHash<std::uint32_t, QVector<QPointF>> buckets;
    const auto add = [&](const SurfacePoints& s) {
      for (std::size_t i = 0; i < s.count(); i += stride) {
        if (const auto p = at(s.xyz[i * 3], s.xyz[i * 3 + 1], s.xyz[i * 3 + 2])) buckets[s.rgb[i] & 0xf0f0f0u].push_back(*p);
      }
    };
    if (show_loaded) add(loaded_);
    if (show_live) add(live_);
    for (auto it = buckets.cbegin(); it != buckets.cend(); ++it) {
      painter.setPen(QPen(QColor::fromRgb(it.key() | 0x080808u), 2));
      painter.drawPoints(it.value().constData(), static_cast<int>(it.value().size()));
    }
  }

  void fit() {
    const SurfacePoints& any = loaded_.count() ? loaded_ : live_;
    if (!any.count()) return;
    float lo[3] = {1e30F, 1e30F, 1e30F}, hi[3] = {-1e30F, -1e30F, -1e30F};
    for (std::size_t i = 0; i < any.count(); i += std::max<std::size_t>(1, any.count() / 20000))
      for (int a = 0; a < 3; ++a) { lo[a] = std::min(lo[a], any.xyz[i * 3 + a]); hi[a] = std::max(hi[a], any.xyz[i * 3 + a]); }
    for (int a = 0; a < 3; ++a) target_[a] = (lo[a] + hi[a]) / 2;
    distance_ = std::max({hi[0] - lo[0], hi[1] - lo[1], 1.0F}) * 1.3;
    fitted_ = true;
    update();
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QImage image(size(), QImage::Format_RGB32);
    image.fill(QColor(18, 20, 26));
    std::vector<float> depth_buffer(static_cast<std::size_t>(width()) * height(), 1e30F);
    const double cy = std::cos(yaw_), sy = std::sin(yaw_), cp = std::cos(pitch_), sp = std::sin(pitch_);
    const double base = std::min(width(), height()) * 0.95;
    const auto draw = [&](const SurfacePoints& s) {
      const std::size_t stride = std::max<std::size_t>(1, s.count() / 400000);  // 그리는 점 수 상한
      for (std::size_t i = 0; i < s.count(); i += stride) {
        const double dx = s.xyz[i * 3] - target_[0], dy = s.xyz[i * 3 + 1] - target_[1], z = s.xyz[i * 3 + 2] - target_[2];
        const double rx = cy * dx + sy * dy, ry = -sy * dx + cy * dy;
        const double depth = ry * sp - z * cp + distance_;
        if (depth <= 0.08) continue;
        const double scale = base / depth;
        const int px = static_cast<int>(width() * 0.5 + rx * scale), py = static_cast<int>(height() * 0.56 - (ry * cp + z * sp) * scale);
        if (px < 0 || py < 0 || px >= width() - 1 || py >= height() - 1) continue;
        for (int oy = 0; oy < 2; ++oy)
          for (int ox = 0; ox < 2; ++ox) {
            float& d = depth_buffer[static_cast<std::size_t>(py + oy) * width() + px + ox];
            if (depth < d) { d = static_cast<float>(depth); image.setPixel(px + ox, py + oy, 0xff000000u | s.rgb[i]); }
          }
      }
    };
    if (show_loaded) draw(loaded_);
    if (show_live) draw(live_);
    QPainter painter(this);
    painter.drawImage(0, 0, image);
    painter.setPen(QColor(200, 210, 230));
    painter.drawText(8, 16, QString("live %1 · loaded %2 점   (끌기 = 돌리기, 휠 = 확대)").arg(live_.count()).arg(loaded_.count()));
  }
  void mousePressEvent(QMouseEvent* e) override { last_ = e->pos(); }
  void mouseMoveEvent(QMouseEvent* e) override {
    yaw_ -= (e->pos().x() - last_.x()) * 0.01;
    pitch_ = std::clamp(pitch_ - (e->pos().y() - last_.y()) * 0.01, 0.0, 1.45);  // 0 = 위에서 내려다봄
    last_ = e->pos();
    update();
  }
  void wheelEvent(QWheelEvent* e) override {
    distance_ = std::clamp(distance_ * std::pow(0.9, e->angleDelta().y() / 120.0), 0.3, 500.0);
    update();
  }

 private:
  std::shared_ptr<Surface> surface_;
  QWidget* scene_;
  SurfacePoints live_, loaded_;
  double target_[3] = {0, 0, 0};
  double yaw_ = 0.0, pitch_ = 0.9, distance_ = 8.0;
  bool fitted_ = false;
  QPoint last_;
};

}  // namespace

MapSurfacePlugin::MapSurfacePlugin() : VizPlugin({"map_surface", "3D map surface", "1.0", {"map_surface"}}) {}

void MapSurfacePlugin::initialize(VizHost& host) {
  if (tab_ != nullptr) return;
  auto surface = std::make_shared<Surface>();
  VizModel& model = host.model();
  model.node().subscribe<msgs::PointCloud2>(
      srf_engine::MAP_SURFACE_TOPIC_NAME,
      [surface, &model](const msgs::PointCloud2& cloud) {
        if (!model.from_focus()) return;
        auto parts = decode_surface(cloud);
        if (!parts) return;
        std::lock_guard<std::mutex> lock(surface->mutex);
        surface->live = std::move(*parts);
        surface->dirty = true;
      },
      srf_engine::QOS_LATCHED);
  model.node().subscribe<msgs::PointCloud2>(
      srf_engine::MAP_SURFACE_LOADED_TOPIC_NAME,
      [surface, &model](const msgs::PointCloud2& cloud) {
        if (!model.from_focus()) return;
        auto parts = decode_surface(cloud);
        if (!parts) return;
        std::lock_guard<std::mutex> lock(surface->mutex);
        surface->loaded = std::move((*parts)[0]);  // 모두 "불러온" 점이다 (색 표시 바이트가 없어 [0] 에 들어온다)
        surface->loaded.xyz.insert(surface->loaded.xyz.end(), (*parts)[1].xyz.begin(), (*parts)[1].xyz.end());
        surface->loaded.rgb.insert(surface->loaded.rgb.end(), (*parts)[1].rgb.begin(), (*parts)[1].rgb.end());
        surface->dirty = true;
      },
      srf_engine::QOS_LATCHED);

  auto* view = new SurfaceView(surface, &host.scene());
  const QPointer<SurfaceView> guard(view);
  host.scene().add_overlay([guard](QPainter& painter, const std::function<std::optional<QPointF>(double, double, double)>& at) {
    if (guard) guard->draw_scene(painter, at);
  });
  tab_ = new QWidget();
  auto* box = new QVBoxLayout(tab_);
  auto* bar = new QHBoxLayout();
  auto* live = new QCheckBox("Live 3D (지금 쌓은 것)", tab_);
  auto* loaded = new QCheckBox("Loaded 3D (불러온 지도)", tab_);
  auto* in_scene = new QCheckBox("3D 화면에도", tab_);
  in_scene->setToolTip("메인 3D 장면에 겹쳐 그린다 (web 의 Live 3D · Loaded 3D 도구)");
  in_scene->setChecked(true);
  auto* fit = new QPushButton("맞춤", tab_);
  live->setChecked(true);
  loaded->setChecked(true);
  bar->addWidget(live);
  bar->addWidget(loaded);
  bar->addWidget(in_scene);
  bar->addWidget(fit);
  bar->addStretch();
  box->addLayout(bar);
  box->addWidget(view, 1);
  QWidget* scene = &host.scene();
  QObject::connect(live, &QCheckBox::toggled, view, [view, scene](bool on) { view->show_live = on; view->update(); scene->update(); });
  QObject::connect(loaded, &QCheckBox::toggled, view, [view, scene](bool on) { view->show_loaded = on; view->update(); scene->update(); });
  QObject::connect(in_scene, &QCheckBox::toggled, view, [view, scene](bool on) { view->in_scene = on; scene->update(); });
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
