#include "maps_plugin.hpp"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDockWidget>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QMainWindow>
#include <QStatusBar>
#include <QAbstractItemView>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <ctime>
#include <memory>
#include <utility>
#include <vector>

#include "call_for_targets.hpp"
#include "core/map_copy.hpp"
#include "core/map_merge.hpp"
#include "core/map_text.hpp"

#include "srf_engine/msgs.hpp"
#include "srf_map/codecs.hpp"
#include "srf_map/map_srv.hpp"
#include "srf_engine/net/publish_target_scope.hpp"
#include "srf_engine/qos.hpp"
#include "srf_engine/util/json.hpp"
#include "srf_viz/core/i18n.hpp"
#include "srf_viz/qt/background.hpp"
#include "srf_viz/qt/fill_box.hpp"
#include "srf_viz/qt/map_view.hpp"
#include "srf_viz/qt/viz_model.hpp"
#include "srf_viz/qt/viz_window.hpp"
#include "srf_viz/qt/translator.hpp"

namespace srf_map::viz {

using namespace srf_viz::qt;  // the viewer API (VizHost, VizModel, MapView2D, SceneView, key bindings)

namespace {
using srf_engine::net::detail::PublishTargetScope;

// 서비스 호출을 작업 스레드로 (원격 로봇이 늦게 답해도 화면이 안 멈춘다): 도는 동안 버튼을 막고 "처리 중", 끝나면 결과 글.
// 저장 · 삭제는 한 번만 보낸다 (web MapCommands.ts 와 같다): 오류면 했는지 모르므로 "답이 없다" 고 적는다.
// owner = 버튼 — 패널이 먼저 사라지면 결과는 버린다 (상태 글도 같은 패널에 있다).
template <class Work>
void call_in_background(QPushButton* button, QLabel* status, Work work) {
  button->setEnabled(false);
  srf_viz::qt::say(status, "srf-map.common.working");
  run_in_background(button, std::move(work), [button, status](std::optional<QString> text, const std::string& error) {
    button->setEnabled(true);
    status->setText(text ? *text : QObject::tr("srf-map.common.no_answer") + QString(" (%1)").arg(QString::fromStdString(error)));
  });
}

// 대상이 여럿일 때 save · delete · 복사는 ★ 에게만 — 창 상태 줄에 알린다 (웹 noteReferenceOnly)
void note_reference_only(VizHost& host, const char* what) {
  if (host.model().targets().size() < 2) return;
  host.window().statusBar()->showMessage(QObject::tr("srf-map.maps.only").arg(QObject::tr(what), QString::fromStdString(host.model().app_label(host.model().focus_robot()))), 4000);
}
}  // namespace

MapsPlugin::MapsPlugin() : VizPlugin({"maps", "srf-map.common.map", "1.0", {"map_list"}}) {}
MapsPlugin::~MapsPlugin() { shutdown(); }

void MapsPlugin::initialize(VizHost& host) {
  host.add_lang(SRF_MAP_LANG);
  if (active_) {
    return;
  }
  host_ = &host;
  register_codecs();  // map_catalog calls go to a robot over the peer network
  dock_ = new QDockWidget(srf_viz::i18n::english("srf-map.common.map"), &host.window());
  dock_->setObjectName("mapsDock");
  dock_->setProperty("srfRoute", "targets");  // 패널 머리 줄: load · unload · 채우기는 대상 모두
  dock_->setProperty("srfRouteNote", srf_viz::i18n::tr_later("srf-map.maps.save_delete_copy_only_to"));
  dock_->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
  dock_->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable |
                     QDockWidget::DockWidgetClosable);
  auto* panel = new QWidget(dock_);
  auto* grid = new QGridLayout(panel);
  grid->setContentsMargins(8, 8, 8, 8);
  grid->setHorizontalSpacing(6);
  grid->setVerticalSpacing(5);

