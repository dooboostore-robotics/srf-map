#include "markers_plugin.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>
#include <optional>
#include <set>

#include "core/marker_draw.hpp"
#include "core/marker_form.hpp"
#include "srf_engine/qos.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/qt/app_overlays.hpp"
#include "srf_viz/qt/background.hpp"
#include "srf_viz/qt/map_view.hpp"
#include "srf_viz/qt/scene_view.hpp"
#include "srf_viz/qt/viz_model.hpp"
#include "srf_viz/qt/translator.hpp"

namespace srf_map::viz {

using namespace srf_viz::qt;
namespace msgs = srf_engine::msgs;

namespace {

using At2 = std::function<QPointF(double, double)>;
using At3 = std::function<std::optional<QPointF>(double, double, double)>;

QColor color_of(const std::string& kind, const std::vector<msgs::KeyValue>& properties, double alpha) {
  const auto c = item_color(kind, properties);
  return QColor(c[0], c[1], c[2], static_cast<int>(alpha * 255));
}

QString zone_key(const std::string& name) { return "z:" + QString::fromStdString(name); }
QString marker_key(const std::string& name) { return "m:" + QString::fromStdString(name); }

// web map_zones draw2d: path = 선 + 점 + 첫 점에 이름, 그 밖 = 바닥 투영 채움 + 테두리 (keepout 점선) + 가운데 이름 ≤속도
void draw_zones_2d(QPainter& painter, const At2& at, const msgs::MapMarkers& data, const QSet<QString>& hidden, const std::string& selected) {
  for (const auto& zone : data.zones) {
    if (hidden.contains(zone_key(zone.name))) continue;
    QPolygonF points;
    for (const auto& [x, y] : footprint(zone)) points << at(x, y);
    const bool chosen = zone.name == selected;
    const QString name = QString::fromStdString(zone.name);
    if (zone.shape == "path") {
      if (points.size() < 2) continue;
      painter.setPen(QPen(color_of(zone.kind, zone.properties, 0.95), chosen ? 3 : 2));
      painter.drawPolyline(points);
      painter.setPen(Qt::NoPen);
      painter.setBrush(color_of(zone.kind, zone.properties, 1));
      for (const auto& p : points) painter.drawEllipse(p, 3, 3);
      painter.setPen(color_of(zone.kind, zone.properties, 1));
      painter.drawText(points[0] + QPointF(6, -6), name);
      continue;
    }
    if (points.size() < 3) continue;
    QPen outline(color_of(zone.kind, zone.properties, 0.95), chosen ? 2.5 : 1.5);
    if (zone.kind == "keepout") outline.setDashPattern({4, 2.67});  // web [6,4] px (Qt 은 선 굵기 배수)
    painter.setPen(outline);
    painter.setBrush(color_of(zone.kind, zone.properties, chosen ? 0.35 : 0.18));
    painter.drawPolygon(points);
    QPointF center;
    for (const auto& p : points) center += p / points.size();
    const std::string limit = property(zone.properties, "speed_limit");
    painter.setPen(color_of(zone.kind, zone.properties, 1));
    painter.drawText(center - QPointF(20, 0), name + (limit.empty() ? "" : QString(" ≤%1m/s").arg(QString::fromStdString(limit))));
  }
}

// web map_markers draw2d: 큰 마커 (scale x·y 가 둘 다 12 px 넘음) = 회전한 사각형, 그 밖 = 원; 방향 선 (누움 = 긴 축 선); 라벨
void draw_markers_2d(QPainter& painter, const At2& at, double zoom, const msgs::MapMarkers& data, const QSet<QString>& hidden,
                     const std::string& selected) {
  for (const auto& m : data.markers) {
    if (hidden.contains(marker_key(m.name))) continue;
    const QPointF p = at(m.pose.position.x, m.pose.position.y);
    const double yaw = yaw_of(m.pose.orientation), sx = m.scale.x * zoom, sy = m.scale.y * zoom;
    const double radius = std::max(5.0, std::max(sx, sy) / 2);
    painter.setPen(QPen(color_of(m.kind, m.properties, 1), 1.5));
    painter.setBrush(color_of(m.kind, m.properties, m.name == selected ? 0.6 : 0.35));
    if (sx > 12 && sy > 12) {
      painter.save();
      painter.translate(p);
      painter.rotate(-yaw * 180 / M_PI);
      painter.drawRect(QRectF(-sx / 2, -sy / 2, sx, sy));
      painter.restore();
    } else {
      painter.drawEllipse(p, radius, radius);
    }
    const QPointF dir(std::cos(yaw), -std::sin(yaw));  // 화면 y 는 아래로
    if (property(m.properties, "pose") == "lying") {
      const std::string length = property(m.properties, "length");
      const double half = std::max(radius + 6, (length.empty() ? 0.12 : std::atof(length.c_str())) / 2 * zoom);
      painter.setPen(QPen(color_of(m.kind, m.properties, 1), 3));
      painter.drawLine(p - dir * half, p + dir * half);
    } else {
      painter.drawLine(p, p + dir * (radius + 8));
    }
    painter.setPen(QColor(0xe8, 0xee, 0xf8));
    painter.drawText(p + QPointF(radius + 4, -radius - 2), QString::fromStdString(marker_label(m)));
  }
}

// web map_zones draw3d: path = 바닥 선, 구 = 원 세 개, 상자 = 여덟 꼭짓점 (yaw 만), 다각형 = min_z~max_z 기둥
void draw_zones_3d(QPainter& painter, const At3& at, const msgs::MapMarkers& data, const QSet<QString>& hidden) {
  const auto line = [&](double ax, double ay, double az, double bx, double by, double bz) {
    const auto a = at(ax, ay, az), b = at(bx, by, bz);
    if (a && b) painter.drawLine(*a, *b);
  };
  for (const auto& zone : data.zones) {
    if (hidden.contains(zone_key(zone.name))) continue;
    painter.setPen(QPen(color_of(zone.kind, zone.properties, 0.9), 1.2));
    if (zone.shape == "path") {
      for (std::size_t i = 1; i < zone.polygon.size(); ++i)
        line(zone.polygon[i - 1].x, zone.polygon[i - 1].y, 0.02, zone.polygon[i].x, zone.polygon[i].y, 0.02);
      continue;
    }
    if (zone.shape == "sphere") {
      const auto& c = zone.pose.position;
      const double r = zone.size.x;
      for (int ring = 0; ring < 3; ++ring) {
        for (int i = 0; i < 32; ++i) {
          const double a0 = i / 32.0 * 2 * M_PI, a1 = (i + 1) / 32.0 * 2 * M_PI;
          const auto pt = [&](double a) {
            return ring == 0 ? std::array{c.x + r * std::cos(a), c.y + r * std::sin(a), c.z}
                 : ring == 1 ? std::array{c.x + r * std::cos(a), c.y, c.z + r * std::sin(a)}
                             : std::array{c.x, c.y + r * std::cos(a), c.z + r * std::sin(a)};
          };
          const auto p0 = pt(a0), p1 = pt(a1);
          line(p0[0], p0[1], p0[2], p1[0], p1[1], p1[2]);
        }
      }
      continue;
    }
    double z0 = 0, z1 = 0;
    if (zone.shape == "box") {
      z0 = zone.pose.position.z - zone.size.z / 2;
      z1 = zone.pose.position.z + zone.size.z / 2;
    } else {
      z0 = zone.min_z;
      z1 = zone.max_z != 0 ? zone.max_z : (zone.min_z != 0 ? zone.min_z : 0.3);  // 높이 제한 없는 2D 구역은 얇은 벽으로
    }
    const auto base = footprint(zone);
    for (std::size_t i = 0; i < base.size(); ++i) {
      const auto& [ax, ay] = base[i];
      const auto& [bx, by] = base[(i + 1) % base.size()];
      line(ax, ay, z0, bx, by, z0);
      line(ax, ay, z1, bx, by, z1);
      line(ax, ay, z0, ax, ay, z1);
    }
  }
}

// web map_markers draw3d: 바닥→높이 기둥, 부피가 있으면 상자, 0.15 m 방향 선, 점 + 이름·크기
void draw_markers_3d(QPainter& painter, const At3& at, const msgs::MapMarkers& data, const QSet<QString>& hidden) {
  const auto line = [&](double ax, double ay, double az, double bx, double by, double bz) {
    const auto a = at(ax, ay, az), b = at(bx, by, bz);
    if (a && b) painter.drawLine(*a, *b);
  };
  for (const auto& m : data.markers) {
    if (hidden.contains(marker_key(m.name))) continue;
    const auto& p = m.pose.position;
    const auto& s = m.scale;
    const double yaw = yaw_of(m.pose.orientation), c = std::cos(yaw), sn = std::sin(yaw);
    painter.setPen(QPen(color_of(m.kind, m.properties, 1), 1.5));
    line(p.x, p.y, 0, p.x, p.y, p.z);
    if (s.x > 0 && s.y > 0 && s.z > 0) {
      std::array<std::pair<double, double>, 4> corners;
      const int signs[4][2] = {{1, 1}, {1, -1}, {-1, -1}, {-1, 1}};
      for (int i = 0; i < 4; ++i) {
        const double dx = signs[i][0] * s.x / 2, dy = signs[i][1] * s.y / 2;
        corners[i] = {p.x + dx * c - dy * sn, p.y + dx * sn + dy * c};
      }
      for (int i = 0; i < 4; ++i) {
        const auto& [ax, ay] = corners[i];
        const auto& [bx, by] = corners[(i + 1) % 4];
        line(ax, ay, p.z - s.z / 2, bx, by, p.z - s.z / 2);
        line(ax, ay, p.z + s.z / 2, bx, by, p.z + s.z / 2);
        line(ax, ay, p.z - s.z / 2, ax, ay, p.z + s.z / 2);
      }
    }
    line(p.x, p.y, p.z, p.x + c * 0.15, p.y + sn * 0.15, p.z);
    if (const auto screen = at(p.x, p.y, p.z)) {
      painter.setPen(Qt::NoPen);
      painter.setBrush(color_of(m.kind, m.properties, 1));
      painter.drawEllipse(*screen, 4, 4);
      painter.setPen(QColor(0xe8, 0xee, 0xf8));
      painter.drawText(*screen + QPointF(6, -6), QString::fromStdString(m.name + size_text(m)));
    }
  }
}

// 찍는 중인 점 (흰 점선 + 흰 네모, 레이어 체크와 상관없이 보인다)
void draw_draft_2d(QPainter& painter, const At2& at, const std::vector<QPointF>& draft) {
  if (draft.empty()) return;
  QPolygonF points;
  for (const auto& d : draft) points << at(d.x(), d.y());
  painter.setPen(QPen(QColor(255, 255, 255, 230), 1, Qt::DashLine));
  painter.drawPolyline(points);
  for (const auto& p : points) painter.fillRect(QRectF(p - QPointF(3, 3), QSizeF(6, 6)), Qt::white);
}

}  // namespace

struct MarkersPlugin::State {
  std::mutex mutex;
  std::map<std::string, msgs::MapMarkers> latest;  // of each App
  bool dirty = false;
  // the screen thread only
  std::map<std::string, msgs::MapMarkers> drawn;
  std::string reference;
  msgs::MapMarkers shown;  // those of the reference, in the list
};

MarkersPlugin::MarkersPlugin() : VizPlugin({"markers", "srf-map.common.map_markers_zones", "1.0", {"map_markers"}}) {}
MarkersPlugin::~MarkersPlugin() { shutdown(); }

void MarkersPlugin::initialize(VizHost& host) {
  host.add_lang(SRF_MAP_LANG);
  if (dock_ != nullptr) return;
  host_ = &host;
  state_ = std::make_shared<State>();
  if (auto* overlays = host.app_overlays()) overlays->add_column(AppOverlays::kMarkers);
  VizModel& model = host.model();
  model.node().subscribe<msgs::MapMarkers>(
      "map_markers",
      [state = state_](const msgs::MapMarkers& message) {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->latest[srf_engine::net::message_origin().name] = message;
        state->dirty = true;
      },
      srf_engine::QOS_LATCHED);

  dock_ = new QDockWidget(srf_viz::i18n::english("srf-map.common.map_markers_zones"), &host.window());
  dock_->setObjectName("markersDock");
  auto* panel = new QWidget(dock_);
  auto* box = new QVBoxLayout(panel);
  for (const auto& key : QSettings("srf", "viz").value("markers/hidden").toStringList()) hidden_.insert(key);
  all_ = new QCheckBox(panel);
  srf_viz::qt::say(all_, "srf-map.markers.show_or_hide_all", "toolTip");
  box->addWidget(all_);
  connect(all_, &QCheckBox::clicked, this, [this] {  // 일부만 켜져 있으면 모두 켠다 (web 과 같다)
    bool on = false;
    for (int i = 0; i < list_->count(); ++i) on = on || list_->item(i)->checkState() == Qt::Unchecked;
    const QSignalBlocker block(list_);
    for (int i = 0; i < list_->count(); ++i) list_->item(i)->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    hidden_changed();
  });
  list_ = new QListWidget(panel);
  list_->setMinimumHeight(120);
  box->addWidget(list_);
  connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
    select_row(row);
    host_->map_view().update();
    host_->scene().update();
  });
  connect(list_, &QListWidget::itemChanged, this, [this] { hidden_changed(); });

  auto* form = new QFormLayout();
  shape_ = new QComboBox(panel);
  for (const auto& [name, value] : {std::pair{srf_viz::i18n::tr_later("srf-map.markers.marker"), "marker"}, std::pair{srf_viz::i18n::tr_later("srf-map.markers.zone_polygon"), "polygon"}, std::pair{srf_viz::i18n::tr_later("srf-map.markers.zone_box"), "box"}, std::pair{srf_viz::i18n::tr_later("srf-map.markers.zone_sphere"), "sphere"}}) {
    shape_->addItem(QString(), value);
    srf_viz::qt::on_language(shape_, [this, name = name, index = shape_->count() - 1] { shape_->setItemText(index, QObject::tr(name)); });
  }
  name_ = new QLineEdit(panel);
  srf_viz::qt::say(name_, "srf-map.markers.same_name_changed_empty_automatic", "placeholderText");
  kind_ = new QLineEdit(panel);
  srf_viz::qt::say(kind_, "srf-map.markers.zone_keepout_speed_info_marker", "placeholderText");
  position_ = new QLineEdit(panel);
  srf_viz::qt::say(position_, "srf-map.markers.x_y_center_of_the", "placeholderText");
  points_ = new QLineEdit(panel);
  srf_viz::qt::say(points_, "srf-map.markers.points_of_the_polygon_x", "placeholderText");
  geometry_ = new QLineEdit(panel);
  srf_viz::qt::say(geometry_, "srf-map.markers.z_0_1_yaw_90", "placeholderText");
  props_ = new QLineEdit(panel);
  props_->setPlaceholderText("speed_limit=0.15; category=can");
  connect(shape_, &QComboBox::currentIndexChanged, this, [this] {  // 도구를 바꾸면 찍던 점을 버린다
    draft_.clear();
    host_->map_view().update();
    if (picking_) srf_viz::qt::say(status_, "srf-map.markers.click_the_map");
  });
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.markers.tool"), shape_);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.common.name"), name_);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.markers.kind"), kind_);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.markers.position"), position_);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.common.points"), points_);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.markers.height_size"), geometry_);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.markers.properties"), props_);
  box->addLayout(form);

  auto* buttons = new QHBoxLayout();
  auto* apply = srf_viz::qt::say(new QPushButton(panel), "srf-map.markers.create_change");
  auto* remove = srf_viz::qt::say(new QPushButton(panel), "srf-map.markers.delete_selected");
  auto* save = srf_viz::qt::say(new QPushButton(panel), "srf-map.markers.save_to_the_map");
  pick_ = srf_viz::qt::say(new QPushButton(panel), "srf-map.markers.pick_on_the_map");
  pick_->setCheckable(true);
  srf_viz::qt::say(pick_, "srf-map.markers.click_the_2d_map_or", "toolTip");
  box->addWidget(pick_);
  connect(pick_, &QPushButton::clicked, this, [this](bool on) {
    if (on) start_pick(); else stop_pick(QObject::tr("srf-map.markers.stopped_picking"));
  });
  buttons->addWidget(apply);
  buttons->addWidget(remove);
  buttons->addWidget(save);
  box->addLayout(buttons);
  connect(apply, &QPushButton::clicked, this, [this] { send_upsert(); });
  connect(remove, &QPushButton::clicked, this, [this] { remove_selected(); });
  connect(save, &QPushButton::clicked, this, [this] {
    srf_viz::qt::run_in_background(status_, [&node = host_->model().node()] {
      return node.call_service<msgs::String, msgs::Bool>("map_marker/save", msgs::String{""}).data;  // 빈 경로 = 지금 지도의 markers.yaml
    }, [this](std::optional<bool> ok, const std::string& error) {
      if (!ok) status_->setText(QObject::tr("srf-map.common.not_saved").arg(QString::fromStdString(error)));
      else srf_viz::qt::say(status_, *ok ? srf_viz::i18n::tr_later("srf-map.markers.saved_markers_yaml_of_the") : srf_viz::i18n::tr_later("srf-map.markers.not_saved_load_a_map"));
    });
  });
  status_ = new QLabel("", panel);
  status_->setWordWrap(true);
  box->addWidget(status_);

  srf_viz::qt::on_language(list_, [this] {  // 줄의 글과 툴팁: 다음 refresh 가 다시 만든다
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->dirty = true;
  });

  dock_->setWidget(panel);
  host.add_dock(dock_, Qt::RightDockWidgetArea);
  // 2D 지도 · 3D 장면에 그리기 (web map_zones · map_markers · 그리는 중 오버레이). 플러그인이 먼저 사라져도 안전하게 guard 로 본다.
  const QPointer<MarkersPlugin> guard(this);
  host.map_view().add_overlay([guard](QPainter& painter, const std::function<QPointF(double, double)>& at, double zoom) {
    if (!guard || guard->dock_ == nullptr) return;
    guard->each_drawn([&](const msgs::MapMarkers& data, const std::string& selected) {
      draw_zones_2d(painter, at, data, guard->hidden_, selected);
      draw_markers_2d(painter, at, zoom, data, guard->hidden_, selected);
    });
    draw_draft_2d(painter, at, guard->draft_);
  });
  host.scene().add_overlay([guard](QPainter& painter, const std::function<std::optional<QPointF>(double, double, double)>& at) {
    if (!guard || guard->dock_ == nullptr) return;
    guard->each_drawn([&](const msgs::MapMarkers& data, const std::string&) {
      draw_zones_3d(painter, at, data, guard->hidden_);
      draw_markers_3d(painter, at, data, guard->hidden_);
    });
  });

  timer_ = new QTimer(this);
  connect(timer_, &QTimer::timeout, this, &MarkersPlugin::refresh);
  timer_->start(300);
}

