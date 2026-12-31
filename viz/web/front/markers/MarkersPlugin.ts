import { t } from 'srf-viz/i18n';
import { DraftOverlay } from './DraftOverlay.ts';
import type { Point } from './marker.ts';
import { MarkerData } from './MarkerData.ts';
import { MarkerOverlay } from './MarkerOverlay.ts';
import defineMarkersPanel, { type Done, type MarkersPanel } from './MarkersPanel.ts';
import { ZoneOverlay } from './ZoneOverlay.ts';

export type MarkersHost = {
  subscribe(name: 'map_markers', callback: (message: SrfViz.Messages[19] | null, origin?: string) => void, options: SrfViz.TopicOptions): () => void;
  callService(name: 'markers/save' | 'markers/upsert' | 'markers/remove', request: object): Promise<Done>;
  /** 2D 화면을 누른 곳을 받는다 (null = 그만) */
  captureMapClick(callback: ((world: Point) => void) | null): void;
} & SrfViz.Host;

/**
 * 지도 마커 · 구역 (map_marker 노드): 찍기 · 편집 · 저장하는 패널과 2D · 3D 표시.
 *   마커: 이름 붙은 3D 자세 (높이 z, 방향 yaw, 크기)
 *   구역: 다각형 기둥 (높이 범위), 상자 (3D), 구 — kind "keepout" (못 들어감), "speed" (properties speed_limit m/s), "info"
 *   정보는 properties 에 자유롭게 (예: category=can; capacity=5)
 */
export class MarkersPlugin implements SrfViz.PluginDefinition {
  readonly menu: SrfViz.PluginMenu<MarkersPanel>;
  readonly overlays: SrfViz.Overlay[];

  constructor(host: MarkersHost) {
    const { window, router } = host, panel = window.document.createElement(defineMarkersPanel(window)) as MarkersPanel;
    panel.off = new Set(router.getSearchParams().getAll('markersoff'));  // 지도에 그리지 않을 것은 주소에 남는다
    panel.keepOff = () => router.replaceUpsertSearchParam({ markersoff: [...panel.off] });
    panel.capture = (on) => host.captureMapClick(on ? (world) => panel.press(world) : null);
    panel.upsert = (items) => host.callService('markers/upsert', items);
    panel.erase = (name) => host.callService('markers/remove', { names: [name] });
    panel.save = () => host.callService('markers/save', {});
    const data = new MarkerData(host, (found) => panel.show(found));
    this.menu = { title: t('srf-map.common.map_markers_zones'), factory: panel };
    this.overlays = [new ZoneOverlay(data, panel), new MarkerOverlay(data, panel), new DraftOverlay(panel)];
  }
}
