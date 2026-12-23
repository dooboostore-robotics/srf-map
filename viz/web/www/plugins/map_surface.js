// 3D 지도: 점 (sensor_msgs/PointCloud2 — 전체 지도의 표면 점 + 색, map 좌표) 과 면 (nvblox_msgs/Mesh) 을 3D 탭에 점 · 상자 · 면으로 그린다.
//   지금 쌓은 것: map_surface · point_cloud_reconstruction/mesh (화면에서 다른 토픽을 고를 수 있다) — 불러온 지도: map_surface_loaded · map_mesh_loaded (map_server)
import { BlockMesh, drawMesh } from '../mesh3d.js';
import { decodeCloud } from '../points3d.js';
import { topicPicker } from './topic_picker.js';
import { FillChoice, diameterOf, fillControl } from './fill_choice.js';
import { element, pointStyle } from './util.js';

const NO_MESH = '이 지도에는 면이 없다 — cartographer 의 map_surface_topic (또는 map_mesh_memory_mb) 을 켜고 다시 저장하면 생긴다';
const NO_WEBGL = '이 브라우저는 WebGL 을 못 써서 면을 점으로 그린다 — 브라우저의 그래픽 가속을 켠다';
const FILL_HELP = '보기만 바뀐다 — 저장과 2D 지도는 그대로 (저장할 때의 채우기는 SLAM / Map 패널). 지금 쌓는 면은 노드의 fill_holes 를 바꾸고, 불러온 지도는 채운 조각 가운데 이 지름까지만 보인다 (이어진 구멍들은 하나로 재므로 어림이다). 노드가 없으면 이 화면에서만 바뀌고, 고른 값은 노드가 생길 때 보낸다';
let host = null;
let look = null;    // 그리는 모양: Points · Boxes · Mesh, 상자 한 변
let points = null;  // 고른 점 토픽
let faces = [];     // 고른 면 토픽: [지금 쌓는 면, 불러온 면]
let since = 0;      // Mesh 를 고른 때 (0 = 아니다)
const meshes = new Map();  // 로봇 꼬리표 → [지금 쌓는 면, 불러온 면]
const asked = new Map();   // '무엇 로봇' → 전체 면을 다시 달라고 한 때
let flat = false;   // 면이 있는데 WebGL 이 없어 못 그렸다
let fill = new FillChoice();  // 구멍 채우기 칸 (기준 ★ 의 재구성 노드)
const fills = new Map();      // 로봇 이름 → 그 로봇의 칸 (앱이 [시작] 에서 새 id 로 다시 떠도 고른 값이 남는다)
let restartFill = () => {};  // 로봇 · 면 토픽이 바뀌면 다른 노드다: 다시 읽는다

function takeMesh(part, message, origin = '') {
  const here = new Set(host.robots().map((robot) => robot.origin));
  for (const [old, pair] of meshes) if (old && old !== origin && !here.has(old)) { for (const mesh of pair) mesh.clear(); meshes.delete(old); }  // 떠난 로봇
  if (!meshes.has(origin)) meshes.set(origin, [new BlockMesh(), new BlockMesh()]);
  const mesh = meshes.get(origin)[part];
  if (!mesh.apply(message)) resend(part, origin);
  mesh.frame = message.header.frame;
}
// 바뀐 블록만, 여러 장으로 나뉘어 오므로 처음 · 빠졌을 때는 전체를 달라고 한다 (그 노드가 없는 로봇이면 답이 없을 뿐이다)
function resend(part, origin) {
  const key = part + ' ' + origin;
  if (performance.now() - (asked.get(key) ?? -Infinity) < 5000) return;
  asked.set(key, performance.now());
  host.rpc('map/resend_mesh', { topic: faces[part].topic }, 10000, origin || undefined).catch(() => {});
}
function forget(part) {
  for (const pair of meshes.values()) pair[part].clear();
  for (const key of asked.keys()) if (key.startsWith(part + ' ')) asked.delete(key);
}
// 면은 Mesh 를 고른 동안만 받는다: 받는 쪽이 있으면 재구성 노드는 면을 만들고 (CPU), map_server 는 지도의 면 전체 (수십 MB) 를 보낸다.
//   면이 있는지는 받지 않고 안다: 내는 토픽의 목록 · map_list 의 "mesh" 칸. 모르면 고를 수 있고, 골라서 4 초 안에 안 오면 까닭을 적고 점으로 보인다
function savedMap() {  // 지금 불러온 지도의 map_list 줄 (null = 불러온 것이 없다, undefined = 모른다) — C++ 의 saved_mesh 와 같다
  const name = host.latest('map_name')?.data, list = host.latest('map_list');
  if (name === '') return null;
  if (!list) return undefined;
  if (!list._maps) { try { list._maps = new Map(JSON.parse(list.data).map((map) => [map.name, map])); } catch { list._maps = new Map(); } }
  return list._maps.get(name);
}
const savedMesh = () => { const map = savedMap(); return map === null ? false : map?.mesh; };
const hasLoadedFaces = () => savedMesh() === true || [...meshes.values()].some((pair) => pair[1].triangles);
function sync() {
  const want = look.style === 'Mesh';
  if (want !== since > 0) {
    since = want ? performance.now() : 0;
    for (const part of [0, 1]) { faces[part].listen(want); forget(part); }
  }
  const none = want ? performance.now() - since > 4000 && savedMesh() !== true && ![...meshes.values()].flat().some((mesh) => mesh.triangles) : faces[0].available === false && (faces[1].available === false || savedMesh() === false);
  look.disable('Mesh', flat ? NO_WEBGL : none ? NO_MESH : '');
}