void MarkersPlugin::shutdown() {
  if (picking_) stop_pick("");
  if (timer_ != nullptr) timer_->stop();
  if (dock_ != nullptr) {
    dock_->deleteLater();
    dock_ = nullptr;
  }
}

// the markers of every App that is drawn, the reference last. selected: the name chosen in the list, of the reference only
void MarkersPlugin::each_drawn(const std::function<void(const msgs::MapMarkers& data, const std::string& selected)>& draw) const {
  const auto* overlays = host_->app_overlays();
  for (const auto& app : host_->model().drawn_apps()) {
    const auto found = state_->drawn.find(app);
    if (found == state_->drawn.end() || (overlays != nullptr && !overlays->draws(app, AppOverlays::kMarkers))) continue;
    draw(found->second, app == state_->reference ? selected_name().toStdString() : std::string());
  }
}

void MarkersPlugin::refresh() {
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    const std::string reference = host_->model().focus_robot();
    if (!state_->dirty && reference == state_->reference) return;
    state_->drawn = state_->latest;
    state_->reference = reference;
    state_->shown = state_->drawn[reference];
    state_->dirty = false;
  }
  const int keep = list_->currentRow();
  const QSignalBlocker block(list_);
  list_->clear();
  const auto line = [](const std::string& name, const std::string& kind, const std::string& what, bool persistent, const std::string& props) {
    return QString::fromStdString(what + " " + name + "  ·  " + kind + (persistent ? "" : std::string("  ") + srf_viz::tr("srf-map.common.temporary")) + (props.empty() ? "" : "  " + props));
  };
  const auto add = [this](const QString& text, const QString& key, const std::array<int, 3>& rgb) {
    auto* item = new QListWidgetItem(text, list_);
    item->setData(Qt::UserRole, key);
    item->setForeground(QColor(rgb[0], rgb[1], rgb[2]));
    item->setToolTip(QObject::tr("srf-map.markers.checked_shown_on_the_map"));
    item->setCheckState(hidden_.contains(key) ? Qt::Unchecked : Qt::Checked);
  };
  for (const auto& z : state_->shown.zones)
    add(line(z.name, z.kind, z.shape, z.persistent, properties_text(z.properties)), zone_key(z.name), item_color(z.kind, z.properties));
  for (const auto& m : state_->shown.markers)
    add(line(m.name, m.kind, "●", m.persistent, properties_text(m.properties)), marker_key(m.name), item_color(m.kind, m.properties));
  if (list_->count() == 0) srf_viz::qt::say(status_, "srf-map.markers.no_markers_or_zones");
  list_->setCurrentRow(keep < list_->count() ? keep : -1);
  hidden_changed();
}