  map_combo_ = new QComboBox(panel);
  map_combo_->addItem(QObject::tr("srf-map.maps.select_a_map"));
  map_combo_->setMinimumWidth(200);
  grid->addWidget(srf_viz::qt::say(new QLabel(panel), "srf-map.common.map"), 1, 0);
  grid->addWidget(map_combo_, 1, 1, 1, 2);
  auto* load = srf_viz::qt::say(new QPushButton(panel), "srf-map.maps.load");
  grid->addWidget(load, 1, 3);
  srf_viz::qt::say(map_combo_, "srf-map.maps.name_origin_id_origin_the", "toolTip");
  // 지도 칸 바로 아래: 다른 로봇의 지도를 이 로봇으로 복사해 온다 (로봇이 여럿일 때만 보인다)
  copy_button_ = srf_viz::qt::say(new QPushButton(panel), "srf-map.maps.copy_a_map_from_another");
  copy_button_->setVisible(false);
  grid->addWidget(copy_button_, 7, 0, 1, 4);
  connect(copy_button_, &QPushButton::clicked, this, &MapsPlugin::open_copy_dialog);
  merge_button_ = srf_viz::qt::say(new QPushButton(panel), "srf-map.merge.merge_maps");
  merge_button_->setEnabled(false);
  grid->addWidget(merge_button_, 8, 0, 1, 4);
  connect(merge_button_, &QPushButton::clicked, this, &MapsPlugin::open_merge_dialog);
  connect(load, &QPushButton::clicked, this, [this, load] {
    if (host_ == nullptr) {
      return;
    }
    auto* node = &host_->model().node();
    if (map_combo_->currentIndex() <= 0) {
      call_for_targets(host_->model(), load, status_label_, [node] {
        node->call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>("map_catalog/unload_map", srf_engine::msgs::Empty{});
        return QString("-");
      });
      return;
    }
    const QString name = map_combo_->currentData().toString();
    if (name.isEmpty()) {
      srf_viz::qt::say(status_label_, "srf-map.maps.choose_a_map_first");
      return;
    }
    call_for_targets(host_->model(), load, status_label_, [node, name] {
      const auto response = node->call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
          "map_catalog/load_map", srf_map::LoadMapRequest{name.toStdString()});
      return response.result != srf_map::LoadMapResponse::RESULT_SUCCESS ? QObject::tr("srf-map.maps.not_loaded").arg(name).arg(response.result)
                                                                        : QObject::tr("srf-map.maps.loading").arg(name);
    });
  });

  auto* save = srf_viz::qt::say(new QPushButton(panel), "srf-map.maps.save");
  grid->addWidget(save, 2, 1);
  connect(save, &QPushButton::clicked, this, [this, panel, save] {
    if (host_ == nullptr) {
      return;
    }
    // 이름은 누르면 묻는다 (web · 터미널과 같다)
    const std::string name = QInputDialog::getText(panel, QObject::tr("srf-map.maps.save"), QObject::tr("srf-map.maps.name_of_the_map"), QLineEdit::Normal,
                                                   QString::fromStdString(default_map_name(std::time(nullptr)))).trimmed().toStdString();
    if (name.empty() || host_ == nullptr) return;
    if (name.find_first_of("/\\") != std::string::npos) return void(srf_viz::qt::say(status_label_, "srf-map.maps.the_name_is_empty_or"));
    const std::string here = host_->model().focus_robot();
    std::string list;
    {
      std::lock_guard<std::mutex> lock(loaded_mutex_);
      if (const auto found = lists_by_robot_.find(here); found != lists_by_robot_.end()) list = found->second;
    }
    const auto maps = map_entries(list);
    if (std::any_of(maps.begin(), maps.end(), [&](const MapEntry& map) { return map.name == name; }) &&
        QMessageBox::question(panel, QObject::tr("srf-map.maps.save"), QObject::tr("srf-map.maps.is_already_there_overwrite_it").arg(QString::fromStdString(name))) != QMessageBox::Yes) {
      return;
    }
    if (host_ == nullptr || host_->model().focus_robot() != here) return;  // 묻는 사이 ★ 가 바뀌었다: 그 로봇의 지도는 묻지 않았다
    note_reference_only(*host_, srf_viz::i18n::tr_later("srf-map.maps.save"));
    call_in_background(save, status_label_, [node = &host_->model().node(), name] {
      srf_map::SaveMapRequest request;
      request.map_url = name;
      const auto response = node->call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>("map_catalog/save_map", request);
      return response.result ? QObject::tr("srf-map.maps.saved").arg(QString::fromStdString(name + (response.message.empty() ? "" : " — " + srf_viz::i18n::received(response.message))))
                             : QObject::tr("srf-map.common.not_saved").arg(QString::fromStdString(name));
    });
  });

  auto* unload = srf_viz::qt::say(new QPushButton(panel), "srf-map.maps.unload");
  auto* remove = srf_viz::qt::say(new QPushButton(panel), "srf-map.common.delete");
  grid->addWidget(unload, 2, 0);
  grid->addWidget(remove, 2, 2);
  connect(unload, &QPushButton::clicked, this, [this, unload] {
    if (host_ != nullptr) {
      call_for_targets(host_->model(), unload, status_label_, [node = &host_->model().node()] {
        node->call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>("map_catalog/unload_map", srf_engine::msgs::Empty{});
        return QObject::tr("srf-map.maps.unloading");
      });
    }
  });
  connect(remove, &QPushButton::clicked, this, [this, panel, remove] {
    if (host_ != nullptr) note_reference_only(*host_, srf_viz::i18n::tr_later("srf-map.common.delete"));
    if (host_ == nullptr) {
      return;
    }
    const QString name = map_combo_->currentData().toString();
    if (map_combo_->currentIndex() <= 0 || name.isEmpty()) {
      srf_viz::qt::say(status_label_, "srf-map.maps.choose_a_map_to_delete");
      return;
    }
    const std::string here = host_->model().focus_robot();
    if (QMessageBox::question(panel, QObject::tr("srf-map.maps.delete_map"),
                              QObject::tr("srf-map.maps.delete_the_map").arg(name)) != QMessageBox::Yes) {
      return;
    }
    if (host_ == nullptr || host_->model().focus_robot() != here) return;  // 묻는 사이 ★ 가 바뀌었다
    call_in_background(remove, status_label_, [node = &host_->model().node(), name] {
      const auto response = node->call_service<srf_map::DeleteMapRequest, srf_map::DeleteMapResponse>(
          "map_catalog/delete_map", srf_map::DeleteMapRequest{name.toStdString()});
      return response.result ? QObject::tr("srf-map.common.deleted").arg(name) : QObject::tr("srf-map.common.not_deleted_2").arg(QString::fromStdString(srf_viz::i18n::received(response.message)));
    });
  });
  status_label_ = new QLabel("", panel);
  status_label_->setWordWrap(true);
  status_label_->setMinimumHeight(30);
  grid->addWidget(status_label_, 4, 0, 1, 4);
  loaded_label_ = new QLabel(QObject::tr("srf-map.maps.loaded_map").arg("-"), panel);
  loaded_label_->setWordWrap(true);
  grid->addWidget(loaded_label_, 5, 0, 1, 4);
  map_label_ = new QLabel(QObject::tr("srf-map.maps.map").arg("-"), panel);
  map_label_->setWordWrap(true);
  grid->addWidget(map_label_, 6, 0, 1, 4);
  // web 과 같다: 올라온 지도 이름 + origin/id (처음 만든 지도 / 고칠 때마다 새로 — 같으면 같은 내용의 지도).
  // map_list ([{name, origin, id}]) 는 모든 로봇 것을 로봇 이름별로 (복사 창), 이름 · 화면 목록은 보는 로봇 것
  auto* model = &host.model();
  name_subscription_ = model->node().subscribe<srf_engine::msgs::String>(
      "map_name", [this, model](const srf_engine::msgs::String& message) {
        if (!model->from_focus()) return;
        std::lock_guard<std::mutex> lock(loaded_mutex_);
        loaded_name_ = message.data;
      }, srf_engine::QOS_LATCHED);
  model->reception().from_all("map_list");
  list_subscription_ = model->node().subscribe<srf_engine::msgs::String>(
      "map_list", [this](const srf_engine::msgs::String& message) {
        std::lock_guard<std::mutex> lock(loaded_mutex_);
        lists_by_robot_[srf_engine::net::message_origin().name] = message.data;
      }, srf_engine::QOS_LATCHED);

  // 저장할 때 채우기 (web 의 maps/SaveFill.ts 와 같다): 값의 주인은 노드, 시작 전이면 앱
  fill_ = new QWidget(panel);
  auto* fills = new QVBoxLayout(fill_);
  fills->setContentsMargins(0, 6, 0, 0);
  fill_title_ = new QLabel(fill_);
  fill_title_->setWordWrap(true);
  fill_3d_ = new FillBox(srf_viz::i18n::tr_later("srf-map.common.3d_faces"), kFill3dHelp, [this](std::string value) { set_fill("fill_holes_3d", value); }, fill_);
  auto* flat = new QWidget(fill_);
  auto* flat_row = new QHBoxLayout(flat);
  flat_row->setContentsMargins(0, 0, 0, 0);
  fill_2d_ = new QComboBox(flat);
  srf_viz::qt::say(fill_2d_, "srf-map.common.2d_map", "accessibleName");
  srf_viz::qt::say(flat, kFill2dHelp, "toolTip");
  flat_row->addWidget(srf_viz::qt::say(new QLabel(flat), "srf-map.common.2d_map"));
  flat_row->addWidget(fill_2d_, 1);
  connect(fill_2d_, &QComboBox::activated, this, [this] { set_fill("fill_holes_2d", fill_2d_->currentData().toString().toStdString()); });
  fills->addWidget(fill_title_);
  fills->addWidget(fill_3d_);
  fills->addWidget(flat);
  fill_->hide();
  grid->addWidget(fill_, 9, 0, 1, 4);
  config_reader_ = std::make_shared<SlamConfigReader>(model->node().context());

  grid->setRowStretch(10, 1);
  dock_->setWidget(panel);
  host.add_dock(dock_, Qt::RightDockWidgetArea);

  timer_ = new QTimer(this);
  connect(timer_, &QTimer::timeout, this, &MapsPlugin::refresh);
  timer_->start(300);
  active_ = true;
  refresh();
}

