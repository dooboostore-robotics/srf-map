import { t } from 'srf-viz/i18n';
import { decodeCloud } from 'srf-viz/points3d';
import { pointStyle, type PointStyle } from 'srf-viz/util';
import { drawCloudOnCpu } from './draw_cloud_on_cpu.ts';
import { Faces } from './Faces.ts';
import { LoadedFill } from './LoadedFill.ts';
import { LoadedMap } from './LoadedMap.ts';
import { LoadedSplats } from './LoadedSplats.ts';
import defineMapSurfaceControls, { type MapSurfaceControls } from './MapSurfaceControls.ts';
import { NodeFill } from './NodeFill.ts';
import { NodeStatus } from './NodeStatus.ts';
import type { Part, Pick, Picker, SurfaceHost, SurfaceOptions } from './SurfaceHost.ts';

/**
 * 3D 지도를 3D 탭에 점 · 상자 · voxel · 면 · 스플랫으로 그린다: 점 (sensor_msgs/PointCloud2 — 전체 지도의 표면 점 + 색, map 좌표) · 면 (Faces) · 불러온 스플랫 (LoadedSplats).
 *   지금 쌓은 것: map_surface · point_cloud_reconstruction/mesh (화면에서 다른 토픽을 고를 수 있다) — 불러온 지도: map_surface_loaded · map_mesh_loaded · map_splats_loaded (map_server)
 */
export class MapSurface {
  private readonly controls: MapSurfaceControls;
  private readonly look: PointStyle;  // 그리는 모양: Points · Boxes · Voxels · Mesh · Splats, 상자 한 변 · 최소 점 수
  private readonly points: Picker;
  private readonly faces: Faces;
  private readonly splats: LoadedSplats;
  /** 둘을 따로 켜고 끈다 (불러온 지도 위에서 지금 보는 것이 겹쳐 안 보일 때) — 화면 위 단추줄 (tool) 에도 둔다 */
  readonly overlays: SrfViz.Overlay[];

  constructor(private readonly host: SurfaceHost, options: SurfaceOptions = {}) {
    const { document } = host.window, controls = this.controls = document.createElement(defineMapSurfaceControls(host.window)) as MapSurfaceControls;
    this.look = pointStyle(controls.look = document.createDocumentFragment(), 'surface', ['Points', 'Boxes', 'Voxels', 'Mesh', 'Splats']);
    const pick: Pick = (choice) => {
      const picker = document.createElement('srf-viz-topic-picker');
      picker.start(host, choice);
      controls.topics.push(picker);
      return picker;
    };
    const loadedMap = new LoadedMap(host);
    this.points = pick({ label: t('srf-map.common.points'), type: 'sensor_msgs/PointCloud2', kind: 21, topic: options.points || 'map_surface', key: 'map.points', qos: 'latched', onMessage() {} });
    const faces = this.faces = new Faces(host, this.look, loadedMap, pick, options.mesh || 'point_cloud_reconstruction/mesh', () => building.again());
    this.splats = new LoadedSplats(host, this.look, loadedMap, pick);

    const shown = () => controls.shown, liveNode = () => faces.node, splatsNode = () => options.splats || 'gaussian_splatting';
    const building = new NodeFill(host, { label: t('srf-map.map_surface.fill_holes'), help: t('srf-map.common.changes_fill_holes_of_the'), node: liveNode, late: () => faces.hasNode, shown });
    const ofSplats = new NodeFill(host, { label: t('srf-map.map_surface.fill_holes_of_the_splats'), help: t('srf-map.common.changes_fill_holes_of_the_2'), node: splatsNode, shown });
    controls.fills = [building.line, new LoadedFill(host, faces).line, ofSplats.line];
    new NodeStatus(host, { node: liveNode, what: '3D map', label: t('srf-map.common.3d_map'), show: (text) => controls.showStatus(0, text) });  // cpu 로 바뀌었다 …
    new NodeStatus(host, { node: splatsNode, what: 'splats', label: t('srf-map.map_surface.splats'), show: (text) => controls.showStatus(1, text) });  // 얼마나 만들었나
    host.addSceneControl(controls, '3d');
    this.overlays = [
      { key: 'map_surface', topics: ['map_surface'], label: t('srf-map.map_surface.map_surface_live_being_built'), tool: t('srf-map.map_surface.live_3d'), color: '#d78c3c', order: 20, mapLayer: true, draw2d() {}, draw3d: (context, info) => this.draw(context, info, 0) },
      { key: 'map_surface_loaded', topics: ['map_surface_loaded'], label: t('srf-map.map_surface.map_surface_loaded_saved_map'), tool: t('srf-map.map_surface.loaded_3d'), color: '#8c8c8c', order: 19, mapLayer: true, draw2d() {}, draw3d: (context, info) => this.draw(context, info, 1) },
    ];
  }

  private draw(context: CanvasRenderingContext2D, info: SrfViz.View3d, part: Part) {
    const { faces, splats } = this, origin = info.app ?? '';
    faces.follow();
    splats.follow(origin);
    if (faces.draw(context, info, part, origin) || (part === 1 && splats.draw(context, info, origin))) return;
    this.drawPoints(context, info, part);
  }

  private drawPoints(context: CanvasRenderingContext2D, info: SrfViz.View3d, part: Part) {
    const { host, look } = this;
    // 불러온 지도: map_server 가 내는 map_surface_loaded 가 있으면 그것 전부. 없거나 비었으면 map_surface 안의 표시된 점
    const loaded = part ? host.latest('map_surface_loaded') : undefined;
    const whole = loaded && loaded.width * loaded.height > 0;
    const cloud = whole ? loaded : host.latest(this.points.topic);
    if (!cloud || !cloud.fields) return;
    const surface = decodeCloud(cloud)?.[whole ? 0 : part];
    const frame = host.frameTransform(cloud.header.frame);
    if (!surface || !surface.count || !frame || info.width < 2 || info.height < 2) return;
    // 그래픽카드 (WebGL) 로: 실제 색 그대로. 못 쓰면 CPU 로
    // 24 px·m ≈ 화면에서 2.5 cm: 2 cm 칸의 점끼리 맞닿아 면처럼 보인다 (전에는 4 px 까지라 가까이 가면 벌어졌다). 칸이 다르면 [점 크기] 로
    const drawn = info.drawPoints({ key: 'map_surface' + part, ...surface, frame, size: [24, 1.5, 60], style: look.style, boxSize: look.boxSize, minPoints: look.minPoints });
    if (typeof drawn === 'object' && drawn.size) look.actual(drawn.size, String(part));
    if (!drawn) drawCloudOnCpu(context, info, surface, frame);
  }
}
