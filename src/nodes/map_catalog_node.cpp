#include "srf_map/nodes/map_catalog_node.hpp"

#include "srf_map/codecs.hpp"

#include "srf_map/nodes/map_marker_node.hpp"

#include "srf_map/map_srv.hpp"
#include "srf_map/splats_ply.hpp"
#include "srf_engine/msgs/rcl_interfaces.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <cmath>
#include <fstream>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <utility>

#include "srf_engine/cloud_io.hpp"
#include "srf_engine/qos.hpp"
#include "srf_engine/keyframe_cloud_io.hpp"
#include "srf_engine/math.hpp"
#include "srf_engine/util/base64.hpp"
#include "srf_engine/util/i18n/text.hpp"
#include "srf_engine/util/json.hpp"

namespace srf_map {

namespace {

// 지도마다 id 두 개 (폴더의 map.id: 첫 줄 origin, 둘째 줄 id).
//   origin = 처음 만들어질 때 한 번 정하고 안 바뀐다 (고쳐도 · 복사해도 · 갈라져도 같은 계보). id = 지도가 고쳐질 때마다 (저장 · 편집) 새로 쓴다.
//   복사하면 둘 다 따라간다: origin · id 가 같으면 같은 내용의 지도, origin 만 같으면 같은 지도에서 갈라진 것
std::string new_map_id() {
  static std::mutex mutex;
  static std::mt19937_64 random{std::random_device{}()};
  std::lock_guard<std::mutex> lock(mutex);
  char text[17];
  std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(random()));
  return text;
}
MapIds read_map_ids(const std::filesystem::path& dir) {
  std::ifstream in(dir / "map.id");
  MapIds ids;
  in >> ids.origin >> ids.id;
  if (ids.id.empty()) ids.id = ids.origin;  // 한 줄뿐인 파일 = 만들어진 그대로
  return ids;
}
bool write_map_ids(const std::filesystem::path& dir, const MapIds& ids) {
  std::ofstream out(dir / "map.id", std::ios::trunc);
  out << ids.origin << '\n' << ids.id << '\n';
  return static_cast<bool>(out);
}
// 지도가 고쳐졌다: id 만 새로 (origin 은 그대로, 없으면 이 id 가 origin)
void renew_map_id(const std::filesystem::path& dir) {
  MapIds ids = read_map_ids(dir);
  ids.id = new_map_id();
  if (ids.origin.empty()) ids.origin = ids.id;
  write_map_ids(dir, ids);
}

std::string timestamp_name() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  char buffer[64] = {};
  std::strftime(buffer, sizeof(buffer), "map_%Y%m%d_%H%M%S", &local);
  return buffer;
}

}  // namespace

MapCatalogNode::MapCatalogNode(srf_engine::Context& context, std::string name, std::map<std::string, srf_engine::ParamValue> parameters)
    : Node(context, std::move(name), std::move(parameters)) {
  register_codecs();  // so remote peers can send these goals / calls
  const auto positive = [](const double& value) { return value > 0.0; };
  maps_directory_ = declare_parameter<std::string>("maps_directory", std::string(""));
  map_frame_ = declare_parameter<std::string>("map_frame", std::string("map"));
  // 주기는 서비스로 바꾸면 타이머를 새 주기로 다시 만든다
  list_period_ = declare_parameter<double>("list_period", 1.0, positive, [this](const double& period) {
    list_timer_.cancel();
    list_timer_ = create_timer(period, [this] { refresh(); });
  });
  map_server_ = declare_parameter<std::string>("map_server", std::string("map_server"));
  map_saver_ = declare_parameter<std::string>("map_saver", std::string("map_saver"));
  map_list_topic_ = declare_parameter<std::string>("map_list_topic", std::string("map_list"));
  map_name_topic_ = declare_parameter<std::string>("map_name_topic", std::string("map_name"));
  map_status_topic_ = declare_parameter<std::string>("map_status_topic", std::string("map_status"));
  switch_topic(map_list_topic_.value(), {.parameter = "enable_map_list"});
  switch_topic(map_name_topic_.value(), {.parameter = "enable_map_name"});
  switch_topic(map_status_topic_.value(), {.parameter = "enable_map_status"});
  switch_topic("initialpose", {.warning = "a loaded map does not tell the localization where the robot starts"});
  cartographer_node_ =
      declare_parameter<std::string>("cartographer_node", std::string("cartographer_node"));
  map_marker_ = declare_parameter<std::string>("map_marker", std::string("map_marker"));
  start_marker_role_ = declare_parameter<std::string>("start_marker_role", std::string("start"));
  // 켤 때 한 번 정하는 값 (위치 구독·타이머가 있는지, 처음 띄울 지도) — 읽기 전용
  const srf_engine::msgs::rcl_interfaces::ParameterDescriptor read_only{.read_only = true};
  state_file_ = declare_parameter<std::string>("state_file", std::string(""), read_only);
  restore_ = declare_parameter<std::string>("restore", std::string("map_and_pose"), read_only, [](const std::string& v) {
    return v == "map_and_pose" || v == "map" || v == "off";
  });
  startup_map_ = declare_parameter<std::string>("startup_map", std::string(""), read_only);
  default_map_ = declare_parameter<std::string>("default_map", std::string(""), read_only);
  robot_base_frame_ = declare_parameter<std::string>("robot_base_frame", std::string("base_footprint"));
  pose_save_period_ = declare_parameter<double>("pose_save_period", 1.0, positive, [this](const double& period) {
    if (state_file_.value().empty()) return;  // 위치를 적지 않으면 타이머가 없다
    track_timer_.cancel();
    track_timer_ = create_timer(period, [this] { track_pose(); });
  });
  pose_save_distance_ = declare_parameter<double>("pose_save_distance", 0.05, positive);
  pose_save_angle_ = declare_parameter<double>("pose_save_angle", 3.0 * 3.14159265358979323846 / 180.0, positive);
  pose_settle_ = declare_parameter<double>("pose_settle", 5.0, [](const double& v) { return v >= 0.0; });

  create_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
      this->name() + "/load_map", [this](const srf_map::LoadMapRequest& request) { return on_load(request); });
  create_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>(
      this->name() + "/save_map", [this](const srf_map::SaveMapRequest& request) { return on_save(request); });
  create_service<srf_map::DeleteMapRequest, srf_map::DeleteMapResponse>(
      this->name() + "/delete_map", [this](const srf_map::DeleteMapRequest& request) { return on_delete(request); });
  create_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>(
      this->name() + "/unload_map", [this](const srf_engine::msgs::Empty& request) { return on_unload(request); });
  create_service<srf_engine::msgs::String, srf_engine::msgs::String>(
      this->name() + "/get_map_image", [this](const srf_engine::msgs::String& request) { return on_get_image(request); }, srf_engine::ServiceIntrospection::Metadata);
  create_service<srf_engine::msgs::String, srf_engine::msgs::String>(
      this->name() + "/put_map_image", [this](const srf_engine::msgs::String& request) { return on_put_image(request); }, srf_engine::ServiceIntrospection::Metadata);
  create_service<GetMapFileRequest, GetMapFileResponse>(
      this->name() + "/get_map_file", [this](const GetMapFileRequest& request) { return on_get_file(request); }, srf_engine::ServiceIntrospection::Metadata);
  create_service<PutMapFileRequest, PutMapFileResponse>(
      this->name() + "/put_map_file", [this](const PutMapFileRequest& request) { return on_put_file(request); }, srf_engine::ServiceIntrospection::Metadata);
  create_service<srf_engine::msgs::String, srf_engine::msgs::String>(
      this->name() + "/replace_map", [this](const srf_engine::msgs::String& request) { return on_replace(request); });
  create_service<srf_engine::msgs::String, srf_engine::msgs::Bool>(
      this->name() + "/set_slam_mode", [this](const srf_engine::msgs::String& request) { return on_set_slam_mode(request); });
  list_timer_ = create_timer(list_period_.value(), [this] { refresh(); });
  refresh();
  publish_status("ready");
  publish_map_name();
  if (!state_file_.value().empty()) {
    tf_buffer_ = std::make_unique<srf_tf::Buffer>();
    tf_listener_ = std::make_unique<srf_tf::TransformListener>(*tf_buffer_, *this);
    // 사람이 준 위치(화면 2D Pose)·내가 알린 위치를 바로 적는다
    initial_pose_subscription_ = subscribe<srf_engine::msgs::PoseWithCovarianceStamped>(
        "initialpose", [this](const srf_engine::msgs::PoseWithCovarianceStamped& message) {
          if (loaded_name().empty() || message.header.frame_id != map_frame_.value()) return;
          set_state_pose(message.pose.pose, "initialpose");
          settle_until_ = now() + pose_settle_.value();
        });
    track_timer_ = create_timer(pose_save_period_.value(), [this] { track_pose(); });
    // 켤 때: 다른 노드(map_server·cartographer)가 다 뜬 뒤 마지막 지도·위치로
    if (restore_.value() != "off") {
      restore_timer_ = create_timer(1.0, [this] {
        if (restore_started_.exchange(true)) return;  // 한 번만
        restore();
      });
    }
  }
  logger().info("MapCatalog: maps=%s state=%s restore=%s", directory().string().c_str(), state_file_.value().c_str(),
                restore_.value().c_str());
}

