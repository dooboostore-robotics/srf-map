#include "map_surface_controls.hpp"

#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

#include <utility>

#include "app_surface_view.hpp"
#include "loaded_fill.hpp"
#include "node_fill.hpp"
#include "srf_engine/msgs.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/qt/fill_box.hpp"
#include "srf_viz/qt/point_style.hpp"
#include "srf_viz/qt/topic_picker.hpp"
#include "srf_viz/qt/translator.hpp"
#include "srf_viz/qt/viz_plugin.hpp"

namespace srf_map::viz {

using namespace srf_viz::qt;
using srf_viz::i18n::tr_later;

MapSurfaceControls::MapSurfaceControls(VizHost& host, Map3dTopics topics, QObject* parent) : QObject(parent), topics_(std::move(topics)), host_(host) {
  VizModel& model = host.model();
  auto* lines = new QWidget();  // of the topics
  auto* column = new QVBoxLayout(lines);
  column->setContentsMargins(0, 0, 0, 0);
  const auto pick = [&](const char* label, const char* type, const std::string& topic, const char* key) {
    auto* picker = new TopicPicker(model, {label, type, QString::fromStdString(topic), key}, lines);
    column->addWidget(picker);
    return picker;
  };
  points_ = pick(tr_later("srf-map.common.points"), "sensor_msgs/PointCloud2", topics_.points, "map.points");
  live_faces_ = pick(tr_later("srf-map.map_surface.faces"), "srf_msgs/Mesh", topics_.mesh, "map.mesh");
  loaded_faces_ = pick(tr_later("srf-map.map_surface.loaded_faces"), "srf_msgs/Mesh", srf_engine::MAP_MESH_LOADED_TOPIC_NAME, "map.mesh_loaded");
  splats_ = pick(tr_later("srf-map.map_surface.loaded_splats"), "sensor_msgs/PointCloud2", srf_engine::MAP_SPLATS_LOADED_TOPIC_NAME, "map.splats");
  style_ = new PointStyle("map_surface", {"Points", "Boxes", "Voxels", "Mesh", "Splats"});
  live_fill_ = new NodeFill(model, tr_later("srf-map.map_surface.fill_holes"), kFillHelp, [this] { return mesh_node(live_faces_->topic().toStdString()); }, [this] { return live_faces_->available() == true; }, this);
  splats_fill_ = new NodeFill(model, tr_later("srf-map.map_surface.fill_holes_of_the_splats"), kSplatsFillHelp, [node = topics_.splats_node] { return node; }, [] { return false; }, this);
  loaded_fill_ = new LoadedFill(this);
  live_status_ = status_label(kLiveStatusHelp);
  splats_status_ = status_label(kSplatsProgressHelp);

  auto* fold = new QToolButton();
  fold->setObjectName("mapSurfaceTopics");
  fold->setCheckable(true);
  fold->setAutoRaise(true);
  fold->setFocusPolicy(Qt::TabFocus);  // a click leaves the keys to the view
  fold->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  const auto show_topics = [fold, lines] {
    fold->setArrowType(fold->isChecked() ? Qt::DownArrow : Qt::RightArrow);
    lines->setVisible(fold->isChecked());
  };
  say(fold, "srf-map.map_surface.topics");
  lines->setFixedWidth(360);

  for (QWidget* widget : {static_cast<QWidget*>(say(new QLabel(), "srf-map.common.3d_map")), static_cast<QWidget*>(style_), static_cast<QWidget*>(live_fill_->box()), static_cast<QWidget*>(live_status_),
                          static_cast<QWidget*>(loaded_fill_->box()), static_cast<QWidget*>(splats_fill_->box()), static_cast<QWidget*>(splats_status_), static_cast<QWidget*>(fold), lines})
    place(widget);
  show_topics();  // in its place now: a widget without a parent would open as a window
  connect(fold, &QToolButton::toggled, lines, show_topics);
  connect(live_faces_, &TopicPicker::changed, this, [this] { live_fill_->forget(), live_fill_->restart(); });  // another node
}

MapSurfaceControls::~MapSurfaceControls() {
  for (const auto& widget : widgets_) delete widget;
}

void MapSurfaceControls::place(QWidget* widget) {
  widgets_.emplace_back(widget);
  host_.add_3d_control(widget);
}

QLabel* MapSurfaceControls::status_label(const char* help) {
  auto* label = say(new QLabel(), help, "toolTip");
  label->hide();
  return label;
}

void MapSurfaceControls::show(const std::string& app, const AppSurfaceView& view) {
  if (std::exchange(app_, app) != app) live_fill_->restart(), splats_fill_->restart();
  loaded_fill_->show(app, view);
  const auto tell = [&](QLabel* label, const char* what, const std::string& name) {
    const std::string text = view.surface().status(name);
    label->setVisible(!text.empty());
    label->setText(QObject::tr(what) + " " + QString::fromStdString(status_text(text)));
  };
  tell(live_status_, "srf-map.common.3d_map", mesh_node(live_faces_->topic().toStdString()) + kLiveStatus);
  tell(splats_status_, "srf-map.map_surface.splats", splats_status(topics_.splats_node));
}

void MapSurfaceControls::read_nodes() {
  live_fill_->read(), splats_fill_->read();
  for (auto* picker : {live_faces_, loaded_faces_})
    if (!picker->isVisible()) picker->refresh();  // folded they do not look themselves: is there anything that gives faces?
}

}  // namespace srf_map::viz