// 구멍 채우기 고르기 (Style 옆): 지금 쌓는 면 = 재구성 노드의 fill_holes (대상 모두에게), 불러온 면 = 채운 조각 (알파에 지름이 적혀 온다) 을 어디까지 그릴지
function fillChooser(parent) {
  let turn = 0;  // 늦게 온 답이 새 값을 덮지 않게
  let error = '', loadedCount = 0, loadedAt = 0;
  const control = fillControl(parent, '구멍 채우기', FILL_HELP, pick);
  control.line.hidden = true;
  const robot = () => String(host.reference() ?? '').split('#')[0];
  const node = () => faces[0].topic.slice(0, Math.max(0, faces[0].topic.lastIndexOf('/')));
  const loaded = () => (meshes.get(host.reference() ?? '') ?? meshes.get(''))?.[1];
  const show = () => {
    const map = savedMap(), mesh = loaded(), triangles = mesh?.triangles ?? 0;
    if (triangles !== loadedCount) loadedCount = triangles, loadedAt = performance.now();
    // 지도에 적힌 것이 먼저. 적혀 있지 않으면 받은 면에서: 채운 면이 하나라도 왔거나, 다 왔는데 (2 초 조용하다) 없다
    const filled = map?.mesh === false ? undefined : map?.filled ?? (mesh?.filled ? true : triangles && performance.now() - loadedAt > 2000 ? false : undefined);
    fill.saved = { filled, value: map?.fill_holes ?? '' };
    fill.sizes = mesh?.sizes ?? false;
    control.line.hidden = !fill.node && !hasLoadedFaces();
    control.render(fill, error || fill.facesText(mesh?.filled, triangles), error ? '' : fill.savedText());
  };
  const failures = (replies) => replies.map(({ origin, value, error: failed }) => {
    const result = value?.results?.[0];
    return result?.successful ? '' : `${host.robotLabel(origin) || 'robot'}: ${failed?.message || result?.reason || '답이 없다'}`;
  }).filter(Boolean).join(' · ');
  const change = (value) => ({ node: node(), parameters: { fill_holes: value } });
  async function read() {
    const mine = ++turn, name = node(), origin = host.reference();
    const reply = name ? await host.getParameters(name, ['fill_holes', 'fill_holes_initial']).then((answer) => answer.values, () => null) : null;
    const text = (value) => (typeof value === 'string' ? value : '');
    if (mine !== turn || (!text(reply?.fill_holes) && faces[0].available === true)) return;  // 노드가 있는데 답이 늦은 것이면 그대로 둔다
    const send = fill.read(text(reply?.fill_holes), text(reply?.fill_holes_initial));
    show();
    if (!send) return;
    const failed = await host.rpc('params/set', change(send), 10000, origin || undefined).then((answer) => failures([{ origin, value: answer }]), (e) => failures([{ origin, error: e }]));
    if (mine !== turn) return;
    error = failed;
    read();
  }
  async function pick(want) {
    const mine = ++turn;
    fill.picked = want;
    host.urlState.set('fill.' + robot(), want === 'full' ? null : want);
    error = '';
    if (!fill.node) { show(); read(); return; }  // 화면만. 그 사이 노드가 생겼으면 read 가 보낸다
    control.busy(true);
    const replies = await host.rpcTargets('params/set', change(want));
    control.busy(false);
    if (mine !== turn) return;  // 그 사이 로봇이 바뀌었다
    error = failures(replies);
    if (!error) fill.node = want;  // 받았다. 거절됐으면 옛 값
    show();
    read();
  }
  restartFill = () => {
    const name = robot(), kept = host.urlState.get('fill.' + name) ?? '';
    if (!fills.has(name)) fills.set(name, new FillChoice()), fills.get(name).opened = kept === 'none' ? kept : diameterOf(kept).value ?? '';
    fill = fills.get(name);
    fill.node = error = '';
    control.reset();
    show();
    read();
  };
  window.addEventListener('robot-focus', restartFill);
  setInterval(show, 500);
  setInterval(() => { if (parent.offsetParent !== null) read(); }, 5000);  // 다른 화면이 바꾼 것 · 늦게 붙은 노드
  restartFill();
}