void MapsPlugin::shutdown() {
  if (!active_) {
    return;
  }
  active_ = false;
  name_subscription_.cancel();
  list_subscription_.cancel();
  if (timer_ != nullptr) {
    timer_->stop();
  }
  config_reader_.reset();
  if (dock_ != nullptr) {
    dock_->deleteLater();
    dock_ = nullptr;
  }
}

std::string MapsPlugin::map_status_text() const {
  if (host_ == nullptr) {
    return {};
  }
  if (const auto status = host_->model().map_status()) {
    return status->data;
  }
  return {};
}

void MapsPlugin::read_config() {
  if (config_reading_ || !config_reader_) return;
  config_reading_ = true;
  run_in_background(fill_, [reader = config_reader_, app = config_robot_, fresh = std::exchange(config_fresh_, false)] { return reader->read(app, fresh); },
                    [this, app = config_robot_](std::optional<SlamConfig> config, const std::string&) {
                      config_reading_ = false;
                      if (app == config_robot_) show_fill(config ? *config : SlamConfig{});
                    });
}

void MapsPlugin::show_fill(const SlamConfig& config) {
  fill_->setVisible(config.save.has_value());
  if (!config.save) return;
  save_node_ = config.save->node;
  fill_title_->setText("<b>" + QObject::tr("srf-map.common.filling_when_saving") + "</b>" + (!config.save->faces ? "<br>" + QObject::tr("srf-map.common.this_app_makes_no_3d") : config.started ? QString() : " · " + QObject::tr("srf-map.common.used_for_the_next_slam")));
  fill_3d_->setVisible(config.save->faces);
  fill_2d_->parentWidget()->setVisible(config.save->faces);
  srf_viz::core::FillChoice fill;
  fill.read(config.save->fill_3d, config.save->initial_3d);
  fill_3d_->render(fill);
  if (fill_2d_->view()->isVisible()) return;  // 고르는 중
  const QSignalBlocker blocker(fill_2d_);
  fill_2d_->clear();
  for (const auto& [value, label] : fill_2d_choices(*config.save)) fill_2d_->addItem(QString::fromStdString(label + (value == "surface" ? std::string(" · ") + srf_viz::tr("srf-map.common.only_faces_the_camera_saw") : "")), QString::fromStdString(value));
  fill_2d_->setCurrentIndex(fill_2d_->findData(QString::fromStdString(config.save->fill_2d)));
}

