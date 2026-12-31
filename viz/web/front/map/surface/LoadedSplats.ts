import { t } from 'srf-viz/i18n';
import { SplatCloud, drawSplats } from 'srf-viz/splats3d';
import type { PointStyle } from 'srf-viz/util';
import type { LoadedMap } from './LoadedMap.ts';
import { leftFrom, receiving, type Pick, type Picker, type SurfaceHost } from './SurfaceHost.ts';

const NO_SPLATS = t('srf-map.common.this_map_has_no_splats');
const NO_WEBGL2 = t('srf-map.map_surface.this_browser_has_no_webgl_2');

type Splats = SplatCloud & { wrong?: string };

/** 불러온 지도의 가우시안 스플랫 (PointCloud2). Splats 를 고른 동안만 받는다 (50 만 개 = 52 MB) */
export class LoadedSplats {
  private readonly clouds = new Map<string, Splats>();  // 로봇 꼬리표 → 불러온 스플랫
  private readonly counts = new Map<string, number | undefined>();  // 로봇 꼬리표 → 그 로봇의 지도에 있는 스플랫 수
  private readonly picker: Picker;
  private on = false;

  constructor(private readonly host: SurfaceHost, private readonly look: PointStyle, private readonly loadedMap: LoadedMap, pick: Pick) {
    this.picker = pick({ label: t('srf-map.map_surface.loaded_splats'), type: 'sensor_msgs/PointCloud2', kind: 21, topic: 'map_splats_loaded', key: 'map.splats', qos: 'latched', allOrigins: true, listening: false,
      onMessage: (message, origin) => this.take(message, origin), onChange: () => this.forget() });
  }

  /** 그릴 때마다: 고른 모양에 맞춰 듣거나 그만 듣고, 고를 수 없으면 까닭을 적는다 */
  follow(origin: string) {
    const { look, clouds, counts } = this, want = look.style === 'Splats', cloud = clouds.get(origin), left = leftFrom(this.host);
    counts.set(origin, cloud && !cloud.empty ? undefined : this.loadedMap.splats ?? (cloud ? 0 : undefined));  // 빈 것은 곧 새 것이 온다는 뜻일 때도 있다 (바뀐 지도를 읽는 동안): map_list 가 먼저
    for (const old of counts.keys()) if (left(old)) counts.delete(old);  // 떠난 App 의 '모름' 이 남으면 스플랫이 없어도 고를 수 있다
    if (want !== this.on) {
      this.on = want;
      this.forget();
      this.picker.listen(want);
      look.tell('');
    }
    look.disable('Splats', [...clouds.values()].some((cloud) => cloud.failed) ? NO_WEBGL2 : [...counts.values()].every((count) => count === 0) ? NO_SPLATS : '');
  }

  /** true = 그렸다. 다 오기 전에는 점으로 보이고 몇 % 인지 적는다 */
  draw(context: CanvasRenderingContext2D, info: SrfViz.View3d, origin: string) {
    const { host, look, clouds } = this;
    if (!this.on) return false;
    const cloud = clouds.get(origin);
    let ready = false;
    try { ready = Boolean(cloud?.ready()); } catch (error) { cloud!.clear(); cloud!.wrong = (error as Error).message; }
    if (origin === (host.reference() ?? '') || clouds.size < 2) look.tell(this.state(origin, ready));
    const frame = ready && host.frameTransform(cloud!.frame);
    if (frame) drawSplats(context, cloud!, info, { frame });
    return Boolean(frame);
  }
  private state(origin: string, ready: boolean) {
    const cloud = this.clouds.get(origin);
    if (cloud?.wrong) return t('srf-map.map_surface.cannot_read_the_splats', cloud.wrong);
    if (cloud?.failed) return '';
    return receiving(this.host, t('srf-map.map_surface.splats_2'), this.picker.topic, origin) || (this.counts.get(origin) === 0 || ready || cloud?.empty ? '' : t('srf-map.map_surface.receiving_splats_2'));
  }

  private take(message: SrfViz.Messages[21], origin = '') {
    const { clouds } = this, left = leftFrom(this.host);
    for (const [old, cloud] of clouds) if (old !== origin && left(old)) { cloud.clear(); clouds.delete(old); }
    if (!clouds.has(origin)) clouds.set(origin, new SplatCloud());
    clouds.get(origin)!.apply(message);
  }

  private forget() {
    for (const cloud of this.clouds.values()) cloud.clear();
    this.clouds.clear();
  }
}