// 줄 체크 → hidden_ (목록에 없는 다른 지도의 키는 그대로 둔다) → 저장 · 전체 체크 · 다시 그리기
void MarkersPlugin::hidden_changed() {
  int shown = 0;
  for (int i = 0; i < list_->count(); ++i) {
    const auto* item = list_->item(i);
    const QString key = item->data(Qt::UserRole).toString();
    if (item->checkState() == Qt::Checked) {
      hidden_.remove(key);
      ++shown;
    } else {
      hidden_.insert(key);
    }
  }
  QSettings("srf", "viz").setValue("markers/hidden", QStringList(hidden_.begin(), hidden_.end()));
  const int total = list_->count();
  all_->setCheckState(shown == total && total > 0 ? Qt::Checked : shown == 0 ? Qt::Unchecked : Qt::PartiallyChecked);
  all_->setText(QObject::tr("srf-map.markers.shown_on_the_map_all").arg(shown).arg(total));
  host_->map_view().update();
  host_->scene().update();
}

QString MarkersPlugin::selected_name() const {
  const auto* item = list_ != nullptr ? list_->currentItem() : nullptr;
  return item != nullptr ? item->data(Qt::UserRole).toString().mid(2) : QString();
}

// 지도 클릭으로 찍기: 2D 지도와 3D 바닥 둘 다에 한 번짜리 pick 을 건다. 먼저 온 쪽만 쓰고 (round), 찍을 때마다 다시 건다 (web 도구처럼 계속 찍는다).
void MarkersPlugin::start_pick() {
  picking_ = true;
  pick_->setChecked(true);
  const int round = ++pick_round_;
  const QPointer<MarkersPlugin> guard(this);
  const auto take = [guard, round](std::optional<QPointF> point) {
    if (!guard || round != guard->pick_round_) return;  // 다른 화면에서 이미 찍었거나 새로 건 pick 이 지난 것을 취소했다
    ++guard->pick_round_;
    if (!point) {
      guard->stop_pick(QObject::tr("srf-map.markers.stopped_picking"));  // Esc
      return;
    }
    guard->on_pick(*point);
  };
  host_->map_view().pick_point(take);
  host_->scene().pick_point(take);
  if (draft_.empty()) srf_viz::qt::say(status_, "srf-map.markers.click_the_map");
}