MapCatalogNode::~MapCatalogNode() {
  shutdown();  // 타이머·구독 콜백이 멤버를 만지기 전에 멈춘다
}

void MapCatalogNode::restore() {
  std::string name = startup_map_.value();
  std::optional<srf_engine::msgs::Pose> pose;
  srf_engine::Json saved;
  if (std::filesystem::exists(state_file_.value())) {
    try {
      std::ifstream file(state_file_.value());
      std::stringstream text;
      text << file.rdbuf();
      saved = srf_engine::Json::parse(text.str()).value_or(srf_engine::Json());
    } catch (const std::exception& error) {
      logger().warn("cannot read the state of the maps: %s", error.what());
    }
  }
  if (name.empty()) name = saved["map"].as_string();
  if (!name.empty() && !std::filesystem::exists(directory() / name / "map.yaml")) {
    logger().warn("the last map '%s' is not there, using default_map", name.c_str());
    name.clear();
  }
  if (name.empty()) name = default_map_.value();
  if (name.empty()) {
    logger().info("no map to load (no state of the maps, no default_map)");
    return;
  }
  // 위치는 같은 지도에서 적은 것만 (다른 지도의 좌표는 뜻이 없다)
  if (restore_.value() == "map_and_pose" && saved["map"].as_string() == name && saved["pose"].is_object()) {
    srf_engine::msgs::Pose p;
    p.position = {saved["pose"]["x"].as_double(), saved["pose"]["y"].as_double(), 0.0};
    p.orientation = srf_engine::math::from_yaw(saved["pose"]["yaw"].as_double());
    pose = p;
  }
  logger().info("starting with the last map: %s (%s)", name.c_str(), pose ? "the last position" : "the start marker");
  (void)load_map(name, pose);
}

std::optional<srf_engine::msgs::Pose> MapCatalogNode::current_pose() const {
  if (!tf_buffer_) return std::nullopt;
  try {
    const auto t = tf_buffer_->lookup_transform(map_frame_.value(), robot_base_frame_.value());
    srf_engine::msgs::Pose pose;
    pose.position = {t.transform.translation.x, t.transform.translation.y, 0.0};
    pose.orientation = t.transform.rotation;
    return pose;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

void MapCatalogNode::track_pose() {
  if (loaded_name().empty() || !tf_buffer_ || now() < settle_until_) return;
  const auto current = current_pose();
  if (!current) return;
  const srf_engine::msgs::Pose pose = *current;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (state_pose_) {
      const double moved = std::hypot(pose.position.x - state_pose_->position.x, pose.position.y - state_pose_->position.y);
      const double turned = std::abs(std::remainder(srf_engine::math::yaw_of(pose.orientation) - srf_engine::math::yaw_of(state_pose_->orientation), 2.0 * 3.14159265358979323846));
      if (moved < pose_save_distance_.value() && turned < pose_save_angle_.value()) return;
    }
  }
  set_state_pose(pose, "tracked");
}

void MapCatalogNode::set_state_map(const std::string& name) {
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (state_map_ != name) state_pose_.reset();  // 다른 지도의 위치는 버린다
    state_map_ = name;
  }
  save_state();
}

