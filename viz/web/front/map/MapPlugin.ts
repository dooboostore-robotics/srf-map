import { FloorMapChoice } from './FloorMapChoice.ts';
import { GridImages } from './GridImages.ts';
import { GridOverlay } from './GridOverlay.ts';
import { GridPoints } from './GridPoints.ts';
import type { MapHost } from './MapHost.ts';
import { MapSurface } from './surface/MapSurface.ts';
import type { SurfaceOptions } from './surface/SurfaceHost.ts';

/** 지도 표시 (패널 없음): 2D 지도 · 3D 지도, 여러 로봇의 바닥에 깔 지도 고르기 */
export class MapPlugin implements SrfViz.PluginDefinition {
  readonly overlays: SrfViz.Overlay[];

  constructor(host: MapHost, options?: SurfaceOptions) {
    const images = new GridImages(host.window.document), points = new GridPoints(host);
    this.overlays = [...new MapSurface(host, options).overlays, new GridOverlay(host, images, points), new FloorMapChoice(host, images, points).overlay];
  }
}
