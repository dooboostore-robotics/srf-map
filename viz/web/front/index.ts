import { map } from './map.ts';
import { maps } from './maps.ts';
import { markers } from './markers.ts';

// For the panels of srf-nav (import … from 'srf-map') and of an app (from '/srf_map.js')
export { disarmInitialPose, initialPoseArmed, initialPoseButton } from './initial_pose.ts';
export { drawSlamConfig, watchSlamConfig } from './slam_config.ts';

export const plugins = { map, maps, markers };
