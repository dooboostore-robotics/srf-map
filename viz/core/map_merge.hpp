#pragma once
#include <functional>
#include <string>
#include <vector>

#include "srf_engine/net/app_filter.hpp"

namespace srf_engine {
class Context;
}

namespace srf_map::viz {

struct MergeMap {
  std::string app;  // 지도가 있는 App (꼬리표). 비면 합치는 App 의 것
  std::string name;
};

// to 에 map_merge 액션 (srf_cartographer::MapMergeNode) 이 있나
[[nodiscard]] bool can_merge_maps(srf_engine::Context& context, const srf_engine::net::AppFilter& to);

// maps 를 to 에서 합쳐 name 으로 (웹 · Qt · 터미널이 같이 쓴다). 첫 지도의 좌표가 새 지도의 좌표. 작업 스레드에서 부른다: 끝날 때까지 기다린다.
//   다른 App 의 지도는 to 로 복사해 쓰고 (이름: 지도@App), 끝나면 이번에 복사한 것만 지운다. mine = to 에 있는 지도 이름들 (복사본이 있던 것을 덮지 않게)
//   proceed(0 ~ 1, 하는 일) 이 false 면 취소한다. 돌려주는 것은 사람이 읽는 결과, 안 되면 까닭을 던진다
std::string merge_maps(srf_engine::Context& context, const srf_engine::net::AppFilter& to, const std::vector<MergeMap>& maps, std::vector<std::string> mine, const std::string& name,
                       const std::function<bool(double, const std::string&)>& proceed);

}  // namespace srf_map::viz
