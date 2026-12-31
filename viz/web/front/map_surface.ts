// 3D 지도: 점 (sensor_msgs/PointCloud2 — 전체 지도의 표면 점 + 색, map 좌표) · 면 (srf_msgs/Mesh) · 불러온 가우시안 스플랫 (PointCloud2) 을 3D 탭에 점 · 상자 · voxel · 면 · 스플랫으로 그린다.
//   지금 쌓은 것: map_surface · point_cloud_reconstruction/mesh (화면에서 다른 토픽을 고를 수 있다) — 불러온 지도: map_surface_loaded · map_mesh_loaded · map_splats_loaded (map_server)
import { t, tr } from 'srf-viz/i18n';
import { BlockMesh, drawMesh } from 'srf-viz/mesh3d';
import { decodeCloud } from 'srf-viz/points3d';
import { SplatCloud, drawSplats } from 'srf-viz/splats3d';
import type { SavedMap } from './map.ts';
import { FillChoice, diameterOf, fillControl } from 'srf-viz/fill_choice';
import { pointStyle } from 'srf-viz/util';
import defineMapSurfaceControls, { type MapSurfaceControls } from './MapSurfaceControls.ts';

const NO_MESH = t('srf-map.common.this_map_has_no_faces');
const NO_WEBGL = t('srf-map.map_surface.this_browser_has_no_webgl');
const NO_SPLATS = t('srf-map.common.this_map_has_no_splats');
const NO_WEBGL2 = t('srf-map.map_surface.this_browser_has_no_webgl_2');
const SPLATS_FILL_HELP = t('srf-map.common.changes_fill_holes_of_the_2');
const FILL_HELP = t('srf-map.common.changes_fill_holes_of_the');
const LOADED_FILL_HELP = t('srf-map.common.closes_the_holes_left_in');
type Picker = HTMLElementTagNameMap['srf-viz-topic-picker'];
type ParameterReply = { results?: SrfViz.ParameterResult[] };
type Diagnostics = SrfViz.Messages[10];
/** 토픽 이름: 점 · 면 · 스플랫 노드 (C++ 의 Map3dTopics) */
export type SurfaceOptions = { points?: string; mesh?: string; splats?: string };
export type SurfaceHost = {
  onTopic(name: 'diagnostics', callback: (message: Diagnostics, origin?: string) => void, options: SrfViz.TopicOptions): () => void;
  latest(name: 'map_name'): SrfViz.Messages[2] | undefined;
  latest(name: 'map_list'): SrfViz.Messages[2] & { _maps?: Map<string, SavedMap> } | undefined;
  latest(name: string): SrfViz.Messages[21] | undefined;
  rpc(method: 'map/get_mesh', params: { topic: string }, timeoutMs: number, app?: string): Promise<SrfViz.Messages[24]>;
  rpc(method: 'params/set', params: { node: string; parameters: Record<string, unknown> }, timeoutMs: number, app?: string): Promise<ParameterReply>;
} & Parameters<Picker['start']>[0];
/** 노드가 낸 면은 자기 프레임으로 온다 */
type Faces = BlockMesh & { frame?: string };
type Splats = SplatCloud & { wrong?: string };

let host: SurfaceHost;
let look: ReturnType<typeof pointStyle>;    // 그리는 모양: Points · Boxes · Voxels · Mesh · Splats, 상자 한 변 · 최소 점 수
let points: Picker;  // 고른 점 토픽
let faces: Picker[] = [];     // 고른 면 토픽: [지금 쌓는 면, 불러온 면]
let splatTopic: Picker & { on?: boolean };     // 불러온 스플랫의 토픽
const clouds = new Map<string, Splats>();  // 로봇 꼬리표 → 불러온 스플랫
const splatCounts = new Map<string, number | undefined>();  // 로봇 꼬리표 → 그 로봇의 지도에 있는 스플랫 수
let since = 0;      // Mesh 를 고른 때 (0 = 아니다)
const meshes = new Map<string, [Faces, Faces]>();  // 로봇 꼬리표 → [지금 쌓는 면, 불러온 면]
const asked = new Set<string>();   // 지금 쌓는 면 전체를 달라고 한 로봇의 꼬리표
let listened = 0;          // 지금 쌓는 면을 새로 듣기 시작할 때마다 는다: 앞의 것에 대한 늦은 답을 버리게
let flat = false;   // 면이 있는데 WebGL 이 없어 못 그렸다
let restartFill = () => {};  // 면 토픽이 바뀌면 다른 노드다: 다시 읽는다