void MarkersPlugin::stop_pick(const QString& status) {
  picking_ = false;
  ++pick_round_;
  host_->map_view().pick_point(nullptr);
  host_->scene().pick_point(nullptr);
  draft_.clear();
  if (pick_ != nullptr) pick_->setChecked(false);
  if (status_ != nullptr && !status.isEmpty()) status_->setText(status);
  host_->map_view().update();
}

// web markers/MarkersPlugin.ts: 마커 = 바로 보냄, 다각형 = 점을 모음 ('만들기 / 고치기' 로 끝), 상자 = 두 모서리, 구 = 중심 → 반지름
void MarkersPlugin::on_pick(QPointF point) {
  const auto xy = [](double x, double y) { return QString("%1,%2").arg(x, 0, 'f', 3).arg(y, 0, 'f', 3); };
  const QString shape = shape_->currentData().toString();
  if (shape == "marker") {
    position_->setText(xy(point.x(), point.y()));
    send_upsert();
  } else if (shape == "polygon") {
    draft_.push_back(point);
    QString points;
    for (const auto& p : draft_) points += (points.isEmpty() ? "" : " ") + xy(p.x(), p.y());
    points_->setText(points);
    status_->setText(QObject::tr("srf-map.markers.points_finish_with_create_change").arg(draft_.size()));
  } else if (draft_.empty()) {
    draft_.push_back(point);
    srf_viz::qt::say(status_, shape == "box" ? srf_viz::i18n::tr_later("srf-map.markers.click_the_opposite_corner") : srf_viz::i18n::tr_later("srf-map.markers.click_the_edge_of_the"));
  } else {
    const QPointF a = draft_.front();
    draft_.clear();
    std::string geometry = geometry_->text().toStdString();
    if (shape == "box") {
      double height = 1.0;  // web 과 같다: size 의 셋째 값, 없으면 1 m
      for (const auto& [key, value] : parse_fields(geometry)) {
        if (key != "size") continue;
        const auto third = QString::fromStdString(value).section(',', 2, 2).toDouble();
        if (third > 0) height = third;
      }
      position_->setText(xy((a.x() + point.x()) / 2, (a.y() + point.y()) / 2));
      geometry = set_field(geometry, "size", QString("%1,%2,%3").arg(std::abs(point.x() - a.x()), 0, 'f', 3)
                                                 .arg(std::abs(point.y() - a.y()), 0, 'f', 3).arg(height).toStdString());
    } else {
      position_->setText(xy(a.x(), a.y()));
      geometry = set_field(geometry, "size", QString::number(std::hypot(point.x() - a.x(), point.y() - a.y()), 'f', 3).toStdString());
    }
    geometry_->setText(QString::fromStdString(geometry));
    send_upsert();
  }
  host_->map_view().update();
  if (picking_) start_pick();
}

