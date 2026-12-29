#pragma once

#include <QObject>

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "srf_engine/msgs.hpp"
#include "srf_engine/topic/subscription.hpp"

#include "core/slam_config.hpp"
#include "srf_viz/qt/viz_plugin.hpp"

class QComboBox;
class QDockWidget;
class QLabel;
class QPushButton;
class QTimer;

namespace srf_viz::qt {
class FillBox;
}

namespace srf_map::viz {

// Map 플러그인 (web maps.ts 와 같다): 지도 고르기 · 불러오기 · 내려놓기 · 저장 · 삭제 · 다른 로봇에서 복사 · 저장할 때 채우기.
// SLAM 을 켜고 끄는 것은 srf-nav 의 "slam" 패널
class MapsPlugin final : public QObject, public srf_viz::qt::VizPlugin {
  Q_OBJECT

 public:
  MapsPlugin();
  ~MapsPlugin() override;

  void initialize(srf_viz::qt::VizHost& host) override;
  void shutdown() override;

 private:
  void refresh();
  void read_config();  // 채우기의 지금 값 (core/slam_config.hpp) 을 작업 스레드에서 읽는다
  void show_fill(const SlamConfig& config);
  void set_fill(const std::string& name, const std::string& value);
  std::vector<std::string> copy_sources();  // 지도 목록을 내는 다른 App
  void open_merge_dialog();  // web mergeMaps: 불러온 지도 + 고른 하나 이상 → 새 지도
  void open_copy_dialog();  // web importMap: 다른 로봇의 지도를 보는 로봇으로 복사 (map_catalog/get_map_file → put_map_file)
  [[nodiscard]] std::string map_status_text() const;

  srf_viz::qt::VizHost* host_ = nullptr;
  QDockWidget* dock_ = nullptr;
  QLabel* loaded_label_ = nullptr;  // 올라온 지도 (map_name) + origin/id (map_list)
  QComboBox* map_combo_ = nullptr;
  QLabel* status_label_ = nullptr;  // 버튼 (서비스) 결과만 — map_status 요약은 map_label_
  QLabel* map_label_ = nullptr;
  QPushButton* copy_button_ = nullptr;
  QPushButton* merge_button_ = nullptr;  // map_merge 액션이 없는 App 이면 못 누른다
  QTimer* timer_ = nullptr;
  srf_viz::qt::FillBox* fill_3d_ = nullptr;  // 저장할 때 채우기
  QComboBox* fill_2d_ = nullptr;
  QWidget* fill_ = nullptr;
  QLabel* fill_title_ = nullptr;
  std::shared_ptr<SlamConfigReader> config_reader_;
  std::string save_node_, config_robot_;
  int config_ticks_ = 0;
  bool config_reading_ = false, config_fresh_ = false;
  std::string last_map_status_;
  std::mutex loaded_mutex_;  // 구독 콜백 (다른 스레드) 과 화면이 같이 본다
  std::string loaded_name_;  // 보는 로봇 것
  std::map<std::string, std::string> lists_by_robot_;  // 로봇 이름 → map_list (복사 창이 쓴다)
  srf_engine::Subscription<srf_engine::msgs::String> name_subscription_, list_subscription_;
  bool active_ = false;
};

}  // namespace srf_map::viz