function takeMesh(part: 0 | 1, message: SrfViz.Messages[24], origin = '') {
  const here = new Set(host.apps().map((app) => app.origin));
  for (const [old, pair] of meshes) if (old && old !== origin && !here.has(old)) { for (const mesh of pair) mesh.clear(); meshes.delete(old); }  // 떠난 로봇
  const mesh = pairOf(origin)[part];
  if (!mesh.apply(message) && part === 0) getMesh(origin);
  mesh.frame = message.header.frame;
}
function pairOf(origin: string) {
  if (!meshes.has(origin)) meshes.set(origin, [new BlockMesh(), new BlockMesh()]);
  return meshes.get(origin)!;
}
// 지금 쌓는 면은 바뀐 블록만 오므로 처음 · 빠졌을 때는 전체를 받아 온다 (그 노드가 없는 로봇이면 답이 없을 뿐이다: 5 초 뒤에 다시)
async function getMesh(origin: string) {
  const mine = listened, mesh = pairOf(origin)[0];
  const old = () => mine !== listened || meshes.get(origin)?.[0] !== mesh || !since;
  asked.add(origin);
  try {
    await faces[0].ready();  // 구독이 먼저다: 답을 만든 뒤에 바뀐 것을 놓치지 않게
    if (old()) return;
    const whole = await host.rpc('map/get_mesh', { topic: faces[0].topic }, 600000, origin || undefined);  // 오래 걸리는 것은 받는 중일 때뿐이다: 답이 없으면 게이트웨이가 5 초에 알린다
    if (old()) return;
    mesh.frame = whole.header.frame || mesh.frame;
    if (!mesh.applyWhole(whole)) getMesh(origin);
  } catch {
    setTimeout(() => { if (!old()) getMesh(origin); }, 5000);
  }
}
function forget(part: 0 | 1) {
  for (const pair of meshes.values()) pair[part].clear();
  if (part === 0) { asked.clear(); ++listened; }
}
// 면은 Mesh 를 고른 동안만 받는다: 받는 쪽이 있으면 재구성 노드는 면을 만들고 (CPU), 불러온 면은 지도 전체가 메시지 하나 (수십 MB) 로 온다.
//   면이 있는지는 받지 않고 안다: 내는 토픽의 목록 · map_list 의 "mesh" 칸. 모르면 고를 수 있고, 골라서 4 초 안에 안 오면 까닭을 적고 점으로 보인다
function savedMap() {  // 지금 불러온 지도의 map_list 줄 (null = 불러온 것이 없다, undefined = 모른다) — C++ 의 saved_mesh 와 같다
  const name = host.latest('map_name')?.data, list = host.latest('map_list');
  if (name === '') return null;
  if (!list) return undefined;
  if (!list._maps) { try { list._maps = new Map(JSON.parse(list.data).map((map: SavedMap) => [map.name, map])); } catch { list._maps = new Map(); } }
  return list._maps.get(name!);
}
const savedSplats = () => { const map = savedMap(); return map === null ? 0 : map?.splats; };  // 스플랫 수 (0 = 없다, undefined = 모른다)
const savedMesh = () => { const map = savedMap(); return map === null ? false : map?.mesh; };
const hasLoadedFaces = () => savedMesh() === true || [...meshes.values()].some((pair) => pair[1].triangles);
function sync(origin: string) {
  const want = look.style === 'Mesh';
  if (want !== since > 0) {
    since = want ? performance.now() : 0;
    for (const part of [0, 1] as const) { forget(part); faces[part].listen(want); }  // 들고 있던 불러온 면은 listen 안에서 바로 다시 온다
  }
  const none = want ? performance.now() - since > 4000 && savedMesh() !== true && !host.receivingText(faces[1].topic) && ![...meshes.values()].flat().some((mesh) => mesh.triangles) : faces[0].available === false && (faces[1].available === false || savedMesh() === false);
  look.disable('Mesh', flat ? NO_WEBGL : none ? NO_MESH : '');
  // 스플랫도 고른 동안만 받는다 (50 만 개 = 52 MB)
  const splats = look.style === 'Splats';
  const cloud = clouds.get(origin);
  splatCounts.set(origin, cloud && !cloud.empty ? undefined : savedSplats() ?? (cloud ? 0 : undefined));  // 빈 것은 곧 새 것이 온다는 뜻일 때도 있다 (바뀐 지도를 읽는 동안): map_list 가 먼저
  const here = new Set(host.apps().map((app) => app.origin));
  for (const old of splatCounts.keys()) if (old && !here.has(old)) splatCounts.delete(old);  // 떠난 App (다시 켜면 id 가 바뀐다) 의 '모름' 이 남으면 스플랫이 없어도 고를 수 있다
  if (splats !== splatTopic.on) {
    splatTopic.on = splats;
    forgetSplats();
    splatTopic.listen(splats);
    look.tell('');
  }
  look.disable('Splats', [...clouds.values()].some((cloud) => cloud.failed) ? NO_WEBGL2 : [...splatCounts.values()].every((count) => count === 0) ? NO_SPLATS : '');
}
function forgetSplats() {
  for (const cloud of clouds.values()) cloud.clear();
  clouds.clear();
}
function takeSplats(message: SrfViz.Messages[21], origin = '') {
  const here = new Set(host.apps().map((app) => app.origin));
  for (const [old, cloud] of clouds) if (old && old !== origin && !here.has(old)) { cloud.clear(); clouds.delete(old); }  // 떠난 로봇
  if (!clouds.has(origin)) clouds.set(origin, new SplatCloud());
  clouds.get(origin)!.apply(message);
}
const receiving = (what: SrfViz.Said, topic: string, origin: string) => { const text = host.receivingText(topic, origin); return text && t('srf-map.map_surface.receiving', what, text); };
// 불러온 스플랫을 그렸나. 다 오기 전에는 점으로 보이고 몇 % 인지 적는다
function drawLoadedSplats(ctx: CanvasRenderingContext2D, info: SrfViz.View3d, origin: string) {
  const cloud = clouds.get(origin), total = splatCounts.get(origin);
  let ready = false;
  try { ready = Boolean(cloud?.ready()); } catch (error) { cloud!.clear(); cloud!.wrong = (error as Error).message; }
  if (origin === (host.reference() ?? '') || clouds.size < 2) look.tell(cloud?.wrong ? t('srf-map.map_surface.cannot_read_the_splats', cloud.wrong) : cloud?.failed ? '' : receiving(t('srf-map.map_surface.splats_2'), splatTopic.topic, origin) || (total === 0 || ready || cloud?.empty ? '' : t('srf-map.map_surface.receiving_splats_2')));
  const frame = ready && host.frameTransform(cloud!.frame);
  if (frame) drawSplats(ctx, cloud!, info, { frame });
  return Boolean(frame);
}