void MarkersPlugin::select_row(int row) {
  const auto& zones = state_->shown.zones;
  const auto& markers = state_->shown.markers;
  if (row < 0 || row >= static_cast<int>(zones.size() + markers.size())) return;
  const auto xy = [](double x, double y) { return QString("%1,%2").arg(x, 0, 'f', 3).arg(y, 0, 'f', 3); };
  const auto fixed = [](double v, int n = 2) { return QString::number(v, 'f', n); };
  if (row < static_cast<int>(zones.size())) {
    const auto& z = zones[row];
    shape_->setCurrentIndex(std::max(0, shape_->findData(QString::fromStdString(z.shape))));  // path 는 목록에서 다각형 칸으로 둔다
    name_->setText(QString::fromStdString(z.name));
    kind_->setText(QString::fromStdString(z.kind));
    props_->setText(QString::fromStdString(properties_text(z.properties)));
    QString points;
    for (const auto& p : z.polygon) points += (points.isEmpty() ? "" : " ") + xy(p.x, p.y);
    points_->setText(points);
    position_->setText(z.shape == "polygon" || z.shape == "path" ? "" : xy(z.pose.position.x, z.pose.position.y));
    if (z.shape == "polygon" || z.shape == "path") {
      geometry_->setText(QString("min_z=%1; max_z=%2").arg(z.min_z).arg(z.max_z));
    } else {
      const double base = z.pose.position.z - (z.shape == "box" ? z.size.z / 2 : 0);
      geometry_->setText(QString("z=%1; size=%2,%3,%4").arg(fixed(base), fixed(z.size.x), fixed(z.size.y), fixed(z.size.z)));
    }
  } else {
    const auto& m = markers[row - zones.size()];
    shape_->setCurrentIndex(0);
    name_->setText(QString::fromStdString(m.name));
    kind_->setText(QString::fromStdString(m.kind));
    props_->setText(QString::fromStdString(properties_text(m.properties)));
    points_->clear();
    position_->setText(xy(m.pose.position.x, m.pose.position.y));
    geometry_->setText(QString("z=%1; yaw=%2").arg(fixed(m.pose.position.z)).arg(qRound(yaw_of(m.pose.orientation) * 180 / M_PI)));
  }
}