void MapCatalogNode::set_state_pose(const srf_engine::msgs::Pose& pose, const std::string& source) {
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    state_pose_ = pose;
    state_pose_source_ = source;
  }
  save_state();
}

void MapCatalogNode::save_state() {
  if (state_file_.value().empty()) return;
  srf_engine::Json state = srf_engine::Json::object();
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    state["map"] = state_map_;
    if (state_pose_) {
      state["pose"]["x"] = state_pose_->position.x;
      state["pose"]["y"] = state_pose_->position.y;
      state["pose"]["yaw"] = srf_engine::math::yaw_of(state_pose_->orientation);
      state["pose"]["frame"] = map_frame_.value();
      state["pose_source"] = state_pose_source_;
    } else {
      state["pose"] = srf_engine::Json();
    }
  }
  const std::time_t wall = std::time(nullptr);
  std::tm local{};
  localtime_r(&wall, &local);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);
  state["updated"] = stamp;
  const std::filesystem::path path(state_file_.value());
  std::error_code ec;
  if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
  const auto temp = path.string() + ".tmp";
  {
    std::ofstream file(temp);
    file << state.dump() << "\n";
  }
  std::filesystem::rename(temp, path, ec);  // 쓰다가 꺼져도 앞 파일이 남는다
  if (ec) logger().warn("the state of the maps was not saved %s: %s", path.string().c_str(), ec.message().c_str());
}

// 지도 마커를 지도와 같이 불러오기·저장·비우기. map_marker 노드가 없으면 한 번만 알리고 넘어간다.
void MapCatalogNode::sync_markers(const std::string& action, const std::string& name) {
  const std::string node = map_marker_.value();
  if (node.empty()) {
    return;
  }
  try {
    if (action == "clear") {
      call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>(node + "/clear", srf_engine::msgs::Empty{});
      return;
    }
    const std::string path = (directory() / name / "markers.yaml").string();
    const auto result = call_service<srf_engine::msgs::String, srf_engine::msgs::Bool>(node + "/" + action, srf_engine::msgs::String{path});
    if (!result.data) {
      logger().warn("map markers, %s failed: %s", action.c_str(), path.c_str());
    }
  } catch (const std::exception& error) {
    if (!marker_warned_) {
      marker_warned_ = true;
      logger().warn("cannot reach the map markers (is there no node %s?): %s", node.c_str(), error.what());
    }
  }
}

// 지도 폴더 markers.yaml 에 role=start 마커가 있으면 그 자리를 initialpose 로 (2D Pose Estimate 와 같다).
// 막 지도를 바꾼 직후에는 odom TF 가 늦을 수 있어 0.5초마다 몇 번 다시 보낸다 (같은 자리라 반복해도 무해).
void MapCatalogNode::announce_start(const std::string& name, const std::optional<srf_engine::msgs::Pose>& restored) {
  const auto send = [this](srf_engine::msgs::PoseWithCovarianceStamped initial) {
    initial_pose_sends_.store(0);
    // 호출마다 세대 번호를 붙인다: 옛 타이머 (옛 자세를 들고 있다) 가 안 죽고 남아 같은 횟수 카운터를 쓰면 새 자세와 번갈아 보낸다
    const int generation = initial_pose_generation_.fetch_add(1) + 1;
    initial_pose_timer_.cancel();  // Timer 는 손잡이다: 덮어쓰기만 하면 옛 타이머가 지도를 불러올 때마다 하나씩 남아 2 Hz 로 돈다
    initial_pose_timer_ = create_timer(0.5, [this, initial, generation] {
      if (generation != initial_pose_generation_.load()) return;  // 더 새 자세가 있다
      if (initial_pose_sends_.load() >= 6) return;  // 한 번만 6회 (자기 Timer 취소는 move-assign과 경쟁)
      srf_engine::msgs::PoseWithCovarianceStamped message = initial;
      message.header.stamp = now();
      publish("initialpose", message);
      initial_pose_sends_.fetch_add(1);
    });
  };
  if (restored) {  // 꺼지기 전 마지막 위치 — 꺼진 동안 밀렸을 수 있어 출발 마커보다 넓게 (σ 10 cm · 5°)
    srf_engine::msgs::PoseWithCovarianceStamped initial;
    initial.header.frame_id = map_frame_.value();
    initial.pose.pose = *restored;
    initial.pose.covariance[0] = initial.pose.covariance[7] = 0.10 * 0.10;
    initial.pose.covariance[35] = (5.0 * 3.14159265358979323846 / 180.0) * (5.0 * 3.14159265358979323846 / 180.0);
    logger().info("the last position (%.2f, %.2f) goes to initialpose", restored->position.x, restored->position.y);
    send(initial);
    return;
  }
  const std::string role = start_marker_role_.value();
  const auto path = directory() / name / "markers.yaml";
  if (role.empty() || !std::filesystem::exists(path)) return;
  std::optional<srf_engine::msgs::MapMarker> start;
  try {
    for (const auto& marker : srf_map::load_markers(path.string()).markers) {
      if (srf_map::marker_property(marker.properties, "role") == role) start = marker;
    }
  } catch (const std::exception& error) {
    logger().warn("cannot read the start marker: %s", error.what());
    return;
  }
  if (!start) return;
  srf_engine::msgs::PoseWithCovarianceStamped initial;
  initial.header.frame_id = start->frame_id.empty() ? map_frame_.value() : start->frame_id;
  initial.pose.pose = start->pose;
  // 지도에 적어 둔 출발 위치는 정확하다: σ 5 cm · 3° (CartographerNode 가 이 범위 안에서만 맞춘다 — 0 이면 넓게 찾는다)
  initial.pose.covariance[0] = initial.pose.covariance[7] = 0.05 * 0.05;
  initial.pose.covariance[35] = (3.0 * 3.14159265358979323846 / 180.0) * (3.0 * 3.14159265358979323846 / 180.0);
  logger().info("the start '%s' (%.2f, %.2f) goes to initialpose", start->name.c_str(), start->pose.position.x,
                start->pose.position.y);
  send(initial);
}