let controls: MapSurfaceControls;
// 구멍 채우기 고르기 (Style 옆): 노드마다 그 fill_holes (대상 모두에게, 노드가 있을 때만) — 재구성 노드 (지금 쌓는 면) · 스플랫 노드
//   node() = 노드 이름, late() = 노드가 있는 것을 안다 (답이 늦은 것뿐이다). → 칸 · 다른 노드로 바뀌었을 때 부를 것
function nodeFill(label: SrfViz.Said, help: SrfViz.Said, node: () => string, late = () => false) {
  const fills = new Map<string, FillChoice>();  // 로봇 이름 → 그 로봇의 칸 (앱이 [시작] 에서 새 id 로 다시 떠도 고른 값이 남는다)
  let fill = new FillChoice(), turn = 0, error = '';  // turn: 늦게 온 답이 새 값을 덮지 않게
  const control = fillControl(new DocumentFragment(), label, help, pick);
  const show = () => { control.line.hidden = !fill.value; control.render(fill, error); };
  const failures = (replies: SrfViz.TargetReply<ParameterReply>[]) => replies.map(({ origin, value, error: failed }) => {
    const result = value?.results?.[0];
    return result?.successful ? '' : t((tr) => `${host.appLabel(origin) || tr('srf-map.maps.robot_2')}: ${failed?.message || result?.reason || tr('srf-map.common.no_answer')}`);
  }).filter(Boolean).join(' · ');
  const change = (value: string) => ({ node: node(), parameters: { fill_holes: value } });
  async function read() {
    const mine = ++turn, name = node(), origin = host.reference();
    const reply = name ? await host.getParameters(name, ['fill_holes', 'fill_holes_initial']).then((answer) => answer.values, () => null) : null;
    const text = (value: unknown) => (typeof value === 'string' ? value : '');
    if (mine !== turn || (!text(reply?.fill_holes) && late())) return;  // 노드가 있는데 답이 늦은 것이면 그대로 둔다
    const send = fill.read(text(reply?.fill_holes), text(reply?.fill_holes_initial));
    show();
    if (!send) return;
    const failed = await host.rpc('params/set', change(send), 10000, origin || undefined).then((answer) => failures([{ origin, value: answer }]), (e: Error) => failures([{ origin, error: e }]));
    if (mine !== turn) return;
    error = failed;
    read();
  }
  async function pick(want: string) {
    const mine = ++turn;
    fill.picked = want;
    error = '';
    control.busy(true);
    const replies = await host.rpcTargets<ParameterReply>('params/set', change(want));
    control.busy(false);
    if (mine !== turn) return;  // 그 사이 로봇이 바뀌었다
    error = failures(replies);
    if (!error) fill.value = want;  // 받았다. 거절됐으면 옛 값
    show();
    read();
  }
  const restart = () => {
    const name = nameOf(host.reference());
    if (!fills.has(name)) fills.set(name, new FillChoice());
    fill = fills.get(name)!;
    fill.value = error = '';
    control.reset();
    show();
    read();
  };
  window.addEventListener('app-reference', restart);
  setInterval(() => { if (controls.shown) read(); }, 5000);  // 다른 화면이 바꾼 것 · 늦게 붙은 노드
  restart();
  return { line: control.line, again() { fills.clear(); restart(); } };
}