void MarkersPlugin::send_upsert() {
  std::set<std::string> used;
  for (const auto& m : state_->shown.markers) used.insert(m.name);
  for (const auto& z : state_->shown.zones) used.insert(z.name);
  MarkerForm form{shape_->currentData().toString().toStdString(), name_->text().toStdString(), kind_->text().toStdString(),
                  position_->text().toStdString(), points_->text().toStdString(), geometry_->text().toStdString(), props_->text().toStdString()};
  std::string error;
  const auto request = make_upsert(form, used, error);
  if (!request) {
    status_->setText(QObject::tr("srf-map.markers.wrong_input").arg(QString::fromStdString(error)));
    return;
  }
  srf_viz::qt::run_in_background(status_, [&node = host_->model().node(), request = *request] {
    return node.call_service<msgs::MapMarkers, msgs::Bool>("map_marker/upsert", request).data;
  }, [this, name = request->markers.empty() ? request->zones[0].name : request->markers[0].name, polygon = request->markers.empty() && form.shape == "polygon", draft = draft_](std::optional<bool> ok, const std::string& failure) {
    if (!ok) {
      status_->setText(QObject::tr("srf-map.common.failed").arg(QString::fromStdString(failure)));
      return;
    }
    status_->setText(*ok ? QObject::tr("srf-map.markers.set").arg(QString::fromStdString(name)) : QObject::tr("srf-map.markers.failed"));
    if (*ok && polygon && draft_ == draft) {  // 다각형 완료 — 찍던 점을 비운다 (그 사이 새로 찍었으면 둔다)
      draft_.clear();
      host_->map_view().update();
    }
  });
}

void MarkersPlugin::remove_selected() {
  const QString name = name_->text().trimmed();
  if (list_->currentRow() < 0 || name.isEmpty()) {
    srf_viz::qt::say(status_, "srf-map.markers.select_a_line_in_the");
    return;
  }
  if (QMessageBox::question(dock_, QObject::tr("srf-map.common.delete"), QObject::tr("srf-map.markers.delete").arg(name)) != QMessageBox::Yes) return;
  srf_viz::qt::run_in_background(status_, [&node = host_->model().node(), names = name.toStdString() + ","] {
    return node.call_service<msgs::String, msgs::Bool>("map_marker/remove", msgs::String{names}).data;
  }, [this, name](std::optional<bool> ok, const std::string& error) {
    if (!ok) status_->setText(QObject::tr("srf-map.common.not_deleted_2").arg(QString::fromStdString(error)));
    else status_->setText(*ok ? QObject::tr("srf-map.common.deleted").arg(name) : QObject::tr("srf-map.common.not_deleted"));
  });
}

}  // namespace srf_map::viz
