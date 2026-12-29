#include "floor_map_box.hpp"

#include <QComboBox>
#include <QLabel>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include "srf_viz/qt/translator.hpp"

namespace srf_map::viz {

FloorMapBox::FloorMapBox(QWidget* parent) : QFrame(parent) {
  constexpr int kWidth = 264;
  setObjectName("sceneControls");
  setCursor(Qt::ArrowCursor);
  auto* lines = new QVBoxLayout(this);
  lines->setContentsMargins(8, 6, 8, 6);
  lines->setSpacing(4);
  auto* title = srf_viz::qt::say(new QLabel(this), "srf-map.map.floor_map_one_for_all");
  list_ = new QComboBox(this);
  list_->setObjectName("floorMap");
  list_->setFocusPolicy(Qt::TabFocus);  // a click leaves the keys to the view
  list_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  note_ = new QLabel(this);
  for (QLabel* label : {title, note_}) label->setWordWrap(true);
  for (QWidget* line : {static_cast<QWidget*>(title), static_cast<QWidget*>(list_), static_cast<QWidget*>(note_)}) {
    line->setFixedWidth(kWidth);
    lines->addWidget(line);
  }
  connect(list_, &QComboBox::activated, this, [this](int line) { emit chosen(choices_.at(static_cast<std::size_t>(line))); });
}

void FloorMapBox::show_choices(const std::vector<FloorMaps::Group>& groups, const FloorChoice& now) {
  const QString own = QObject::tr("srf-map.map.each_robots_own_map_drawn");
  QString shown = own;
  for (const auto& group : groups) {
    shown += "\n" + QString::fromStdString(group.title);
    for (const auto& option : group.options) shown += "\t" + QString::fromStdString(option.text + "/" + option.choice.app);
  }
  const QSignalBlocker quiet(list_);
  if (shown != shown_) {
    shown_ = shown;
    list_->clear();
    choices_.assign(1, FloorChoice{});
    list_->addItem(own);
    for (const auto& group : groups) {
      list_->addItem(QString::fromStdString(group.title));
      static_cast<QStandardItemModel*>(list_->model())->item(list_->count() - 1)->setEnabled(false);
      choices_.push_back({});
      for (const auto& option : group.options) {
        list_->addItem("    " + QString::fromStdString(option.text));
        choices_.push_back(option.choice);
      }
    }
  }
  int line = 0;
  for (std::size_t i = 1; now.kind != FloorChoice::Kind::own && i < choices_.size(); ++i)
    if (FloorMaps::same(choices_[i], now)) line = static_cast<int>(i);
  list_->setCurrentIndex(line);
}

void FloorMapBox::show_note(const QString& note, bool common) {
  note_->setStyleSheet(common ? "color: #7dffb2; font-size: 11px;" : "font-size: 11px;");
  note_->setText(note);
}

}  // namespace srf_map::viz