// 불러온 면에 남은 구멍을 이 화면에서 메운다 (주소의 fill.로봇)
const nameOf = (origin?: string) => String(origin ?? '').split('#')[0];
const loadedFill = (origin: string) => (diameterOf(host.router.getSearchParams().get('fill.' + nameOf(origin)) ?? '') as { value?: string }).value;  // 없으면 저장된 그대로
function loadedFillChooser() {
  const control = fillControl(new DocumentFragment(), t('srf-map.map_surface.fill_holes_of_the_loaded'), LOADED_FILL_HELP, (value) => { host.router.replaceUpsertSearchParam({ ['fill.' + nameOf(host.reference())]: value === 'none' ? [] : [value] }); show(); });
  const loaded = new FillChoice();
  loaded.full = false;
  const show = () => {
    for (const [origin, pair] of meshes) pair[1].fill(Number(loadedFill(origin) ?? 0));
    const mesh = (meshes.get(host.reference() ?? '') ?? meshes.get(''))?.[1];
    loaded.value = loadedFill(host.reference()) ?? 'none';
    control.line.hidden = !hasLoadedFaces();
    control.render(loaded, loaded.value === 'none' || !mesh?.triangles ? '' : mesh.holes === null ? t('srf-map.map_surface.filling') : t('srf-map.map_surface.filled_2', mesh.holes));
  };
  window.addEventListener('app-reference', () => { control.reset(); show(); });
  setInterval(show, 500);
  show();
  return control.line;
}