std::filesystem::path MapCatalogNode::directory() const {
  const std::string value = maps_directory_.value();
  return value.empty() ? std::filesystem::current_path() : std::filesystem::path(value);
}

std::filesystem::path MapCatalogNode::map_path(const std::string& name) const {
  return directory() / name / "map";
}

bool MapCatalogNode::safe_name(const std::string& name) {
  return !name.empty() && name != "." && name != ".." && name.find('/') == std::string::npos &&
         name.find('\\') == std::string::npos &&
         std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 0x20; });  // NUL 뒤는 파일 시스템이 못 본다: ".." + NUL 은 ".." 이 된다
}

std::string MapCatalogNode::loaded_name() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return loaded_name_;
}

std::vector<std::string> MapCatalogNode::names() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return names_;
}

std::string MapCatalogNode::status() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return status_;
}

void MapCatalogNode::refresh() {
  std::vector<std::string> found;
  std::map<std::string, MapIds> ids;
  std::map<std::string, srf_engine::PlyFaces> meshes;
  std::map<std::string, std::size_t> splats;
  std::error_code error;
  const auto base = directory();
  if (std::filesystem::exists(base, error)) {
    for (const auto& entry : std::filesystem::directory_iterator(base, error)) {
      if (error) {
        break;
      }
      if (!entry.is_directory(error)) {
        continue;
      }
      std::error_code exists_error;
      if (std::filesystem::exists(entry.path() / "map.yaml", exists_error)) {
        found.push_back(entry.path().filename().string());
        MapIds map_ids = read_map_ids(entry.path());
        if (map_ids.id.empty()) {  // 옛 지도: 처음 보는 순간 정한다 (origin = id). 쓰기 못 하는 폴더면 id 없이 둔다
          map_ids.origin = map_ids.id = new_map_id();
          if (!write_map_ids(entry.path(), map_ids)) map_ids = {};
        }
        ids[entry.path().filename().string()] = map_ids;
        if (auto faces = srf_engine::read_ply_faces((entry.path() / "surface.ply").string()); faces.count > 0) meshes[entry.path().filename().string()] = std::move(faces);
        if (const auto header = read_splats_header((entry.path() / SPLATS_FILE_NAME).string())) splats[entry.path().filename().string()] = header->count;
      }
    }
  }
  std::sort(found.begin(), found.end());
  bool changed = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (found != names_ || ids != ids_ || meshes != meshes_ || splats != splats_) {  // 면은 저장한 뒤에 더해진다 (cartographer 가 뒤에서 만든다)
      names_ = found;
      ids_ = ids;
      meshes_ = meshes;
      splats_ = splats;
      changed = true;
    }
  }
  if (changed) {
    publish_list();
  }
}

void MapCatalogNode::publish_list() {
  srf_engine::Json list = srf_engine::Json::array();  // [{name, origin, id, mesh, filled, fill_holes, splats}, ...] 이름순 (names_ 가 정렬돼 있다)
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& name : names_) {
      const auto found = ids_.find(name);
      srf_engine::Json one = srf_engine::Json::object();
      one["name"] = name;
      one["origin"] = found == ids_.end() ? std::string() : found->second.origin;
      one["id"] = found == ids_.end() ? std::string() : found->second.id;
      const auto mesh = meshes_.find(name);
      one["mesh"] = mesh != meshes_.end();
      if (mesh != meshes_.end()) one["filled"] = mesh->second.filled, one["fill_holes"] = mesh->second.fill;
      const auto splats = splats_.find(name);
      one["splats"] = static_cast<std::int64_t>(splats == splats_.end() ? 0 : splats->second);
      list.push(std::move(one));
    }
  }
  publish(map_list_topic_.value(), srf_engine::msgs::String{list.dump()}, srf_engine::QOS_LATCHED);
}

void MapCatalogNode::publish_map_name() {
  publish(map_name_topic_.value(), srf_engine::msgs::String{loaded_name()}, srf_engine::QOS_LATCHED);
}

void MapCatalogNode::publish_status(const std::string& text) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    status_ = text;
  }
  publish(map_status_topic_.value(), srf_engine::msgs::String{text}, srf_engine::QOS_LATCHED);
}

bool MapCatalogNode::set_slam_mode(const std::string& mode) {
  srf_engine::msgs::rcl_interfaces::SetParametersRequest request;
  srf_engine::msgs::rcl_interfaces::Parameter parameter;
  parameter.name = "mode";
  parameter.value.type =
      static_cast<std::uint8_t>(srf_engine::msgs::rcl_interfaces::ParameterType::String);
  parameter.value.string_value = mode;
  request.parameters.push_back(std::move(parameter));
  try {
    const auto response = call_service<srf_engine::msgs::rcl_interfaces::SetParametersRequest,
                                       srf_engine::msgs::rcl_interfaces::SetParametersResponse>(
        cartographer_node_.value() + "/set_parameters", request);
    if (!response.results.empty() && !response.results.front().successful) {
      logger().warn("Cartographer mode=%s failed: %s", mode.c_str(),
                    response.results.front().reason.c_str());
      return false;
    }
    return true;
  } catch (const std::exception& error) {
    logger().warn("Cartographer mode=%s failed: %s", mode.c_str(), error.what());
    return false;
  }
}

std::string MapCatalogNode::slam_mode() {
  namespace rcl = srf_engine::msgs::rcl_interfaces;
  try {
    const auto response = call_service<rcl::GetParametersRequest, rcl::GetParametersResponse>(cartographer_node_.value() + "/get_parameters", {{"mode"}});
    return response.values.empty() ? std::string() : response.values.front().string_value;
  } catch (const std::exception&) {
    return {};
  }
}

// SLAM 노드가 지도와 같이 두는 것 (cartographer: 영상 랜드마크) 을 지도 폴더에 저장 · 불러오기. 그 서비스가 없는 SLAM 이면 조용히 넘어간다.
void MapCatalogNode::sync_slam_state(const std::string& action, const std::string& name) {
  try {
    const std::string path = (directory() / name / "slam_state.bin").string();
    (void)call_service<srf_engine::msgs::String, srf_engine::msgs::Bool>(cartographer_node_.value() + "/" + action, srf_engine::msgs::String{path});
  } catch (const std::exception&) {
  }
}

