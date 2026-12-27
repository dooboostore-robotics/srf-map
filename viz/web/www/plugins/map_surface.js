// 3D 지도: 점 (sensor_msgs/PointCloud2 — 전체 지도의 표면 점 + 색, map 좌표) · 면 (nvblox_msgs/Mesh) · 불러온 가우시안 스플랫 (PointCloud2) 을 3D 탭에 점 · 상자 · voxel · 면 · 스플랫으로 그린다.
//   지금 쌓은 것: map_surface · point_cloud_reconstruction/mesh (화면에서 다른 토픽을 고를 수 있다) — 불러온 지도: map_surface_loaded · map_mesh_loaded · map_splats_loaded (map_server)
import { say, t, tr } from '../i18n.js';
import { BlockMesh, drawMesh } from '../mesh3d.js';
import { decodeCloud } from '../points3d.js';
import { SplatCloud, drawSplats } from '../splats3d.js';
import { FillChoice, diameterOf, fillControl } from './fill_choice.js';
import { element, pointStyle } from './util.js';

const NO_MESH = t('srf-map.common.this_map_has_no_faces');
const NO_WEBGL = t('srf-map.map_surface.this_browser_has_no_webgl');
const NO_SPLATS = t('srf-map.common.this_map_has_no_splats');
const NO_WEBGL2 = t('srf-map.map_surface.this_browser_has_no_webgl_2');
const SPLATS_FILL_HELP = t('srf-map.common.changes_fill_holes_of_the_2');
const FILL_HELP = t('srf-map.common.changes_fill_holes_of_the');
const LOADED_FILL_HELP = t('srf-map.common.closes_the_holes_left_in');
let host = null;
let look = null;    // 그리는 모양: Points · Boxes · Voxels · Mesh · Splats, 상자 한 변 · 최소 점 수
let points = null;  // 고른 점 토픽
let faces = [];     // 고른 면 토픽: [지금 쌓는 면, 불러온 면]
let splatTopic = null;     // 불러온 스플랫의 토픽
const clouds = new Map();  // 로봇 꼬리표 → 불러온 스플랫
const splatCounts = new Map();  // 로봇 꼬리표 → 그 로봇의 지도에 있는 스플랫 수
let since = 0;      // Mesh 를 고른 때 (0 = 아니다)
const meshes = new Map();  // 로봇 꼬리표 → [지금 쌓는 면, 불러온 면]
const asked = new Set();   // 지금 쌓는 면 전체를 달라고 한 로봇의 꼬리표
let listened = 0;          // 지금 쌓는 면을 새로 듣기 시작할 때마다 는다: 앞의 것에 대한 늦은 답을 버리게
let flat = false;   // 면이 있는데 WebGL 이 없어 못 그렸다
let restartFill = () => {};  // 면 토픽이 바뀌면 다른 노드다: 다시 읽는다

