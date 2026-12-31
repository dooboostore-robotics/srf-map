import { t } from 'srf-viz/i18n';
import { BlockMesh, drawMesh } from 'srf-viz/mesh3d';
import type { PointStyle } from 'srf-viz/util';
import type { LoadedMap } from './LoadedMap.ts';
import { leftFrom, receiving, type Part, type Pick, type Picker, type SurfaceHost } from './SurfaceHost.ts';

const NO_MESH = t('srf-map.common.this_map_has_no_faces');
const NO_WEBGL = t('srf-map.map_surface.this_browser_has_no_webgl');
const WAIT = 4000;  // ms. 골랐는데 이만큼 안 오면 까닭을 적고 점으로 보인다
const AGAIN = 5000;  // ms

/** 노드가 낸 면은 자기 프레임으로 온다 */
type Mesh = BlockMesh & { frame?: string };

/**
 * 3D 지도의 면 (srf_msgs/Mesh): 지금 쌓는 것과 불러온 것. Mesh 를 고른 동안만 받는다: 받는 쪽이 있으면 재구성 노드는 면을 만들고 (CPU), 불러온 면은 지도 전체가 메시지 하나 (수십 MB) 로 온다.
 * 면이 있는지는 받지 않고 안다: 내는 토픽의 목록 · map_list 의 "mesh" 칸
 */
export class Faces {
  private readonly meshes = new Map<string, [Mesh, Mesh]>();  // 로봇 꼬리표 → [지금 쌓는 면, 불러온 면]
  private readonly asked = new Set<string>();  // 지금 쌓는 면 전체를 달라고 한 로봇의 꼬리표
  private listened = 0;  // 지금 쌓는 면을 새로 듣기 시작할 때마다 는다: 앞의 것에 대한 늦은 답을 버리게
  private since = 0;  // Mesh 를 고른 때 (0 = 아니다)
  private noWebgl = false;  // 면이 있는데 WebGL 이 없어 못 그렸다
  private readonly pickers: [Picker, Picker];

  /** changed: 지금 쌓는 면의 토픽이 바뀌었다 */
  constructor(private readonly host: SurfaceHost, private readonly look: PointStyle, private readonly loadedMap: LoadedMap, pick: Pick, topic: string, changed: () => void) {
    const listen = (part: Part, label: SrfViz.Said, topic: string, key: string, qos: string) => pick({
      label, type: 'srf_msgs/Mesh', kind: 24, topic, key, qos, allOrigins: true, listening: false, watch: true,
      onMessage: (message, origin) => this.take(part, message, origin), onChange: () => { this.forget(part); if (part === 0) changed(); },
    });
    this.pickers = [listen(0, t('srf-map.map_surface.faces'), topic, 'map.mesh', 'keep_all'), listen(1, t('srf-map.map_surface.loaded_faces'), 'map_mesh_loaded', 'map.mesh_loaded', 'latched')];
  }

  /** 지금 쌓는 면을 내는 노드 */
  get node() { const { topic } = this.pickers[0]; return topic.slice(0, Math.max(0, topic.lastIndexOf('/'))); }
  get hasNode() { return this.pickers[0].available === true; }
  get hasLoaded() { return this.loadedMap.faces === true || [...this.meshes.values()].some(([, loaded]) => loaded.triangles); }
  loadedOf(origin: string) { return (this.meshes.get(origin) ?? this.meshes.get(''))?.[1]; }
  /** 불러온 면에 남은 구멍을 지름 (m) 까지 메운다 */
  fillLoaded(diameterOf: (origin: string) => number) { for (const [origin, [, loaded]] of this.meshes) loaded.fill(diameterOf(origin)); }

  /** 그릴 때마다: 고른 모양에 맞춰 듣거나 그만 듣고, 고를 수 없으면 까닭을 적는다 */
  follow() {
    const { look, pickers } = this, want = look.style === 'Mesh';
    if (want !== this.since > 0) {
      this.since = want ? performance.now() : 0;
      for (const part of [0, 1] as const) { this.forget(part); pickers[part].listen(want); }  // 들고 있던 불러온 면은 listen 안에서 바로 다시 온다
    }
    look.disable('Mesh', this.noWebgl ? NO_WEBGL : this.missing() ? NO_MESH : '');
  }
  private missing() {
    const { pickers: [live, loaded], loadedMap } = this;
    if (!this.since) return live.available === false && (loaded.available === false || loadedMap.faces === false);
    return performance.now() - this.since > WAIT && loadedMap.faces !== true && !this.host.receivingText(loaded.topic) && ![...this.meshes.values()].flat().some((mesh) => mesh.triangles);
  }

  /** true = 이 로봇의 이 지도는 면으로 보였다 */
  draw(context: CanvasRenderingContext2D, info: SrfViz.View3d, part: Part, origin: string) {
    const { host, look } = this;
    if (!this.since) return false;
    if (part === 0 && !this.asked.has(origin)) { this.pairOf(origin)[0].waitWhole(); this.getWhole(origin); }
    if (part === 1 && origin === (host.reference() ?? '')) look.tell(receiving(host, t('srf-map.map_surface.loaded_faces_2'), this.pickers[1].topic, origin));
    const mesh = this.meshes.get(origin)?.[part];
    if (!mesh?.triangles) return false;
    const frame = host.frameTransform(mesh.frame!);
    if (!frame) return true;
    this.noWebgl = !drawMesh(context, mesh, info, { frame });
    return !this.noWebgl;
  }

  private take(part: Part, message: SrfViz.Messages[24], origin = '') {
    const left = leftFrom(this.host);
    for (const [old, pair] of this.meshes) if (old !== origin && left(old)) { for (const mesh of pair) mesh.clear(); this.meshes.delete(old); }
    const mesh = this.pairOf(origin)[part];
    if (!mesh.apply(message) && part === 0) this.getWhole(origin);
    mesh.frame = message.header.frame;
  }

  private pairOf(origin: string) {
    if (!this.meshes.has(origin)) this.meshes.set(origin, [new BlockMesh(), new BlockMesh()]);
    return this.meshes.get(origin)!;
  }

  /** 지금 쌓는 면은 바뀐 블록만 오므로 처음 · 빠졌을 때는 전체를 받아 온다 (그 노드가 없는 로봇이면 답이 없을 뿐이다: 5 초 뒤에 다시) */
  private async getWhole(origin: string) {
    const { host, listened } = this, [live] = this.pickers, mesh: Mesh = this.pairOf(origin)[0];
    const old = () => listened !== this.listened || this.meshes.get(origin)?.[0] !== mesh || !this.since;
    this.asked.add(origin);
    try {
      await live.ready();  // 구독이 먼저다: 답을 만든 뒤에 바뀐 것을 놓치지 않게
      if (old()) return;
      const whole = await host.callService('map/get_mesh', { topic: live.topic }, { timeoutMs: 600000, app: origin || undefined });  // 오래 걸리는 것은 받는 중일 때뿐이다: 답이 없으면 게이트웨이가 5 초에 알린다
      if (old()) return;
      mesh.frame = whole.header.frame || mesh.frame;
      if (!mesh.applyWhole(whole)) this.getWhole(origin);
    } catch {
      host.window.setTimeout(() => { if (!old()) this.getWhole(origin); }, AGAIN);
    }
  }

  private forget(part: Part) {
    for (const pair of this.meshes.values()) pair[part].clear();
    if (part === 0) { this.asked.clear(); ++this.listened; }
  }
}