srf_map::LoadMapResponse MapCatalogNode::on_load(const srf_map::LoadMapRequest& request) {
  std::string name = request.map_url;
  const std::string suffix = "/map.yaml";
  if (name.size() > suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
    name = name.substr(0, name.size() - suffix.size());
  }
  // 지금 불러와 있는 지도를 다시 불러오는 것 (예: 탐사로 만들어 저장한 지도를 바로 localization 으로): 좌표계가 그대로라 추적해 둔
  // 로봇의 마지막 자세가 그 지도의 자세다. 지도에 적힌 출발 마커 (옛 지도에서 복사된 좌표일 수 있다) 대신 이 자세로 시작한다.
  std::optional<srf_engine::msgs::Pose> current;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool same_map = !loaded_name_.empty() && loaded_name_ == name;
    std::lock_guard<std::mutex> state_lock(state_mutex_);
    if (same_map && state_map_ == name && state_pose_) current = state_pose_;
  }
  return load_map(name, current);
}

srf_map::LoadMapResponse MapCatalogNode::load_map(const std::string& name, const std::optional<srf_engine::msgs::Pose>& restored) {
  srf_map::LoadMapResponse response;
  if (!safe_name(name)) {
    publish_status("invalid map name: " + name);
    response.result = srf_map::LoadMapResponse::RESULT_INVALID_MAP_DATA;
    return response;
  }
  const std::filesystem::path yaml = directory() / name / "map.yaml";
  if (!std::filesystem::exists(yaml)) {
    publish_status("map not found: " + name);
    response.result = srf_map::LoadMapResponse::RESULT_MAP_DOES_NOT_EXIST;
    return response;
  }
  // 지도를 만드는 중이면 먼저 쉬게 한다: 불러온 지도가 나간 뒤에 만들던 지도를 한 번 더 내면 costmap 에 그것이 남는다 (위치 잡기는 지도를 다시 내지 않는다)
  const bool mapping = slam_mode() == "mapping";
  if (mapping) set_slam_mode("idle");
  try {
    srf_map::LoadMapRequest load;
    load.map_url = name + "/map.yaml";
    response = call_service<srf_map::LoadMapRequest, srf_map::LoadMapResponse>(
        map_server_.value() + "/load_map", load);
    if (response.result != srf_map::LoadMapResponse::RESULT_SUCCESS) {
      if (mapping) set_slam_mode("mapping");
      publish_status("load failed: " + name + " (" + std::to_string(response.result) + ")");
      return response;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      loaded_name_ = name;
    }
    set_slam_mode("localization");
    sync_slam_state("load_state", name);
    sync_markers("load", name);
    set_state_map(name);
    if (restored) set_state_pose(*restored, "restored");
    settle_until_ = now() + pose_settle_.value();
    announce_start(name, restored);
    publish_map_name();
    publish_status("loaded " + name);
    refresh();
  } catch (const std::exception& error) {
    if (mapping && slam_mode() == "idle") set_slam_mode("mapping");
    response.result = srf_map::LoadMapResponse::RESULT_UNDEFINED_FAILURE;
    publish_status("load failed: " + std::string(error.what()));
  }
  return response;
}

srf_map::SaveMapResponse MapCatalogNode::on_save(const srf_map::SaveMapRequest& request) {
  srf_map::SaveMapResponse response;
  std::string name = request.map_url;
  const std::string suffix = "/map";
  if (name.size() > suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
    name = name.substr(0, name.size() - suffix.size());
  }
  if (name.empty()) {
    name = timestamp_name();
  }
  if (!safe_name(name)) {
    publish_status("invalid map name: " + name);
    return response;
  }
  try {
    srf_map::SaveMapRequest save = request;
    save.map_url = name + "/map";
    response = call_service<srf_map::SaveMapRequest, srf_map::SaveMapResponse>(
        map_saver_.value() + "/save_map", save);
    if (!response.result) {
      publish_status("save failed: " + name);
      return response;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      loaded_name_ = name;
    }
    sync_markers("save", name);
    sync_slam_state("write_state", name);
    set_state_map(name);  // 만든 지도 = 지금 지도 (같은 좌표계라 위치도 이어 적는다)
    // 탐사(mapping) 중에는 지도 이름이 없어 track_pose 가 자세를 적지 않았다: 저장하는 지금 자세를 바로 읽어 적는다.
    // (이 지도를 곧바로 불러오면 출발 마커 대신 이 자세로 시작한다)
    if (const auto pose = current_pose()) set_state_pose(*pose, "saved");
    renew_map_id(directory() / name);  // 저장 = 지도가 새로 쓰였다 → 새 id (origin 은 그대로, 새 지도면 origin = id)
    publish_map_name();
    publish_status("saved " + name + (response.message.empty() ? "" : " — " + response.message));
    refresh();
  } catch (const std::exception& error) {
    publish_status("save failed: " + std::string(error.what()));
  }
  return response;
}

namespace {
std::string read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
std::string json_reply(bool ok, const std::string& message) {
  srf_engine::Json reply = srf_engine::Json::object();
  reply["ok"] = ok;
  reply["message"] = message;
  return reply.dump();
}
}  // namespace