function takeMesh(part, message, origin = '') {
  const here = new Set(host.apps().map((app) => app.origin));
  for (const [old, pair] of meshes) if (old && old !== origin && !here.has(old)) { for (const mesh of pair) mesh.clear(); meshes.delete(old); }  // 떠난 로봇
  const mesh = pairOf(origin)[part];
  if (!mesh.apply(message) && part === 0) getMesh(origin);
  mesh.frame = message.header.frame;
}
function pairOf(origin) {
  if (!meshes.has(origin)) meshes.set(origin, [new BlockMesh(), new BlockMesh()]);
  return meshes.get(origin);
}
// 지금 쌓는 면은 바뀐 블록만 오므로 처음 · 빠졌을 때는 전체를 받아 온다 (그 노드가 없는 로봇이면 답이 없을 뿐이다: 5 초 뒤에 다시)
async function getMesh(origin) {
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
function forget(part) {
  for (const pair of meshes.values()) pair[part].clear();
  if (part === 0) { asked.clear(); ++listened; }
}
// 면은 Mesh 를 고른 동안만 받는다: 받는 쪽이 있으면 재구성 노드는 면을 만들고 (CPU), 불러온 면은 지도 전체가 메시지 하나 (수십 MB) 로 온다.
//   면이 있는지는 받지 않고 안다: 내는 토픽의 목록 · map_list 의 "mesh" 칸. 모르면 고를 수 있고, 골라서 4 초 안에 안 오면 까닭을 적고 점으로 보인다
function savedMap() {  // 지금 불러온 지도의 map_list 줄 (null = 불러온 것이 없다, undefined = 모른다) — C++ 의 saved_mesh 와 같다
  const name = host.latest('map_name')?.data, list = host.latest('map_list');
  if (name === '') return null;
  if (!list) return undefined;
  if (!list._maps) { try { list._maps = new Map(JSON.parse(list.data).map((map) => [map.name, map])); } catch { list._maps = new Map(); } }
  return list._maps.get(name);
}
const savedSplats = () => { const map = savedMap(); return map === null ? 0 : map?.splats; };  // 스플랫 수 (0 = 없다, undefined = 모른다)
const savedMesh = () => { const map = savedMap(); return map === null ? false : map?.mesh; };
const hasLoadedFaces = () => savedMesh() === true || [...meshes.values()].some((pair) => pair[1].triangles);
function sync(origin) {
  const want = look.style === 'Mesh';
  if (want !== since > 0) {
    since = want ? performance.now() : 0;
    for (const part of [0, 1]) { forget(part); faces[part].listen(want); }  // 들고 있던 불러온 면은 listen 안에서 바로 다시 온다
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
function takeSplats(message, origin = '') {
  const here = new Set(host.apps().map((app) => app.origin));
  for (const [old, cloud] of clouds) if (old && old !== origin && !here.has(old)) { cloud.clear(); clouds.delete(old); }  // 떠난 로봇
  if (!clouds.has(origin)) clouds.set(origin, new SplatCloud());
  clouds.get(origin).apply(message);
}
const receiving = (what, topic, origin) => { const text = host.receivingText(topic, origin); return text && t('srf-map.map_surface.receiving', what, text); };
// 불러온 스플랫을 그렸나. 다 오기 전에는 점으로 보이고 몇 % 인지 적는다
function drawLoadedSplats(ctx, info, origin) {
  const cloud = clouds.get(origin), total = splatCounts.get(origin);
  let ready = false;
  try { ready = Boolean(cloud?.ready()); } catch (error) { cloud.clear(); cloud.wrong = error.message; }
  if (origin === (host.reference() ?? '') || clouds.size < 2) look.tell(cloud?.wrong ? t('srf-map.map_surface.cannot_read_the_splats', cloud.wrong) : cloud?.failed ? '' : receiving(t('srf-map.map_surface.splats_2'), splatTopic.topic, origin) || (total === 0 || ready || cloud?.empty ? '' : t('srf-map.map_surface.receiving_splats_2')));
  const frame = ready && host.frameTransform(cloud.frame);
  if (frame) drawSplats(ctx, cloud, info, { frame });
  return Boolean(frame);
}

// 구멍 채우기 고르기 (Style 옆): 노드마다 그 fill_holes (대상 모두에게, 노드가 있을 때만) — 재구성 노드 (지금 쌓는 면) · 스플랫 노드
//   node() = 노드 이름, late() = 노드가 있는 것을 안다 (답이 늦은 것뿐이다). → 다른 노드로 바뀌었을 때 부를 것
function nodeFill(parent, label, help, node, late = () => false) {
  const fills = new Map();  // 로봇 이름 → 그 로봇의 칸 (앱이 [시작] 에서 새 id 로 다시 떠도 고른 값이 남는다)
  let fill = new FillChoice(), turn = 0, error = '';  // turn: 늦게 온 답이 새 값을 덮지 않게
  const control = fillControl(parent, label, help, pick);
  const show = () => { control.line.hidden = !fill.value; control.render(fill, error); };
  const failures = (replies) => replies.map(({ origin, value, error: failed }) => {
    const result = value?.results?.[0];
    return result?.successful ? '' : t((tr) => `${host.appLabel(origin) || tr('srf-map.maps.robot_2')}: ${failed?.message || result?.reason || tr('srf-map.common.no_answer')}`);
  }).filter(Boolean).join(' · ');
  const change = (value) => ({ node: node(), parameters: { fill_holes: value } });
  async function read() {
    const mine = ++turn, name = node(), origin = host.reference();
    const reply = name ? await host.getParameters(name, ['fill_holes', 'fill_holes_initial']).then((answer) => answer.values, () => null) : null;
    const text = (value) => (typeof value === 'string' ? value : '');
    if (mine !== turn || (!text(reply?.fill_holes) && late())) return;  // 노드가 있는데 답이 늦은 것이면 그대로 둔다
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
    error = '';
    control.busy(true);
    const replies = await host.rpcTargets('params/set', change(want));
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
    fill = fills.get(name);
    fill.value = error = '';
    control.reset();
    show();
    read();
  };
  window.addEventListener('app-reference', restart);
  setInterval(() => { if (parent.offsetParent !== null) read(); }, 5000);  // 다른 화면이 바꾼 것 · 늦게 붙은 노드
  restart();
  return () => { fills.clear(); restart(); };
}

// 불러온 면에 남은 구멍을 이 화면에서 메운다 (주소의 fill.로봇)
const nameOf = (origin) => String(origin ?? '').split('#')[0];
const loadedFill = (origin) => diameterOf(host.router.getSearchParams().get('fill.' + nameOf(origin)) ?? '').value;  // 없으면 저장된 그대로
function loadedFillChooser(parent) {
  const control = fillControl(parent, t('srf-map.map_surface.fill_holes_of_the_loaded'), LOADED_FILL_HELP, (value) => { host.router.replaceUpsertSearchParam({ ['fill.' + nameOf(host.reference())]: value === 'none' ? [] : [value] }); show(); });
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
}

// 노드의 진단 "<노드>: <what>" 에 온 글 그대로 (1 초마다): 탈이 났거나 (level > 0) 만드는 중일 때만 — 기다린다 · 다 만들었다 · 꺼짐, 3 초 넘게 소식이 없으면 감춘다
//   스플랫 = 얼마나 만들었나 (스플랫 노드), 3D 지도 = cpu 로 바뀌었다 … (재구성 노드)
function nodeStatus(parent, what, label, title, nodeOf) {
  const text = element('span', 'value'), told = new Map();  // 로봇 꼬리표 → { message, level, at }
  say(text, title, 'title');
  parent.append(text);
  const show = () => {
    const one = told.get(host.reference() ?? '') ?? (host.reference() ? null : [...told.values()].at(-1));
    text.hidden = !(one?.level > 0 || one?.message.startsWith('building: ')) || performance.now() - one.at > 3000;
    if (!text.hidden) say(text, t((tr) => tr(label) + ' ' + one.message.replace(/^[^:]+/, (head) => tr(head))));  // 글 = "무엇: 자세한 것"
  };
  host.onTopic('diagnostics', (message, origin = '') => {
    const status = message.status.find((one) => one.name === nodeOf() + ': ' + what);
    if (status) { told.set(origin, { message: status.message, level: status.level, at: performance.now() }); show(); }
  }, { allOrigins: true });
  window.addEventListener('app-reference', show);
  setInterval(show, 1000);
  show();
}

function draw3d(ctx, info, part) {
  const origin = info.app ?? '';
  sync(origin);
  if (since && !part && !asked.has(origin)) { pairOf(origin)[0].waitWhole(); getMesh(origin); }
  if (since && part && origin === (host.reference() ?? '')) look.tell(receiving(t('srf-map.map_surface.loaded_faces_2'), faces[1].topic, origin));
  const mesh = look.style === 'Mesh' && meshes.get(origin)?.[part];
  if (mesh && mesh.triangles) {
    const at = host.frameTransform(mesh.frame);
    if (!at) return;
    flat = !drawMesh(ctx, mesh, info, { frame: at });
    if (!flat) return;
  }
  if (part && look.style === 'Splats' && drawLoadedSplats(ctx, info, origin)) return;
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
  const drawn = info.drawPoints?.({ key: 'map_surface' + part, ...surface, frame, size: [24, 1.5, 60], style: look.style, boxSize: look.boxSize, minPoints: look.minPoints });
  if (drawn?.size) look.actual(drawn.size, part);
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
  const controls = element('span', '', t((tr) => `${tr('srf-map.common.3d_map')} `));
  controls.style.cssText = 'display:inline-flex;flex-wrap:wrap;justify-content:flex-end;align-items:center;gap:6px';
  look = pointStyle(controls, 'surface', ['Points', 'Boxes', 'Voxels', 'Mesh', 'Splats']);
  const holes = element('span');
  controls.append(holes);
  const topics = element('details'), box = element('div', 'view-map-note');
  topics.append(element('summary', '', t('srf-map.map_surface.topics')), box);
  box.style.cssText = 'width:min(360px, 80vw);padding:6px 0';
  controls.append(topics);
  const pick = (choice) => { const picker = document.createElement('srf-topic-picker'); picker.start(host, choice); box.append(picker); return picker; };
  points = pick({ label: t('srf-map.common.points'), type: 'sensor_msgs/PointCloud2', kind: 21, topic: options.points || 'map_surface', key: 'map.points', qos: 'latched', onMessage() {} });
  const mesh = (part, label, topic, key, qos) => pick({ label, type: 'nvblox_msgs/Mesh', kind: 24, topic, key, qos, allOrigins: true, listening: false, watch: true,
    onMessage: (message, origin) => takeMesh(part, message, origin), onChange: () => { forget(part); if (part === 0) restartFill(); } });
  faces = [mesh(0, t('srf-map.map_surface.faces'), options.mesh || 'point_cloud_reconstruction/mesh', 'map.mesh', 'keep_all'), mesh(1, t('srf-map.map_surface.loaded_faces'), 'map_mesh_loaded', 'map.mesh_loaded', 'latched')];
  splatTopic = pick({ label: t('srf-map.map_surface.loaded_splats'), type: 'sensor_msgs/PointCloud2', kind: 21, topic: 'map_splats_loaded', key: 'map.splats', qos: 'latched', allOrigins: true, listening: false, onMessage: takeSplats, onChange: forgetSplats });
  splatTopic.on = false;
  host.addSceneControl(controls, '3d');
  const liveNode = () => faces[0].topic.slice(0, Math.max(0, faces[0].topic.lastIndexOf('/')));
  restartFill = nodeFill(holes, t('srf-map.map_surface.fill_holes'), FILL_HELP, liveNode, () => faces[0].available === true);
  nodeStatus(holes, '3D map', t('srf-map.common.3d_map'), t('srf-map.common.diagnostics_of_the_node_that'), liveNode);
  loadedFillChooser(holes);
  nodeFill(holes, t('srf-map.map_surface.fill_holes_of_the_splats'), SPLATS_FILL_HELP, () => options.splats || 'gaussian_splatting');
  nodeStatus(holes, 'splats', t('srf-map.map_surface.splats'), t('srf-map.common.saving_the_map_keeps_the'), () => options.splats || 'gaussian_splatting');
  // 둘을 따로 켜고 끈다 (불러온 지도 위에서 지금 보는 것이 겹쳐 안 보일 때) — 화면 위 단추줄 (tool) 에도 둔다
  host.addOverlay({ key: 'map_surface', topics: ['map_surface'], label: t('srf-map.map_surface.map_surface_live_being_built'), tool: t('srf-map.map_surface.live_3d'), color: '#d78c3c', order: 20, mapLayer: true, draw2d() {}, draw3d: (ctx, info) => draw3d(ctx, info, 0) });
  host.addOverlay({ key: 'map_surface_loaded', topics: ['map_surface_loaded'], label: t('srf-map.map_surface.map_surface_loaded_saved_map'), tool: t('srf-map.map_surface.loaded_3d'), color: '#8c8c8c', order: 19, mapLayer: true, draw2d() {}, draw3d: (ctx, info) => draw3d(ctx, info, 1) });
}
