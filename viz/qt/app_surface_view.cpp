#include "app_surface_view.hpp"

#include <QTimer>

#include <algorithm>
#include <utility>

#include "srf_engine/net/publish_target_scope.hpp"
#include "srf_viz/core/hole_fill.hpp"
#include "srf_viz/qt/background.hpp"
#include "srf_viz/qt/point_style.hpp"
#include "srf_viz/qt/viz_model.hpp"

namespace srf_map::viz {

using srf_viz::qt::run_in_background;
namespace msgs = srf_engine::msgs;

AppSurfaceView::AppSurfaceView(srf_viz::qt::VizModel& model, std::string app, std::shared_ptr<AppSurface> surface, const srf_viz::qt::PointStyle& style, QObject* parent)
    : QObject(parent), model_(model), app_(std::move(app)), surface_(std::move(surface)), style_(style), live_(style), loaded_(style) {
  for (auto* layer : {&live_, &loaded_}) connect(layer, &srf_viz::qt::PointCloudLayer::changed, this, &AppSurfaceView::changed);
}

void AppSurfaceView::update() {
  if (auto points = surface_->new_points()) {
    live_.set_points(std::move(points->live));
    loaded_.set_points(std::move(points->loaded));
  }
  if (surface_->changed()) emit changed();
}

void AppSurfaceView::ask_for_faces(const std::string& service) {
  if (asking_) return;
  const auto turn = surface_->wants_whole();
  if (!turn) return;
  asking_ = true;
  run_in_background(
      this,
      [&model = model_, surface = surface_, service, turn = *turn, to = app_.empty() ? srf_engine::net::AppFilter{} : srf_engine::net::app_named(app_)] {
        const srf_engine::net::detail::PublishTargetScope scope(to);
        surface->take_whole_faces(turn, model.node().call_service<msgs::Empty, msgs::srf_msgs::Mesh>(service, {}));
        return true;
      },
      [this](std::optional<bool> answered, const std::string&) {
        asking_ = false;
        if (!answered) QTimer::singleShot(5000, this, [this] { surface_->want_whole_again(); });  // the App may have no such node, or not yet
      });
}

void AppSurfaceView::fill_holes(double diameter) {
  const std::size_t revision = surface_->loaded_revision();
  if (std::exchange(revision_, revision) != revision || !quiet_.isValid()) quiet_.start();
  const std::string wanted = diameter > 0.0 && surface_->has_loaded_faces() ? std::to_string(revision) + " " + std::to_string(diameter) : "";
  if (wanted == filling_ || (!wanted.empty() && quiet_.elapsed() < 1000)) return;
  filling_ = wanted;
  holes_.reset();
  if (wanted.empty()) return surface_->forget_filled();
  run_in_background(
      this,
      [surface = surface_, diameter] {
        const auto [vertices, triangles] = surface->loaded_faces();
        return srf_viz::core::fill_holes(vertices, triangles, diameter);
      },
      [this, wanted, revision](std::optional<srf_viz::core::HolePatch> patch, const std::string&) {
        if (!patch || wanted != filling_) return;  // the diameter or the faces changed meanwhile
        holes_ = patch->holes;
        surface_->set_filled(revision, std::move(*patch));
      });
}

double AppSurfaceView::box_size() const { return std::max(live_.box_size(), loaded_.box_size()); }

bool AppSurfaceView::draw(Part part, const srf_viz::core::ScreenMatrix& screen, srf_viz::core::PointCanvas& canvas, double scale, bool moving) {
  const bool loaded = part == Part::loaded;
  if (style_.name() == "Mesh" && (loaded ? surface_->has_loaded_faces() : surface_->has_live_faces())) {
    if (loaded) surface_->draw_loaded_faces(screen, canvas);
    else surface_->draw_live_faces(screen, canvas);
    return false;
  }
  if (const auto splats = surface_->splats(); loaded && style_.name() == "Splats" && splats && splats->count() > 0) {
    splats->draw(screen, canvas, moving ? 2 : 1);  // 500 000 at 1280 x 800: 5 pictures a second, 10 at half the size (24 threads)
    return moving;
  }
  return (loaded ? loaded_ : live_).draw(screen, canvas, scale, moving);
}

}  // namespace srf_map::viz