srf_engine::msgs::String MapCatalogNode::on_get_image(const srf_engine::msgs::String& request) {
  const srf_engine::Json params = srf_engine::Json::parse(request.data).value_or(srf_engine::Json::object());
  const std::string name = params["name"].as_string();
  if (!safe_name(name) || !std::filesystem::exists(directory() / name / "map.pgm")) {
    return srf_engine::msgs::String{json_reply(false, "map not found: " + name)};
  }
  const std::string pgm = read_file(directory() / name / "map.pgm");
  const std::size_t offset = std::min<std::size_t>(static_cast<std::size_t>(params["offset"].as_int(0)), pgm.size());
  const std::size_t length = std::min<std::size_t>(static_cast<std::size_t>(params["length"].as_int(30000)), 30000);
  srf_engine::Json reply = srf_engine::Json::object();
  reply["ok"] = true;
  reply["total"] = static_cast<std::int64_t>(pgm.size());
  if (offset == 0) {
    try {  // 출발 위치 (role=start 마커) — 지도 편집기가 그려 준다
      for (const auto& marker : srf_map::load_markers((directory() / name / "markers.yaml").string()).markers) {
        if (srf_map::marker_property(marker.properties, "role") != start_marker_role_.value()) continue;
        srf_engine::Json start = srf_engine::Json::object();
        start["x"] = marker.pose.position.x;
        start["y"] = marker.pose.position.y;
        start["yaw"] = srf_engine::math::yaw_of(marker.pose.orientation);
        reply["start"] = start;
      }
    } catch (const std::exception&) {  // markers.yaml 이 없거나 깨졌으면 출발 위치만 없다
    }
  }
  if (offset == 0) reply["yaml"] = read_file(directory() / name / "map.yaml");
  const std::size_t count = std::min(length, pgm.size() - offset);
  reply["pgm"] = srf_engine::base64::encode(reinterpret_cast<const std::uint8_t*>(pgm.data()) + offset, count);
  return srf_engine::msgs::String{reply.dump()};
}

namespace {
// 지도 폴더에서 주고받는 파일 (이 이름만 — 다른 경로로 새지 않게)
constexpr const char* MAP_FILES[] = {"map.yaml", "map.pgm", "map.id", "markers.yaml", "surface.ply", SPLATS_FILE_NAME, "slam_state.bin", srf_engine::KEYFRAME_CLOUDS_FILE_NAME};
bool map_file_allowed(const std::string& file) {
  for (const char* allowed : MAP_FILES) {
    if (file == allowed) return true;
  }
  return false;
}
}  // namespace

// 파일 하나를 통째로. 없는 파일은 result=false (선택 파일이면 받는 쪽이 건너뛴다)
GetMapFileResponse MapCatalogNode::on_get_file(const GetMapFileRequest& request) {
  const std::string what = request.name + "/" + request.file;
  const auto path = directory() / request.name / request.file;
  if (!safe_name(request.name) || !map_file_allowed(request.file) || !std::filesystem::exists(path)) return {false, srf_engine::i18n::english("srf-map.catalog.no_file") + (": " + what), {}};
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  const auto size = static_cast<std::streamoff>(in.tellg());
  if (size < 0) return {false, srf_engine::i18n::english("srf-map.catalog.cannot_read") + (": " + what), {}};
  GetMapFileResponse reply{true, "", std::vector<std::uint8_t>(static_cast<std::size_t>(size))};
  in.seekg(0);
  in.read(reinterpret_cast<char*>(reply.data.data()), size);
  if (!in) return {false, srf_engine::i18n::english("srf-map.catalog.cannot_read") + (": " + what), {}};
  return reply;
}

// .tmp 에 다 쓴 뒤 이름을 바꾼다: 쓰다가 끊겨도 반쪽 파일이 지도가 되지 않는다. 같은 이름이 있으면 덮어쓴다
PutMapFileResponse MapCatalogNode::on_put_file(const PutMapFileRequest& request) {
  if (!safe_name(request.name) || !map_file_allowed(request.file)) return {false, srf_engine::i18n::english("srf-map.catalog.bad_name") + (": " + request.name) + "/" + request.file};
  try {
    const std::filesystem::path dir = directory() / request.name;
    std::filesystem::create_directories(dir);
    const auto tmp = dir / (request.file + ".tmp");
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(request.data.data()), static_cast<std::streamsize>(request.data.size()));
    out.close();
    if (!out) {
      std::error_code ignored;
      std::filesystem::remove(tmp, ignored);  // 디스크가 찼다
      return {false, srf_engine::i18n::english("srf-map.catalog.not_written") + (": " + request.file)};
    }
    std::filesystem::rename(tmp, dir / request.file);
    refresh();
  } catch (const std::exception& error) {
    return {false, error.what()};
  }
  return {true, "ok"};
}

// 복사가 다 올 때까지 두는 폴더: "<지도>.<16 진수 8 자리>.copying". 복사마다 다른 이름이라 같은 지도로 두 복사가 겹쳐도 섞이지 않는다
bool copying_folder(const std::string& folder, const std::string& map) {
  const std::string tail = ".copying";
  return folder.size() == map.size() + 9 + tail.size() && folder.starts_with(map + ".") && folder.ends_with(tail) &&
         folder.find_first_not_of("0123456789abcdef", map.size() + 1) == map.size() + 9;
}

// 복사의 마지막 걸음: 다 받아 둔 지도 from 을 to 로 옮긴다. 옛 to 의 파일은 새 지도에 없는 것까지 모두 .bak (섞이지 않게)
// shortcut: 옮기는 동안 (이름 바꾸기 몇 번) 전원이 나가거나 실패하면 to 가 목록에서 빠지고 옛것은 .bak 에 남는다 (새것은 원본 로봇에), 문제가 되면 폴더째 바꾼다
srf_engine::msgs::String MapCatalogNode::on_replace(const srf_engine::msgs::String& request) {
  const srf_engine::Json params = srf_engine::Json::parse(request.data).value_or(srf_engine::Json::object());
  const std::string from = params["from"].as_string(), to = params["to"].as_string();
  if (!safe_name(from) || !safe_name(to) || !copying_folder(from, to)) return srf_engine::msgs::String{json_reply(false, "invalid map name")};
  std::set<std::string> files;  // 이번에 보낸 것만: 전에 끊긴 복사가 from 에 남긴 것은 안 들인다
  for (const auto& file : params["files"].as_array()) files.insert(file.as_string());
  const auto source = directory() / from, target = directory() / to;
  try {
    if (!files.contains("map.yaml") || !files.contains("map.pgm")) return srf_engine::msgs::String{json_reply(false, "a map needs map.yaml and map.pgm")};
    for (const auto& file : files)
      if (!map_file_allowed(file) || !std::filesystem::exists(source / file)) return srf_engine::msgs::String{json_reply(false, "no such map file: " + from + "/" + file)};
    std::filesystem::create_directories(target);
    for (const std::string file : MAP_FILES)  // map.yaml 이 맨 앞: 반만 바뀐 폴더는 지도로 보이지 않는다
      if (std::filesystem::exists(target / file)) std::filesystem::rename(target / file, target / (file + ".bak"));
    for (const auto& file : files)
      if (file != "map.yaml") std::filesystem::rename(source / file, target / file);
    std::filesystem::rename(source / "map.yaml", target / "map.yaml");
    std::error_code ignored;  // 이미 바뀌었다: 치우다 실패해도 복사는 된 것이다
    std::filesystem::remove_all(source, ignored);
    // 끊긴 복사가 남긴 것도 치운다. 아직 받고 있는 다른 복사였으면 그쪽이 거절된다 (파일이 모자란다). map.yaml 이 있으면 다 받은 것이라 둔다: 곧 자기 차례에 바꾼다
    std::vector<std::filesystem::path> left;
    for (const auto& entry : std::filesystem::directory_iterator(directory()))
      if (copying_folder(entry.path().filename().string(), to) && !std::filesystem::exists(entry.path() / "map.yaml")) left.push_back(entry.path());
    for (const auto& path : left) std::filesystem::remove_all(path, ignored);
  } catch (const std::exception& error) {
    return srf_engine::msgs::String{json_reply(false, error.what())};
  }
  refresh();
  return srf_engine::msgs::String{json_reply(true, "ok")};
}

