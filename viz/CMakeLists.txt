# Viewer plugin (web). Built only where srf_viz::web exists, so this folder can be added from srf-map's own CMakeLists
# (after srf-viz) or straight from an app viewer:
#   add_subdirectory(<srf-map>/viz ${CMAKE_CURRENT_BINARY_DIR}/srf_map_viz)
# Adding it twice is safe (the target is defined once). The panel only talks to the node's services, so it does not
# link srf_map itself.
if(TARGET srf_viz::web AND NOT TARGET srf_map_viz_web)
  add_library(srf_map_viz_web STATIC web/srf_map_web_plugins.cpp)
  add_library(srf_map::viz_web ALIAS srf_map_viz_web)
  target_include_directories(srf_map_viz_web PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/web)
  target_link_libraries(srf_map_viz_web PUBLIC srf_viz::web)
  target_compile_definitions(srf_map_viz_web PRIVATE SRF_MAP_VIZ_WEB_WWW="${CMAKE_CURRENT_SOURCE_DIR}/web/www")
  target_compile_options(srf_map_viz_web PRIVATE -Wall -Wextra -Wpedantic)
endif()
