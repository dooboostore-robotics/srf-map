import type { GridImages } from './GridImages.ts';
import type { GridPoints } from './GridPoints.ts';
import type { MapHost } from './MapHost.ts';

/** map 토픽 (nav_msgs/OccupancyGrid): 2D 는 그림, 3D 는 점. Fit 은 지도 전체를 맞춘다 */
export class GridOverlay implements SrfViz.Overlay {
  readonly key = 'map';
  readonly topics = ['map'];
  readonly mapLayer = true;  // 여러 로봇 화면: 오른쪽 아래에서 고른 지도 출처 로봇만 그린다
  readonly label = 'Map';
  readonly color = 'linear-gradient(90deg, #1d2430 50%, #a9b4c6 50%)';  // 벽 · 빈 곳
  readonly order = 10;

  constructor(private readonly host: MapHost, private readonly images: GridImages, private readonly points: GridPoints) {}

  bounds() {
    const grid = this.host.latest('map');
    if (!grid || !grid.width || !grid.height) return null;
    const { x, y } = grid.origin.position;
    return { minX: x, minY: y, maxX: x + grid.width * grid.resolution, maxY: y + grid.height * grid.resolution };
  }

  draw2d() { if (this.isCurrent()) this.host.draw.grid2d('map', this.images.of, 1.0); }
  draw3d(context: CanvasRenderingContext2D, info: SrfViz.View3d) { if (this.isCurrent()) this.points.draw(context, info, this.host.latest('map')); }

  /** SLAM 이 쉬면 (idle) 래치된 옛 지도를 숨긴다. SLAM 이 없는 구성이면 받은 지도를 그대로 */
  private isCurrent() {
    const slam = this.host.latest('slam_status');
    return typeof slam?.data !== 'string' || slam.data === 'mapping' || slam.data === 'localization';
  }
}
