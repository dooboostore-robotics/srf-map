import type { Found } from './marker.ts';
import type { MarkersHost } from './MarkersPlugin.ts';

const EMPTY: Found = { markers: [], zones: [] };

/** 로봇마다 자기 마커 · 구역 (지도가 달라질 수 있다). 패널은 보는 로봇 것, 2D · 3D 는 그리는 로봇 것 */
export class MarkerData {
  private readonly byOrigin = new Map<string, Found>();
  private now = EMPTY;

  /** changed: 보는 로봇의 것이 바뀌었다 */
  constructor(private readonly host: MarkersHost, private readonly changed: (found: Found) => void) {
    host.subscribe('map_markers', (message, origin) => {
      if (!message) return;
      this.byOrigin.set(origin || '', { markers: message.markers || [], zones: message.zones || [] });
      this.follow();
    }, { allOrigins: true });
    host.references.subscribe(() => this.follow());
  }

  /** 지금 그리는 로봇의 것 */
  get drawn() {
    const origin = this.host.drawingApp()?.origin;
    return origin ? this.byOrigin.get(origin) ?? EMPTY : this.now;
  }

  private follow() {
    const { byOrigin } = this, next = byOrigin.get(this.host.reference()) ?? (byOrigin.size === 1 ? [...byOrigin.values()][0] : EMPTY);  // 꼬리표 없는 단일 로봇 · 아직 안 정해진 포커스
    if (next === this.now) return;
    this.now = next;
    this.changed(next);
  }
}
