#pragma once
#include <QLabel>
#include <QObject>
#include <QPushButton>
#include <QStringList>

#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "srf_engine/net/publish_target_scope.hpp"
#include "srf_engine/util/i18n/error.hpp"
#include "srf_viz/qt/background.hpp"
#include "srf_viz/qt/viz_model.hpp"
#include "srf_viz/qt/translator.hpp"

namespace srf_map::viz {

// 대상 모두에게 차례로 (SLAM 시작/정지 · 지도 load/unload — 웹 callServiceToTargets 와 같다). 글은 "이름: 결과" 를 줄마다
template <class Work>
void call_for_targets(srf_viz::qt::VizModel& model, QPushButton* button, QLabel* status, Work work) {
  button->setEnabled(false);
  srf_viz::qt::say(status, "srf-map.common.working");
  std::vector<std::pair<std::string, srf_engine::net::AppFilter>> targets;
  for (const auto& name : model.targets()) targets.emplace_back(model.app_label(name), srf_engine::net::app_named(name));
  if (targets.empty()) targets.emplace_back(std::string(), srf_engine::net::AppFilter{});
  srf_viz::qt::run_in_background(button, [targets, work = std::move(work)]() mutable {
    QStringList lines;
    for (const auto& [label, filter] : targets) {
      const srf_engine::net::detail::PublishTargetScope scope(filter);
      QString text;
      try {
        text = work();
      } catch (const std::exception& error) {
        text = QObject::tr("srf-map.common.failed").arg(QString::fromStdString(srf_engine::i18n::local_message(error)));
      }
      lines << (label.empty() ? text : QString::fromStdString(label) + ": " + text);
    }
    return lines.join("\n");
  }, [button, status](std::optional<QString> text, const std::string& error) {
    button->setEnabled(true);
    status->setText(text ? *text : QObject::tr("srf-map.common.failed").arg(QString::fromStdString(error)));
  });
}

}  // namespace srf_map::viz