// 노드의 진단 "<노드>: <what>" 에 온 글 그대로 (1 초마다): 탈이 났거나 (level > 0) 만드는 중일 때만 — 기다린다 · 다 만들었다 · 꺼짐, 3 초 넘게 소식이 없으면 감춘다
//   스플랫 = 얼마나 만들었나 (스플랫 노드), 3D 지도 = cpu 로 바뀌었다 … (재구성 노드)
function nodeStatus(node: 0 | 1, what: string, label: SrfViz.Said, nodeOf: () => string) {
  const told = new Map<string, { message: string; level: number; at: number }>();  // 로봇 꼬리표 → { message, level, at }
  const show = () => {
    const one = told.get(host.reference() ?? '') ?? (host.reference() ? null : [...told.values()].at(-1));
    const shown = one && (one.level > 0 || one.message.startsWith('building: ')) && performance.now() - one.at <= 3000;
    controls.showStatus(node, shown ? t((tr) => tr(label) + ' ' + one.message.replace(/^[^:]+/, (head) => tr(head))) : '');  // 글 = "무엇: 자세한 것"
  };
  host.onTopic('diagnostics', (message, origin = '') => {
    const status = message.status.find((one) => one.name === nodeOf() + ': ' + what);
    if (status) { told.set(origin, { message: status.message, level: status.level, at: performance.now() }); show(); }
  }, { allOrigins: true });
  window.addEventListener('app-reference', show);
  setInterval(show, 1000);
  show();
}

function draw3d(ctx: CanvasRenderingContext2D, info: SrfViz.View3d, part: 0 | 1) {
  const origin = info.app ?? '';
  sync(origin);
  if (since && !part && !asked.has(origin)) { pairOf(origin)[0].waitWhole(); getMesh(origin); }
  if (since && part && origin === (host.reference() ?? '')) look.tell(receiving(t('srf-map.map_surface.loaded_faces_2'), faces[1].topic, origin));
  const mesh = look.style === 'Mesh' && meshes.get(origin)?.[part];
  if (mesh && mesh.triangles) {
    const at = host.frameTransform(mesh.frame!);
    if (!at) return;
    flat = !drawMesh(ctx, mesh, info, { frame: at });
    if (!flat) return;
  }
  if (part && look.style === 'Splats' && drawLoadedSplats(ctx, info, origin)) return;
  // 불러온 지도: map_server 가 내는 map_surface_loaded 가 있으면 그것 전부. 없거나 비었으면 map_surface 안의 표시된 점
  const loaded = part ? host.latest('map_surface_loaded') : undefined;
  const whole = loaded && loaded.width * loaded.height > 0;
  const cloud = whole ? loaded : host.latest(points.topic);
  if (!cloud || !cloud.fields) return;
  const surface = decodeCloud(cloud)?.[whole ? 0 : part];
  const frame = host.frameTransform(cloud.header.frame);
  if (!surface || !surface.count || !frame || info.width < 2 || info.height < 2) return;
  // 그래픽카드 (WebGL) 로: 실제 색 그대로. 못 쓰면 아래 CPU 길 (점만. 색을 채널마다 4 비트로 묶어 같은 색끼리 칠한다)
  // 24 px·m ≈ 화면에서 2.5 cm: 2 cm 칸의 점끼리 맞닿아 면처럼 보인다 (전에는 4 px 까지라 가까이 가면 벌어졌다). 칸이 다르면 [점 크기] 로
  const drawn = info.drawPoints({ key: 'map_surface' + part, ...surface, frame, size: [24, 1.5, 60], style: look.style, boxSize: look.boxSize, minPoints: look.minPoints });
  if (typeof drawn === 'object' && drawn.size) look.actual(drawn.size, String(part));
  if (drawn) return;
  const camera = info.camera;
  const c0 = Math.cos(frame.yaw), s0 = Math.sin(frame.yaw);
  const cyw = Math.cos(camera.yaw), syw = Math.sin(camera.yaw), cyp = Math.cos(camera.pitch), syp = Math.sin(camera.pitch);
  const scaleBase = Math.min(info.width, info.height) * 0.95;  // 지도 점 (map.ts) 과 같은 투영
  const paths = new Map<number, Path2D>();
  const { xyz, color, count } = surface;
  for (let i = 0; i < count; ++i) {
    const px0 = xyz[i * 3], py0 = xyz[i * 3 + 1], z = xyz[i * 3 + 2];
    const dx = frame.x + c0 * px0 - s0 * py0 - camera.tx, dy = frame.y + s0 * px0 + c0 * py0 - camera.ty;
    const rx = cyw * dx + syw * dy, ry = -syw * dx + cyw * dy;
    const depth = ry * syp - z * cyp + camera.distance;
    if (depth <= 0.08) continue;
    const scale = scaleBase / depth;
    const size = Math.max(1.5, Math.min(4, 14 / depth));
    const key = ((color[i * 3] >> 4) << 8) | (color[i * 3 + 1] & 0xf0) | (color[i * 3 + 2] >> 4);
    let path = paths.get(key);
    if (!path) paths.set(key, (path = new Path2D()));
    path.rect(info.width * 0.5 + rx * scale - size * 0.5, info.height * 0.56 - (ry * cyp + z * syp) * scale - size * 0.5, size, size);
  }
  for (const [key, path] of paths) {
    ctx.fillStyle = '#' + key.toString(16).padStart(3, '0');
    ctx.fill(path);
  }
}