void MapsPlugin::set_fill(const std::string& name, const std::string& value) {
  auto filters = host_->model().target_filters();  // 대상 모두 (SLAM 시작과 같다)
  if (filters.empty()) filters.emplace_back();
  fill_->setEnabled(false);
  run_in_background(fill_, [context = &host_->model().node().context(), filters, node = save_node_, name, value] { return set_text_parameter(*context, filters, node, name, value); },
                    [this](std::optional<std::string> failure, const std::string& error) {
                      fill_->setEnabled(true);
                      const std::string why = failure ? *failure : error;
                      status_label_->setText(why.empty() ? QObject::tr("srf-map.maps.filling_for_saves_changed") : QObject::tr("srf-map.maps.filling_not_changed").arg(QString::fromStdString(why)));
                      fill_3d_->reset();  // 거절됐으면 칸을 노드의 값으로 되돌린다
                      config_fresh_ = true;
                      read_config();
                    });
}

void MapsPlugin::refresh() {
  if (host_ == nullptr || map_label_ == nullptr) {
    return;
  }
  const std::string robot = host_->model().focus_robot().empty() ? std::string() : host_->model().app_label(host_->model().focus_robot());
  if (robot != std::exchange(config_robot_, robot)) fill_3d_->reset(), config_ticks_ = 0;
  if (map_label_->isVisible() && config_ticks_++ % 7 == 0) read_config();  // 약 2 초마다, 보일 때만

  std::string name;
  {
    std::lock_guard<std::mutex> lock(loaded_mutex_);
    name = loaded_name_;
  }
  // web 과 같다: 목록 줄 = 이름 · origin/id (값은 이름)
  const auto list = host_->model().map_list();
  const auto maps = map_entries(list ? list->data : std::string());
  QStringList items{QObject::tr("srf-map.maps.select_a_map")}, names{""};
  for (const auto& map : maps) {
    items << QString::fromStdString(map.name + map_id_text(maps, map.name, false));
    names << QString::fromStdString(map.name);
  }
  bool same = map_combo_->count() == items.size();
  for (int index = 0; same && index < items.size(); ++index) {
    same = map_combo_->itemText(index) == items[index];
  }
  if (!same) {
    const QVariant chosen = map_combo_->currentData();
    const QSignalBlocker blocker(map_combo_);
    map_combo_->clear();
    for (int index = 0; index < items.size(); ++index) {
      map_combo_->addItem(items[index], names[index]);
    }
    const int index = map_combo_->findData(chosen);
    map_combo_->setCurrentIndex(index >= 0 ? index : 0);
  }
  copy_button_->setVisible(host_->model().robot_rows().size() > 1);  // 중계로 붙은 로봇도 원본이 될 수 있다
  const std::string here = host_->model().focus_robot();
  const bool can_merge = can_merge_maps(host_->model().node().context(), here.empty() ? srf_engine::net::AppFilter{} : srf_engine::net::app_named(here));
  merge_button_->setEnabled(can_merge);
  merge_button_->setToolTip(can_merge ? QString() : QObject::tr("srf-map.merge.no_node"));

  loaded_label_->setText(QObject::tr("srf-map.maps.loaded_map").arg(name.empty() ? QObject::tr("srf-map.maps.none") : QString::fromStdString(name + map_id_text(maps, name, true))));
  QString status = QString::fromStdString(map_status_text().empty() ? "-" : srf_viz::i18n::received(map_status_text()));
  if (const auto map_status = host_->model().map_status()) {
    const std::string text = map_status->data;
    if (text != last_map_status_) {
      last_map_status_ = text;
      if (text == "map unloaded" || text == "no map loaded" || text.rfind("deleted ", 0) == 0) {
        const QSignalBlocker blocker(map_combo_);
        map_combo_->setCurrentIndex(0);
      } else if (text.rfind("loaded ", 0) == 0 || text.rfind("saved ", 0) == 0) {
        QString loaded = QString::fromStdString(text.substr(text.find(' ') + 1));
        const int paren = loaded.indexOf(" (");
        if (paren > 0) {
          loaded = loaded.left(paren);
        }
        const int index = map_combo_->findData(loaded);
        if (index >= 0) {
          const QSignalBlocker blocker(map_combo_);
          map_combo_->setCurrentIndex(index);
        }
        if (text.rfind("loaded ", 0) == 0) {
          host_->map_view().fit_map();  // web 과 같다: load 직후 지도 전체가 보이게
          host_->map_view().set_follow(false);  // the whole map is to be seen, as in the web
        }
      }
    }
  }
  if (const auto map = host_->model().map()) {
    status += (" | " + QObject::tr("srf-map.maps.map_x")).arg(map->info.width).arg(map->info.height);
  } else {
    status += " | " + QObject::tr("srf-map.maps.map").arg("-");
  }
  if (const auto goal = host_->model().goal_status()) {
    status += (" | " + QObject::tr("srf-map.maps.goal")).arg(QString::fromStdString(goal->data));
  }
  map_label_->setText(QObject::tr("srf-map.maps.map").arg(status));  // 버튼 결과 글 (status_label_) 은 덮지 않는다
}