srf_engine::msgs::String MapCatalogNode::on_put_image(const srf_engine::msgs::String& request) {
  const srf_engine::Json params = srf_engine::Json::parse(request.data).value_or(srf_engine::Json::object());
  const std::string name = params["name"].as_string();
  const std::string from = params["from"].as_string();
  const std::string yaml = params["yaml"].as_string();  // 비어 있으면 map.yaml 은 그대로 (새 지도면 from 것을 복사)
  if (!safe_name(name)) return srf_engine::msgs::String{json_reply(false, "invalid map name: " + name)};
  const auto bytes = srf_engine::base64::decode(params["pgm"].as_string());
  if (!bytes) return srf_engine::msgs::String{json_reply(false, srf_engine::i18n::english("srf-map.catalog.not_base64"))};
  const auto offset = static_cast<std::size_t>(params["offset"].as_int(0));
  const auto total = static_cast<std::size_t>(params["total"].as_int(0));  // 0 = map.yaml 만 저장
  std::string whole;
  if (total > 0) {
    // 조각을 순서대로 모은다 (offset 0 이면 새로 시작)
    std::lock_guard<std::mutex> lock(image_mutex_);
    if (offset == 0) { image_name_ = name; image_bytes_.clear(); }
    if (image_name_ != name || image_bytes_.size() != offset) return srf_engine::msgs::String{json_reply(false, srf_engine::i18n::english("srf-map.catalog.pieces_out_of_order"))};
    image_bytes_.append(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    if (image_bytes_.size() < total) return srf_engine::msgs::String{json_reply(true, srf_engine::i18n::english("srf-map.catalog.piece_received"))};
    whole.swap(image_bytes_);
    image_name_.clear();
    if (whole.size() != total || whole.size() < 3 || whole[0] != 'P' || whole[1] != '5') {
      return srf_engine::msgs::String{json_reply(false, srf_engine::i18n::english("srf-map.catalog.not_a_pgm"))};
    }
  }
  if (!yaml.empty() && (yaml.find("image:") == std::string::npos || yaml.find("resolution:") == std::string::npos ||
                        yaml.find("origin:") == std::string::npos)) {
    return srf_engine::msgs::String{json_reply(false, srf_engine::i18n::english("srf-map.catalog.yaml_needs"))};
  }
  const std::filesystem::path dir = directory() / name;
  try {
    const bool exists = std::filesystem::exists(dir / "map.yaml");
    if (exists) {
      // map.pgm 은 크기가 달라지면 안 된다 (같은 칸 수로만 고친다). 원본은 .bak 으로 남긴다.
      if (total > 0 && std::filesystem::file_size(dir / "map.pgm") != whole.size()) {
        return srf_engine::msgs::String{json_reply(false, srf_engine::i18n::english("srf-map.catalog.size_differs"))};
      }
      for (const char* file : {"map.pgm", "map.yaml"}) {
        std::filesystem::copy_file(dir / file, dir / (std::string(file) + ".bak"), std::filesystem::copy_options::overwrite_existing);
      }
    } else {
      if (!safe_name(from) || !std::filesystem::exists(directory() / from / "map.yaml")) {
        return srf_engine::msgs::String{json_reply(false, srf_engine::i18n::english("srf-map.catalog.needs_the_original"))};
      }
      std::filesystem::create_directories(dir);
      for (const char* file : {"map.pgm", "map.yaml", "map.id", "markers.yaml", "surface.ply"}) {  // map.id: 갈라져 나온 지도가 원본의 origin 을 잇는다
        if (std::filesystem::exists(directory() / from / file)) {
          std::filesystem::copy_file(directory() / from / file, dir / file, std::filesystem::copy_options::overwrite_existing);
        }
      }
      // 3D 재료 (수십 ~ 수백 MB): 편집은 2D 칸만 고쳐 좌표계가 그대로라 새 지도의 것이기도 하다. 자리를 두 번 쓰지 않게 하드 링크로 —
      //   쓰는 쪽이 늘 새 파일로 바꿔 끼우니 한쪽을 다시 저장해도 다른 쪽은 그대로다. 링크가 안 되는 디스크면 두고 간다 (점 · 면은 surface.ply 에 있다)
      std::error_code no_link;
      for (const char* file : {srf_engine::KEYFRAME_CLOUDS_FILE_NAME, SPLATS_FILE_NAME}) std::filesystem::create_hard_link(directory() / from / file, dir / file, no_link);
    }
    const auto write = [&dir](const char* file, const std::string& content) {
      const auto tmp = dir / (std::string(file) + ".tmp");
      {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!out) throw std::runtime_error(std::string(srf_engine::i18n::english("srf-map.catalog.write_failed")) + ": " + file);
      }
      std::filesystem::rename(tmp, dir / file);
    };
    if (total > 0) write("map.pgm", whole);
    if (!yaml.empty()) write("map.yaml", yaml);
    renew_map_id(dir);  // 고친 지도 (새 이름으로 갈라져 나온 것도) = 새 id, origin 은 원본 것을 이어받는다
  } catch (const std::exception& error) {
    return srf_engine::msgs::String{json_reply(false, error.what())};
  }
  const srf_engine::Json& start = params["start"];
  const bool move_start = start.is_object();
  if (move_start) {
    try {  // role=start 마커 (없으면 robot_home 을 만든다) 를 옮긴다
      const auto path = (dir / "markers.yaml").string();
      srf_engine::msgs::MapMarkers markers = std::filesystem::exists(path) ? srf_map::load_markers(path) : srf_engine::msgs::MapMarkers{};
      srf_engine::msgs::MapMarker* found = nullptr;
      for (auto& marker : markers.markers) {
        if (srf_map::marker_property(marker.properties, "role") == start_marker_role_.value()) found = &marker;
      }
      if (!found) {
        markers.markers.push_back({});
        found = &markers.markers.back();
        found->name = "robot_home";
        found->kind = "home";
        found->properties.push_back({"role", start_marker_role_.value()});
      }
      found->pose.position.x = start["x"].as_double();
      found->pose.position.y = start["y"].as_double();
      found->pose.orientation = srf_engine::math::from_yaw(start["yaw"].as_double());
      srf_map::save_markers(markers, path);
      renew_map_id(dir);
    } catch (const std::exception& error) {
      return srf_engine::msgs::String{json_reply(false, std::string(srf_engine::i18n::english("srf-map.catalog.start_not_saved")) + ": " + error.what())};
    }
  }
  const bool reload = loaded_name() == name;
  // 출발 위치를 옮겼으면 그 자리에서 시작하게 다시 불러온다. 칸만 고쳤으면 로봇 자세는 이어서.
  if (reload) {
    if (move_start) load_map(name, std::nullopt); else on_load(srf_map::LoadMapRequest{name});
  }
  refresh();
  publish_status("edited " + name);
  return srf_engine::msgs::String{json_reply(true, reload ? srf_engine::i18n::english("srf-map.catalog.saved_and_loaded") : srf_engine::i18n::english("srf-map.catalog.saved"))};
}