function draw3d(ctx, info, part) {
  const origin = info.robot ?? '';
  sync();
  if (since && !asked.has(part + ' ' + origin)) resend(part, origin);
  const mesh = look.style === 'Mesh' && meshes.get(origin)?.[part];
  if (mesh && mesh.triangles) {
    const at = host.frameTransform(mesh.frame);
    if (!at) return;
    flat = !drawMesh(ctx, mesh, info, { frame: at, loadedFilled: fill.limit() });
    if (!flat) return;
  }
  // 불러온 지도: map_server 가 내는 map_surface_loaded 가 있으면 그것 전부. 없거나 비었으면 map_surface 안의 표시된 점
  const loaded = part && host.latest('map_surface_loaded');
  const whole = loaded && loaded.width * loaded.height > 0;
  const cloud = whole ? loaded : host.latest(points.topic);
  if (!cloud || !cloud.fields) return;
  const surface = decodeCloud(cloud)?.[whole ? 0 : part];
  const frame = host.frameTransform(cloud.header.frame);
  if (!surface || !surface.count || !frame || info.width < 2 || info.height < 2) return;
  // 그래픽카드 (WebGL) 로: 실제 색 그대로. 못 쓰면 아래 CPU 길 (점만. 색을 채널마다 4 비트로 묶어 같은 색끼리 칠한다)
  // 24 px·m ≈ 화면에서 2.5 cm: 2 cm 칸의 점끼리 맞닿아 면처럼 보인다 (전에는 4 px 까지라 가까이 가면 벌어졌다). 칸이 다르면 [점 크기] 로
  const drawn = info.drawPoints?.({ key: 'map_surface' + part, ...surface, frame, size: [24, 1.5, 60], style: look.style, boxSize: look.boxSize });
  if (drawn?.size) look.actual(drawn.size);
  if (drawn) return;
  const camera = info.camera;
  const c0 = Math.cos(frame.yaw), s0 = Math.sin(frame.yaw);
  const cyw = Math.cos(camera.yaw), syw = Math.sin(camera.yaw), cyp = Math.cos(camera.pitch), syp = Math.sin(camera.pitch);
  const scaleBase = Math.min(info.width, info.height) * 0.95;  // 지도 점 (map.js) 과 같은 투영
  const paths = new Map();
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

export function init(viewerHost, options = {}) {
  host = viewerHost;
  const controls = element('span', '', '3D 지도 ');
  controls.style.cssText = 'display:inline-flex;flex-wrap:wrap;justify-content:flex-end;align-items:center;gap:6px';
  look = pointStyle(controls, 'surface', ['Points', 'Boxes', 'Mesh']);
  const holes = element('span');
  controls.append(holes);
  const topics = element('details'), box = element('div', 'view-map-note');
  topics.append(element('summary', '', '토픽'), box);
  box.style.cssText = 'width:min(360px, 80vw);padding:6px 0';
  controls.append(topics);
  points = topicPicker(box, host, { label: '점', type: 'sensor_msgs/PointCloud2', kind: 21, topic: options.points || 'map_surface', key: 'map.points', qos: 'latched', onMessage() {} });
  const mesh = (part, label, topic, key) => topicPicker(box, host, { label, type: 'nvblox_msgs/Mesh', kind: 24, topic, key, qos: 'keep_all', allOrigins: true, listening: false, watch: true,
    onMessage: (message, origin) => takeMesh(part, message, origin), onChange: () => { forget(part); if (part === 0) { fills.clear(); restartFill(); } } });
  faces = [mesh(0, '면', options.mesh || 'point_cloud_reconstruction/mesh', 'map.mesh'), mesh(1, '불러온 면', 'map_mesh_loaded', 'map.mesh_loaded')];
  host.addSceneControl(controls, '3d');
  fillChooser(holes);
  // 둘을 따로 켜고 끈다 (불러온 지도 위에서 지금 보는 것이 겹쳐 안 보일 때) — 화면 위 단추줄 (tool) 에도 둔다
  host.addOverlay({ key: 'map_surface', topics: ['map_surface'], label: 'Map surface — live (지금 쌓은 것)', tool: 'Live 3D', color: '#d78c3c', order: 20, mapLayer: true, draw2d() {}, draw3d: (ctx, info) => draw3d(ctx, info, 0) });
  host.addOverlay({ key: 'map_surface_loaded', topics: ['map_surface_loaded'], label: 'Map surface — loaded (불러온 지도)', tool: 'Loaded 3D', color: '#8c8c8c', order: 19, mapLayer: true, draw2d() {}, draw3d: (ctx, info) => draw3d(ctx, info, 1) });
}
