import type { MapHost } from './map/MapHost.ts';
import { MapPlugin } from './map/MapPlugin.ts';
import type { SurfaceOptions } from './map/surface/SurfaceHost.ts';
import type { MapsHost } from './maps/MapsHost.ts';
import { MapsPlugin } from './maps/MapsPlugin.ts';
import { MarkersPlugin, type MarkersHost } from './markers/MarkersPlugin.ts';

// For the panels of srf-nav and of an app (import … from 'srf-map' → /srf_map.js)
export { InitialPose, type InitialPoseHost } from './initial_pose/InitialPose.ts';
export type { SlamConfig, SlamConfigHost } from './slam_config/SlamConfig.ts';
export { SlamConfigReader } from './slam_config/SlamConfigReader.ts';
export { drawSlamConfig } from './slam_config/SlamConfigView.ts';

export default {
  map: (host: MapHost, entry?: { options?: SurfaceOptions }) => new MapPlugin(host, entry?.options),
  maps: (host: MapsHost) => new MapsPlugin(host),
  markers: (host: MarkersHost) => new MarkersPlugin(host),
};
