#pragma once

#include <QObject>

#include <QPointF>
#include <QSet>
#include <QString>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "srf_engine/msgs.hpp"
#include "srf_viz/qt/viz_plugin.hpp"

class QCheckBox;
class QComboBox;
class QPushButton;
class QDockWidget;
class QLabel;
class QLineEdit;
class QListWidget;
class QTimer;

namespace srf_map::viz {

// 지도 마커 · 구역 패널 (web markers.ts): map_markers 목록 · 선택 · 만들기/고치기 (map_marker/upsert) · 삭제 · 지도에 저장,
// 지도 · 3D 클릭으로 찍기, 2D 지도 · 3D 장면에 그리기, 줄마다 보이기 체크 (QSettings "srf"/"viz" markers/hidden, web localStorage 'srf.markers.hidden').
class MarkersPlugin final : public QObject, public srf_viz::qt::VizPlugin {
  Q_OBJECT

 public:
  MarkersPlugin();
  ~MarkersPlugin() override;
  void initialize(srf_viz::qt::VizHost& host) override;
  void shutdown() override;

 private:
  struct State;
  void refresh();
  void each_drawn(const std::function<void(const srf_engine::msgs::MapMarkers& data, const std::string& selected)>& draw) const;
  void send_upsert();
  void start_pick();
  void stop_pick(const QString& status);
  void on_pick(QPointF point);
  void hidden_changed();
  [[nodiscard]] QString selected_name() const;
  void remove_selected();
  void select_row(int row);

  srf_viz::qt::VizHost* host_ = nullptr;
  std::shared_ptr<State> state_;
  QDockWidget* dock_ = nullptr;
  QTimer* timer_ = nullptr;
  QListWidget* list_ = nullptr;
  QComboBox* shape_ = nullptr;
  QLineEdit *name_ = nullptr, *kind_ = nullptr, *position_ = nullptr, *points_ = nullptr, *geometry_ = nullptr, *props_ = nullptr;
  QLabel* status_ = nullptr;
  QCheckBox* all_ = nullptr;
  QPushButton* pick_ = nullptr;
  QSet<QString> hidden_;         // 지도에 안 그릴 것: 'z:<이름>' 구역 · 'm:<이름>' 마커
  std::vector<QPointF> draft_;   // 찍는 중인 점 (다각형 점들 · 상자 첫 모서리 · 구 중심)
  int pick_round_ = 0;           // 2D · 3D 두 화면에 같이 건 찍기 중 지금 것 (지난 것의 취소 알림은 무시)
  bool picking_ = false;
};

}  // namespace srf_map::viz
