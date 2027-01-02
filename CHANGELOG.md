# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to
[Semantic Versioning](https://semver.org/spec/v2.0.0.html). No version has been released yet.

## [Unreleased]

### Changed

- The texts of the viewer plugins are in `configs/lang/` (were in `artifacts/lang/`). A plugin gives the folder to the viewer (`add_lang` of srf-viz), so they are read at start and not built in.
- **Breaking** for a program that reads the texts: the answers of the map services and the errors of reading a map are in English (were Korean), as the log is. They are keys in `artifacts/lang/` now, and the viewers show them in the language of the reader (needs the srf-engine with `i18n::received`).
- Terminal: `MapCatalogModel` and `MarkerCatalog` take the services of the viewer (needs the srf-viz with `core/services/`).
- Web: a merge is a goal of an action, and its progress comes with it (needs the srf-viz with `add_action`). What the robot is sent is the same.
- Web: `map/merge_cancel` does not wait for what the page sent before it, and what of that is not done yet is refused (needs the srf-viz with `add_action_cancel` and `add_query_service`).
- The web plugins are classes, one file each, in a folder per plugin (`viz/web/front/{map,maps,markers,initial_pose,slam_config}/`), and `index.ts` exports `PluginDefinition`s (needs the srf-viz with them). Names of the elements start with `srf-map-`. For other libraries: `InitialPose.of(host)` (was `initialPoseButton`, `initialPoseArmed`, `disarmInitialPose`) and `SlamConfigReader` with `start()` and `stop()` (was `watchSlamConfig`).

### Fixed

- Web, Qt, terminal: closing the reader of the SLAM settings waits for its callback that runs (`cancel_and_wait()` of srf-engine). It could use the reader that was gone already.
- Web, Qt, terminal: saving a map under a name that is there asks before it is written over. Spaces around the name are taken off first, and a name with a `/` is refused (`map_catalog` reads `one/map` as `one`).
- Web, Qt: saving and deleting a map are sent once. They were sent up to three times, also when the answer was only late: a map that was loaded in between could be saved under the first name, and a map that was deleted was reported as not deleted. Without an answer the panel now says "no answer".
- Qt, terminal: when another App becomes the reference ★ while the question is open, nothing is saved or deleted there.
- Web, terminal: merging maps goes to the App that was the reference ★ when it was opened, not to the one at the last press.
- Web: the initial pose is switched off when SLAM ends (`slam_status` `idle`).