std::vector<std::string> MapsPlugin::copy_sources() {
  const auto robots = host_->model().robot_rows();  // 중계로 붙은 로봇도 원본이 될 수 있다
  const std::string here = host_->model().focus_robot();
  std::vector<std::string> out;
  std::lock_guard<std::mutex> lock(loaded_mutex_);
  for (const auto& robot : robots)
    if ((robot.online || robot.connected) && robot.name != here && lists_by_robot_.count(robot.name) != 0) out.push_back(robot.name);
  return out;
}

void MapsPlugin::open_merge_dialog() {
  if (host_ == nullptr) return;
  const std::string here = host_->model().focus_robot();
  std::string loaded;
  std::map<std::string, std::string> lists;
  {
    std::lock_guard<std::mutex> lock(loaded_mutex_);
    loaded = loaded_name_, lists = lists_by_robot_;
  }
  if (loaded.empty()) {
    srf_viz::qt::say(status_label_, "srf-map.merge.load_first");
    return;
  }
  auto* dialog = new QDialog(dock_);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(QObject::tr("srf-map.merge.title_2").arg(QString::fromStdString(here)));
  auto* form = new QFormLayout(dialog);
  auto* first = new QLabel(QObject::tr("srf-map.merge.choose_2").arg(QString::fromStdString(loaded)), dialog);
  first->setWordWrap(true);
  form->addRow(first);
  auto* list = new QListWidget(dialog);
  std::vector<MergeMap> picks;
  std::vector<std::string> mine;
  const auto add = [&](const std::string& app, const std::string& robot) {
    const auto maps = map_entries(lists[robot]);
    for (const auto& map : maps) {
      if (app.empty()) mine.push_back(map.name);
      if (app.empty() && map.name == loaded) continue;
      auto* item = new QListWidgetItem(QString::fromStdString((app.empty() ? "" : app + " · ") + map.name + map_id_text(maps, map.name, false)), list);
      item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
      item->setCheckState(Qt::Unchecked);
      picks.push_back({app, map.name});
    }
  };
  add("", here);
  for (const auto& robot : copy_sources()) add(robot, robot);
  form->addRow(list);
  auto* name_edit = new QLineEdit(QString::fromStdString(suggest_copy_name(loaded + "-merged", mine)), dialog);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.maps.save_as"), name_edit);
  auto* status = new QLabel(picks.empty() ? QObject::tr("srf-map.merge.no_other_map") : QString(), dialog);
  status->setWordWrap(true);
  form->addRow(status);
  auto* actions = new QHBoxLayout();
  auto* start = srf_viz::qt::say(new QPushButton(dialog), "srf-map.merge.merge");
  auto* cancel = srf_viz::qt::say(new QPushButton(dialog), "srf-map.common.cancel");
  actions->addWidget(start);
  actions->addWidget(cancel);
  form->addRow(actions);
  const auto stop = std::make_shared<std::atomic<bool>>(false);
  connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
  connect(dialog, &QDialog::finished, dialog, [stop] { *stop = true; });  // 도는 중에 닫으면 취소
  connect(start, &QPushButton::clicked, dialog, [=, this] {
    std::vector<MergeMap> maps{{"", loaded}};
    for (int i = 0; i < list->count(); ++i)
      if (list->item(i)->checkState() == Qt::Checked) maps.push_back(picks[static_cast<std::size_t>(i)]);
    const QString as = name_edit->text().trimmed();
    if (maps.size() < 2) return void(srf_viz::qt::say(status, "srf-map.merge.choose_one"));
    if (as.isEmpty() || as.contains('/') || as.contains('\\')) return void(srf_viz::qt::say(status, "srf-map.maps.the_name_is_empty_or"));
    if (std::find(mine.begin(), mine.end(), as.toStdString()) != mine.end()) return status->setText(QObject::tr("srf-map.merge.name_taken_2").arg(as));
    note_reference_only(*host_, srf_viz::i18n::tr_later("srf-map.merge.merge_maps"));
    start->setEnabled(false);
    srf_viz::qt::say(status, "srf-map.merge.merging");
    const QPointer<QLabel> said(status);
    run_in_background(dialog, [=, node = &host_->model().node(), as = as.toStdString()] {
      return QString::fromStdString(merge_maps(node->context(), here.empty() ? srf_engine::net::AppFilter{} : srf_engine::net::app_named(here), maps, mine, as, [said, stop](double progress, const std::string& stage) {
        const QString text = QString("%1 %2 % · %3").arg(QObject::tr("srf-map.merge.merging")).arg(std::lround(100.0 * progress)).arg(QString::fromStdString(stage));
        QMetaObject::invokeMethod(QCoreApplication::instance(), [said, text] { if (said) said->setText(text); }, Qt::QueuedConnection);
        return !*stop;
      }));
    }, [=, this](std::optional<QString> done, const std::string& error) {
      if (!done) {
        status->setText(QObject::tr("srf-map.merge.not_merged_2").arg(QString::fromStdString(error)));
        start->setEnabled(true);
        return;
      }
      if (map_combo_->findData(as) < 0) map_combo_->addItem(as, as);
      map_combo_->setCurrentIndex(map_combo_->findData(as));
      status->setText(*done);
      srf_viz::qt::say(cancel, "srf-map.merge.close");
      status_label_->setText(QObject::tr("srf-map.merge.merged_2").arg(as));
    });
  });
  dialog->open();
}