srf_map::DeleteMapResponse MapCatalogNode::on_delete(const srf_map::DeleteMapRequest& request) {
  srf_map::DeleteMapResponse response;
  std::string name = request.map_url;
  const std::string suffix = "/map.yaml";
  if (name.size() > suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
    name = name.substr(0, name.size() - suffix.size());
  }
  if (!safe_name(name)) {
    response.message = "invalid map name: " + name;
    publish_status(response.message);
    return response;
  }
  bool was_loaded = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (loaded_name_ == name) {
      loaded_name_.clear();
      was_loaded = true;
    }
  }
  std::error_code error;
  const auto removed = std::filesystem::remove_all(directory() / name, error);
  if (error) {
    response.message = "delete failed: " + name + " (" + error.message() + ")";
    publish_status(response.message);
    return response;
  }
  if (removed == 0) {
    response.message = "map not found: " + name;
    publish_status(response.message);
    return response;
  }
  if (was_loaded) {
    try {
      call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>(map_server_.value() + "/unload_map", srf_engine::msgs::Empty{});
    } catch (const std::exception& exception) {
      logger().warn("map_server unload failed: %s", exception.what());
    }
    set_slam_mode("idle");
    sync_markers("clear", name);
    set_state_map("");
    publish_map_name();
  }
  response.result = true;
  response.message = "deleted " + name;
  publish_status(response.message);
  refresh();
  return response;
}

srf_engine::msgs::Empty MapCatalogNode::on_unload(const srf_engine::msgs::Empty&) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    loaded_name_.clear();
  }
  try {
    call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>(map_server_.value() + "/unload_map", srf_engine::msgs::Empty{});
  } catch (const std::exception& error) {
    logger().warn("map_server unload failed: %s", error.what());
  }
  set_slam_mode("idle");
  sync_markers("clear", {});
  set_state_map("");
  publish_map_name();
  publish_status("map unloaded");
  refresh();
  return srf_engine::msgs::Empty{};
}

srf_engine::msgs::Bool MapCatalogNode::on_set_slam_mode(const srf_engine::msgs::String& request) {
  const std::string& mode = request.data;
  if (mode != "mapping" && mode != "localization" && mode != "idle") {
    publish_status("invalid slam mode: " + mode);
    return srf_engine::msgs::Bool{false};
  }
  const bool applied = set_slam_mode(mode);
  if (applied && mode == "mapping") {
    // 새 지도는 좌표계가 다르다: 옛 지도의 마커를 비우고 그 파일과의 연결도 끊는다.
    // (끊지 않으면 SLAM 중에 찍은 마커가 옛 지도의 markers.yaml 에 자동 저장된다.)
    // SLAM 중 마커는 메모리에만 있고, 이 지도를 저장할 때 그 폴더에 같이 저장된다.
    sync_markers("clear", {});
    // 새 SLAM은 빈 지도에서 시작한다. 예전에 load한 지도가 map_server에 남아 있으면
    // costmap/웹 UI가 옛 지도를 계속 보여주므로 함께 내린다.
    bool had_loaded = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      had_loaded = !loaded_name_.empty();
      loaded_name_.clear();
    }
    if (had_loaded) {
      try {
        (void)call_service<srf_engine::msgs::Empty, srf_engine::msgs::Empty>(map_server_.value() + "/unload_map",
                                                     srf_engine::msgs::Empty{});
      } catch (const std::exception& error) {
        logger().warn("switching to mapping: map_server unload failed: %s", error.what());
      }
      publish_map_name();
    }
    set_state_map("");  // 새 지도를 만드는 중 — 저장하면 그 이름이 지금 지도가 된다
  }
  publish_status(applied ? "slam mode: " + mode : srf_engine::i18n::english("srf-map.catalog.slam_mode_failed") + (": " + mode));
  return srf_engine::msgs::Bool{applied};
}

}  // namespace srf_map