export function init(viewerHost: SurfaceHost, options: SurfaceOptions = {}) {
  host = viewerHost;
  controls = document.createElement(defineMapSurfaceControls(window)) as MapSurfaceControls;
  look = pointStyle(controls.look = new DocumentFragment(), 'surface', ['Points', 'Boxes', 'Voxels', 'Mesh', 'Splats']);
  const pick = (choice: Parameters<Picker['start']>[1]) => { const picker = document.createElement('srf-viz-topic-picker'); picker.start(host, choice); controls.topics.push(picker); return picker; };
  points = pick({ label: t('srf-map.common.points'), type: 'sensor_msgs/PointCloud2', kind: 21, topic: options.points || 'map_surface', key: 'map.points', qos: 'latched', onMessage() {} });
  const mesh = (part: 0 | 1, label: SrfViz.Said, topic: string, key: string, qos: string) => pick({ label, type: 'srf_msgs/Mesh', kind: 24, topic, key, qos, allOrigins: true, listening: false, watch: true,
    onMessage: (message, origin) => takeMesh(part, message, origin), onChange: () => { forget(part); if (part === 0) restartFill(); } });
  faces = [mesh(0, t('srf-map.map_surface.faces'), options.mesh || 'point_cloud_reconstruction/mesh', 'map.mesh', 'keep_all'), mesh(1, t('srf-map.map_surface.loaded_faces'), 'map_mesh_loaded', 'map.mesh_loaded', 'latched')];
  splatTopic = pick({ label: t('srf-map.map_surface.loaded_splats'), type: 'sensor_msgs/PointCloud2', kind: 21, topic: 'map_splats_loaded', key: 'map.splats', qos: 'latched', allOrigins: true, listening: false, onMessage: takeSplats, onChange: forgetSplats });
  splatTopic.on = false;
  const liveNode = () => faces[0].topic.slice(0, Math.max(0, faces[0].topic.lastIndexOf('/')));
  const splatsNode = () => options.splats || 'gaussian_splatting';
  const building = nodeFill(t('srf-map.map_surface.fill_holes'), FILL_HELP, liveNode, () => faces[0].available === true);
  restartFill = building.again;
  controls.fills = [building.line, loadedFillChooser(), nodeFill(t('srf-map.map_surface.fill_holes_of_the_splats'), SPLATS_FILL_HELP, splatsNode).line];
  nodeStatus(0, '3D map', t('srf-map.common.3d_map'), liveNode);
  nodeStatus(1, 'splats', t('srf-map.map_surface.splats'), splatsNode);
  host.addSceneControl(controls, '3d');
  // 둘을 따로 켜고 끈다 (불러온 지도 위에서 지금 보는 것이 겹쳐 안 보일 때) — 화면 위 단추줄 (tool) 에도 둔다
  host.addOverlay({ key: 'map_surface', topics: ['map_surface'], label: t('srf-map.map_surface.map_surface_live_being_built'), tool: t('srf-map.map_surface.live_3d'), color: '#d78c3c', order: 20, mapLayer: true, draw2d() {}, draw3d: (ctx, info) => draw3d(ctx, info, 0) });
  host.addOverlay({ key: 'map_surface_loaded', topics: ['map_surface_loaded'], label: t('srf-map.map_surface.map_surface_loaded_saved_map'), tool: t('srf-map.map_surface.loaded_3d'), color: '#8c8c8c', order: 19, mapLayer: true, draw2d() {}, draw3d: (ctx, info) => draw3d(ctx, info, 1) });
}