void MapsPlugin::open_copy_dialog() {
  if (host_ == nullptr) {
    return;
  }
  const std::string here = host_->model().focus_robot();
  std::vector<std::string> others;
  for (const auto& robot : host_->model().robots()) {
    if (robot != here) others.push_back(robot);
  }
  if (here.empty()) {
    srf_viz::qt::say(status_label_, "srf-map.maps.choose_the_robot_that_gets");
    return;
  }
  if (others.empty()) {
    srf_viz::qt::say(status_label_, "srf-map.maps.there_is_no_other_robot");
    return;
  }
  std::map<std::string, std::string> lists;
  {
    std::lock_guard<std::mutex> lock(loaded_mutex_);
    lists = lists_by_robot_;
  }
  std::vector<std::string> mine;
  for (const auto& map : map_entries(lists[here])) mine.push_back(map.name);

  auto* dialog = new QDialog(dock_);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(QObject::tr("srf-map.maps.copy_a_map_of_another").arg(QString::fromStdString(here)));
  auto* form = new QFormLayout(dialog);
  auto* robot_pick = new QComboBox(dialog);
  for (const auto& robot : others) robot_pick->addItem(QString::fromStdString(robot));
  auto* map_pick = new QComboBox(dialog);
  auto* name_edit = new QLineEdit(dialog);
  auto* status = new QLabel(dialog);
  status->setWordWrap(true);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.maps.robot"), robot_pick);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.common.map"), map_pick);
  form->addRow(srf_viz::qt::say(new QLabel(), "srf-map.maps.save_as"), name_edit);
  form->addRow(status);
  const auto edited = std::make_shared<bool>(false);  // 이름을 손으로 고쳤으면 더 제안하지 않는다
  connect(name_edit, &QLineEdit::textEdited, dialog, [edited] { *edited = true; });
  const auto suggest = [=] {
    if (!*edited) name_edit->setText(QString::fromStdString(suggest_copy_name(map_pick->currentData().toString().toStdString(), mine)));
  };
  const auto fill = [=] {
    const std::string robot = robot_pick->currentText().toStdString();
    const auto maps = map_entries(lists.count(robot) ? lists.at(robot) : std::string());
    map_pick->clear();
    for (const auto& map : maps) {
      map_pick->addItem(QString::fromStdString(map.name + map_id_text(maps, map.name, false)), QString::fromStdString(map.name));
    }
    status->setText(map_pick->count() ? QString() : QObject::tr("srf-map.maps.that_robot_has_no_maps"));
    suggest();
  };
  connect(robot_pick, &QComboBox::currentIndexChanged, dialog, fill);
  connect(map_pick, &QComboBox::currentIndexChanged, dialog, suggest);
  fill();

  auto* actions = new QHBoxLayout();
  auto* copy_use = srf_viz::qt::say(new QPushButton(dialog), "srf-map.maps.copy_and_use");
  auto* copy_only = srf_viz::qt::say(new QPushButton(dialog), "srf-map.maps.copy_only");
  auto* cancel = srf_viz::qt::say(new QPushButton(dialog), "srf-map.common.cancel");
  actions->addWidget(copy_use);
  actions->addWidget(copy_only);
  actions->addWidget(cancel);
  form->addRow(actions);
  connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
  const auto copy = [=, this](bool use) {
    const std::string from = robot_pick->currentText().toStdString();
    const std::string name = map_pick->currentData().toString().toStdString();
    const QString as = name_edit->text().trimmed();
    if (name.empty()) {
      srf_viz::qt::say(status, "srf-map.maps.choose_a_map_to_copy");
      return;
    }
    if (as.isEmpty() || as.contains('/') || as.contains('\\')) {
      srf_viz::qt::say(status, "srf-map.maps.the_name_is_empty_or");
      return;
    }
    if (std::find(mine.begin(), mine.end(), as.toStdString()) != mine.end() &&
        QMessageBox::question(dialog, QObject::tr("srf-map.maps.copy_the_map"), QObject::tr("srf-map.maps.is_already_there_overwrite_it").arg(as)) != QMessageBox::Yes) {
      return;
    }
    for (auto* button : {copy_use, copy_only, cancel}) button->setEnabled(false);
    srf_viz::qt::say(status, "srf-map.maps.copying_a_large_map_takes");
    // shortcut: 진행 중 창을 닫으면 복사는 끝까지 돌고 결과만 버린다, 취소가 필요하면 copy_map_files 에 멈춤 표시를 넘긴다
    run_in_background(dialog, [node = &host_->model().node(), from, here, name, as = as.toStdString(), use] {
      copy_map_files(node->context(), srf_engine::net::app_named(from), srf_engine::net::app_named(here), name, as);
      if (use) {
        const PublishTargetScope scope(srf_engine::net::app_named(here));
        const auto response = node->call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
            "map_catalog/load_map", srf_map::LoadMapRequest{as});
        if (response.result != srf_map::LoadMapResponse::RESULT_SUCCESS) {
          throw std::runtime_error(srf_viz::i18n::text("srf-map.maps.not_loaded_2", static_cast<int>(response.result)));
        }
      }
      return true;
    }, [=, this](std::optional<bool> done, const std::string& error) {
      if (!done) {
        status->setText(QObject::tr("srf-map.common.failed").arg(QString::fromStdString(error)));
        for (auto* button : {copy_use, copy_only, cancel}) button->setEnabled(true);
        return;
      }
      if (map_combo_->findData(as) < 0) map_combo_->addItem(as, as);  // 목록이 오기 전에도 골라 둔다
      map_combo_->setCurrentIndex(map_combo_->findData(as));
      status_label_->setText(QString("%1 · %2 → \"%3\": %4").arg(QString::fromStdString(from), QString::fromStdString(name), as,
                                                                use ? QObject::tr("srf-map.maps.copied_and_loaded") : QObject::tr("srf-map.maps.copied_press_load_to_use")));
      dialog->accept();
    });
  };
  connect(copy_use, &QPushButton::clicked, dialog, [copy] { copy(true); });
  connect(copy_only, &QPushButton::clicked, dialog, [copy] { copy(false); });
  dialog->open();
}

}  // namespace srf_map::viz
