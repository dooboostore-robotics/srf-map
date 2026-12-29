import { t, tr } from 'srf-viz/i18n';
import defineFloorMap, { type FloorMap } from './FloorMap.ts';
import { init as initSurface, type SurfaceHost, type SurfaceOptions } from './map_surface.ts';  // 3D 지도 (map_surface) 도 Map 플러그인이 같이 그린다
// 지도 표시 (srf-map): map 토픽 (nav_msgs/OccupancyGrid) — 2D 는 이미지 (벽 어두움 · 빈 곳 밝음 · 모름 투명), 3D 는 점.
// slam_status 가 오는데 mapping · localization 이 아니면 (idle) 래치된 옛 지도를 숨긴다. Fit 은 지도 전체를 맞춘다.
// ---- srf-viz 코어 app.js 에서 옮긴 그리기 함수가 그대로 돌게, 코어의 전역 이름을 host 로 잇는다 ----
type Grid = SrfViz.Grid & { _canvas?: HTMLCanvasElement; _points?: GridPoints };
/** 칸의 가운데 (지도 원점에서 m) 와 종류: 0 모름 · 1 빈 곳 · 2 벽 */
type GridPoints = { xs: Float32Array; ys: Float32Array; cls: Uint8Array; gpu?: Parameters<SrfViz.View3d['drawPoints']>[0] };
type Ids = { origin?: string; id?: string };
/** map_list 의 한 줄 */
export type SavedMap = Ids & { name: string; mesh?: boolean; splats?: number };
type MapHost = {
  onTopic(name: 'map_list' | 'map_name', callback: (message: SrfViz.Messages[2], origin: string) => void, options: SrfViz.TopicOptions): () => void;
  latest(name: 'map'): Grid | undefined;
  latest(name: 'slam_status'): SrfViz.Messages[2] | undefined;
  rpc(method: 'map/image', params: { name: string; offset: number }, timeoutMs: number, app: string): Promise<{ ok: boolean; message?: string; yaml?: string; total: number; pgm?: string }>;
  /** 바닥에 깔 지도: undefined = 로봇마다 자기 것 · 꼬리표 = 그 로봇의 것 · 'static' = 플러그인이 그린다 */
  setMapSource(source?: string): void;
  mapSource(): string | undefined;
  /** 로봇 줄에 덧붙일 것 */
  setViewAppExtra(extra: (origin: string) => { note: SrfViz.Said; tone: string }): void;
} & SurfaceHost;

let host: MapHost;
let context3d: CanvasRenderingContext2D, camera3d: SrfViz.View3d['camera'], canvas3d: { clientWidth: number; clientHeight: number }, drawPoints3d: SrfViz.View3d['drawPoints'];
const frameTransform = (frame: string) => host.frameTransform(frame);
const yawOf = (q: Parameters<SrfViz.Host['yawOf']>[0]) => host.yawOf(q);
function bindHost(viewerHost: MapHost) {
  host = viewerHost;
}
const in3d = (draw: () => void) => (ctx: CanvasRenderingContext2D, info: SrfViz.View3d) => {
  drawPoints3d = info.drawPoints;  // 코어가 주는 GPU 점 그리기 (없는 코어면 undefined → CPU)
  context3d = ctx;
  camera3d = info.camera;
  canvas3d = { clientWidth: info.width, clientHeight: info.height };
  draw();
};

function mapCanvas(grid: Grid) {
  if (grid._canvas) return grid._canvas;
  if (!grid.width || !grid.height) return null;
  const image = document.createElement('canvas');
  image.width = grid.width;
  image.height = grid.height;
  const imageContext = image.getContext('2d')!;
  const imageData = imageContext.createImageData(grid.width, grid.height);
  const pixels = imageData.data;
  for (let y = 0; y < grid.height; ++y) {
    for (let x = 0; x < grid.width; ++x) {
      const value = grid.data[y * grid.width + x];
      const index = (y * grid.width + x) * 4;
      if (value < 0) {
        pixels[index] = 12; pixels[index + 1] = 16; pixels[index + 2] = 22; pixels[index + 3] = 0;
      } else if (value >= 65) {
        pixels[index] = 28; pixels[index + 1] = 34; pixels[index + 2] = 44; pixels[index + 3] = 255;
      } else {
        pixels[index] = 150; pixels[index + 1] = 160; pixels[index + 2] = 172; pixels[index + 3] = 255;
      }
    }
  }
  imageContext.putImageData(imageData, 0, 0);
  grid._canvas = image;
  return image;
}

function mapPointCache(grid: Grid) {
  if (grid._points) return grid._points;
  const stride = Math.max(1, Math.floor(Math.sqrt((grid.width * grid.height) / 20000)));
  const xs = [];
  const ys = [];
  const cls = [];
  for (let y = 0; y < grid.height; y += stride) {
    for (let x = 0; x < grid.width; x += stride) {
      const value = grid.data[y * grid.width + x];
      xs.push((x + 0.5) * grid.resolution);
      ys.push((y + 0.5) * grid.resolution);
      cls.push(value < 0 ? 0 : value >= 50 ? 2 : 1);  // unknown / free / occupied
    }
  }
  grid._points = { xs: Float32Array.from(xs), ys: Float32Array.from(ys), cls: Uint8Array.from(cls) };
  return grid._points;
}

// 3D 맵: 모르는 곳=어두운 회색, 빈 곳=밝은 회색, 벽=흰색 점 (Qt Viz와 동일)

function draw3dMapPoints(given?: Grid) {
  const grid = given || host.latest('map');
  if (!grid || !grid.width || !grid.height) return;
  const frame = frameTransform(grid.header.frame);
  if (!frame) return;
  const points = mapPointCache(grid);
  const c0 = Math.cos(frame.yaw);
  const s0 = Math.sin(frame.yaw);
  const gx = frame.x + c0 * grid.origin.position.x - s0 * grid.origin.position.y;
  const gy = frame.y + s0 * grid.origin.position.x + c0 * grid.origin.position.y;
  const yaw = frame.yaw + yawOf(grid.origin.orientation);
  const cy = Math.cos(yaw);
  const sy = Math.sin(yaw);
  const width = canvas3d.clientWidth;
  const height = canvas3d.clientHeight;
  if (width < 2 || height < 2) return;
  const cyw = Math.cos(camera3d.yaw);
  const syw = Math.sin(camera3d.yaw);
  const cyp = Math.cos(camera3d.pitch);
  const syp = Math.sin(camera3d.pitch);
  const scaleBase = Math.min(width, height) * 0.95;
  const z = 0.012;
  // 그래픽카드 (WebGL) 로 (못 쓰면 아래 CPU 길): 칸 점을 지도 원점 좌표로 한 번 만들어 둔다
  if (!points.gpu) {
    const n = points.xs.length, xyz = new Float32Array(n * 3), color = new Uint8Array(n * 4);
    const rgba = [[75, 78, 88, 171], [185, 190, 200, 191], [248, 249, 252, 245]];
    for (let i = 0; i < n; ++i) {
      xyz[i * 3] = points.xs[i], xyz[i * 3 + 1] = points.ys[i], xyz[i * 3 + 2] = z;
      color.set(rgba[points.cls[i]], i * 4);
    }
    points.gpu = { key: 'map', xyz, color, channels: 4, count: n, size: [60, 1, 3] };
  }
  points.gpu.frame = { x: gx, y: gy, z: frame.z || 0, yaw };
  if (drawPoints3d?.(points.gpu)) return;
  const paths = [new Path2D(), new Path2D(), new Path2D()];
  const xs = points.xs;
  const ys = points.ys;
  const cls = points.cls;
  for (let i = 0; i < xs.length; ++i) {
    const wx = xs[i];
    const wy = ys[i];
    const x = gx + cy * wx - sy * wy;
    const y = gy + sy * wx + cy * wy;
    const dx = x - camera3d.tx;
    const dy = y - camera3d.ty;
    const rx = cyw * dx + syw * dy;
    const ry = -syw * dx + cyw * dy;
    const depth = ry * syp - z * cyp + camera3d.distance;
    if (depth <= 0.08) continue;
    const scale = scaleBase / depth;
    const px = width * 0.5 + rx * scale;
    const py = height * 0.56 - (ry * cyp + z * syp) * scale;
    const size = Math.max(1, Math.min(3, 60 / depth));
    paths[cls[i]].rect(px - size * 0.5, py - size * 0.5, size, size);
  }
  const colors = ['rgba(75, 78, 88, 0.67)', 'rgba(185, 190, 200, 0.75)', 'rgba(248, 249, 252, 0.96)'];
  for (let i = 0; i < 3; ++i) {
    context3d.fillStyle = colors[i];
    context3d.fill(paths[i]);
  }
}

export function map(viewerHost: MapHost, entry?: { options?: SurfaceOptions }) {
  bindHost(viewerHost);
  initSurface(viewerHost, entry?.options);
  const visible = () => {
    const slam = host.latest('slam_status');
    if (!slam || typeof slam.data !== 'string') return true;  // SLAM 이 없는 구성: 받은 지도를 그대로
    return slam.data === 'mapping' || slam.data === 'localization';
  };
  host.addOverlay({
    key: 'map', topics: ['map'],
    mapLayer: true,  // 여러 로봇 화면: 오른쪽 아래에서 고른 지도 출처 로봇만 그린다
    label: 'Map',
    color: 'linear-gradient(90deg, #1d2430 50%, #a9b4c6 50%)',  // 벽 · 빈 곳
    order: 10,
    bounds() {
      const grid = host.latest('map');
      if (!grid || !grid.width || !grid.height) return null;
      const x = grid.origin.position.x;
      const y = grid.origin.position.y;
      return { minX: x, minY: y, maxX: x + grid.width * grid.resolution, maxY: y + grid.height * grid.resolution };
    },
    draw2d() { if (visible()) host.draw.grid2d('map', mapCanvas, 1.0); },
    draw3d: in3d(() => { if (visible()) draw3dMapPoints(); }),
  });
  initMapPicker();
}

// ---- 여러 로봇을 한 지도 위에: 2D · 3D 오른쪽 아래 "지도" 고르기 ----
// 바닥에 깔 지도 하나를 고른다 → 체크한 로봇들 (TF · 모델) 이 그 위에 그려진다. 지도 = 로봇들의 저장된 지도 (map_list: [{name, origin, id}]) + 지금 지도 (live).
//   맨 위 "공통": origin · id 가 같은 지도 (같은 내용) 를 가진 로봇이 둘 이상이면 한 줄로 묶는다.
//   그 지도를 불러와 쓰는 로봇이 있으면 그 로봇의 지도 (map 토픽) 를, 아무도 안 쓰면 저장된 지도 (map.pgm) 를 받아 와 그린다.
//   shortcut: 로봇마다 map 좌표가 같다고 본다 (같은 지도를 불러와 localization 한 로봇끼리만 맞는다), 받아 온 저장 지도는 2D 칸만 (3D 표면 없음)
function initMapPicker() {
  const lists = new Map<string, string[]>(), ids = new Map<string, Record<string, Ids>>(), loaded = new Map<string, string>();  // 로봇 꼬리표 → 지도 이름들 · {이름: {origin, id}} · 불러온 지도 이름
  const label = (origin: string) => host.appLabel(origin) || origin;
  const short = (v?: string) => String(v || '').slice(0, 6);

  const panel = document.createElement(defineFloorMap(window)) as FloorMap;

  type Choice = { kind: 'own' } | { kind: 'live'; origin: string; robots: { origin: string; name?: undefined }[] } | { kind: 'map'; ids?: Ids; robots: { origin: string; name: string }[] };
  let choices = new Map<string, Choice>(), picked = 'own';  // 고르는 칸의 값 → 고른 것 · 지금 값
  // 고른 것 (주소의 floor): 'live,로봇' = 그 로봇의 지금 지도, 'map,로봇,지도 이름,origin,id' = 저장된 지도. null = 로봇마다 자기 지도
  const nameOf = (origin: string) => origin.split('#')[0];
  const [kind, robot, name, mapOrigin, mapId] = host.router.getSearchParams().getAll('floor');
  let pick: { kind: 'live' | 'map'; robot: string; name?: string; ids?: Ids | null } | null = kind === 'live' || kind === 'map' ? { kind, robot, name, ids: mapId ? { origin: mapOrigin, id: mapId } : null } : null;
  let signature = '';
  function render() {
    const robots = host.apps().map((app) => app.origin);
    const next = new Map<string, Choice>([['own', { kind: 'own' }]]);
    // 같은 지도 (origin · id 같음) 끼리 묶는다
    const groups = new Map<string, { ids?: Ids; robots: { origin: string; name: string }[] }>();
    for (const origin of robots) {
      for (const name of lists.get(origin) ?? []) {
        const mapIds = ids.get(origin)?.[name];
        const key = mapIds?.id ? `${mapIds.origin}/${mapIds.id}` : `${origin}\t${name}`;
        if (!groups.has(key)) groups.set(key, { ids: mapIds, robots: [] });
        groups.get(key)!.robots.push({ origin, name });
      }
    }
    const common = [...groups.entries()].filter(([, group]) => group.ids?.id && new Set(group.robots.map((r) => r.origin)).size > 1);
    const commonKeys = new Set(common.map(([key]) => key));
    const sig = JSON.stringify([robots.map(label), [...groups.entries()].map(([k, g]) => [k, g.robots]), pick]);
    if (sig === signature) return apply();
    signature = sig;
    const shown: Parameters<FloorMap['show']>[1] = [];
    if (common.length) {
      shown.push({ label: t('srf-map.map.common_the_same_map_same'), options: common.map(([key, g]) => {
        next.set('map:' + key, { kind: 'map', ids: g.ids, robots: g.robots });
        return { value: 'map:' + key, text: `${g.robots[0].name} · ${short(g.ids!.origin)}/${short(g.ids!.id)} — ${[...new Set(g.robots.map((r) => label(r.origin)))].join(', ')}` };
      }) });
    }
    for (const origin of robots) {
      next.set('live:' + origin, { kind: 'live', origin, robots: [{ origin }] });
      const options = [{ value: 'live:' + origin, text: t('srf-map.map.current_map_live', label(origin)) as SrfViz.Said }];
      for (const [key, g] of groups) {
        if (commonKeys.has(key)) continue;  // 공통으로 위에 묶였다
        const mine = g.robots.find((r) => r.origin === origin);
        if (!mine) continue;
        next.set('map:' + key, { kind: 'map', ids: g.ids, robots: g.robots });
        options.push({ value: 'map:' + key, text: `${label(origin)}-${mine.name}${g.ids?.id ? ` · ${short(g.ids.origin)}/${short(g.ids.id)}` : ''}` });
      }
      shown.push({ label: label(origin), options });
    }
    choices = next;
    picked = valueOfPick();
    panel.show({ value: 'own', text: t('srf-map.map.each_robots_own_map_drawn') }, shown, picked);
    apply();
  }
  // 저장한 고르기 → 지금 목록의 값 (같은 지도는 origin · id 로 찾는다 — 로봇이 바뀌거나 공통으로 묶여도 그대로)
  function valueOfPick() {
    if (!pick) return 'own';
    for (const [value, choice] of choices) {
      if (choice.kind === 'own' || choice.kind !== pick.kind) continue;
      if (choice.kind === 'live') { if (nameOf(choice.origin) === pick.robot) return value; continue; }
      const { robot, name } = pick;
      if (pick.ids?.id ? choice.ids?.id === pick.ids.id && choice.ids?.origin === pick.ids.origin : choice.robots.some((r) => nameOf(r.origin) === robot && r.name === name)) return value;
    }
    return 'own';
  }
  const chosen = (): Choice => choices.get(picked) || { kind: 'own' };
  panel.choose = (value) => {
    picked = value;
    const choice = chosen();
    pick = choice.kind === 'own' ? null : { kind: choice.kind, robot: nameOf(choice.robots[0].origin), name: choice.robots[0].name, ids: choice.kind === 'map' ? choice.ids : undefined };
    host.router.replaceUpsertSearchParam({ floor: pick ? [pick.kind, pick.robot, ...(pick.kind === 'map' ? [pick.name!, ...(pick.ids?.id ? [pick.ids.origin!, pick.ids.id] : [])] : [])] : [] });
    apply();
  };
  host.addSceneControl(panel);

  // 고른 것을 그리기에 반영: 그 지도를 불러와 쓰는 로봇 → 그 로봇의 지도 (live). 아무도 → 저장 지도를 받아 와서
  let fetched: { key: string; grid: Grid } | null = null, fetching = '';
  function apply() {
    const choice = chosen();
    if (choice.kind === 'own') { host.setMapSource(undefined); panel.showNote(t('srf-map.map.draws_each_robots_own_map')); return; }
    if (choice.kind === 'live') { host.setMapSource(choice.origin); panel.showNote(t('srf-map.map.the_map_uses_now', label(choice.origin), loaded.get(choice.origin) || t('srf-map.map.slam_running'))); return; }
    const using = choice.robots.filter((r) => loaded.get(r.origin) === r.name);
    const common = new Set(choice.robots.map((r) => r.origin)).size > 1;
    if (using.length) {
      host.setMapSource(using[0].origin);
      panel.showNote(t((tr) => (common ? `${tr('srf-map.map.common_map')} · ` : '') + tr('srf-map.map.robots_using_this_map_drawn', using.map((r) => label(r.origin)).join(', '))), common);
      return;
    }
    const key = choice.ids?.id || `${choice.robots[0].origin}\t${choice.robots[0].name}`;
    host.setMapSource('static');
    if (fetched?.key === key) { panel.showNote(t((tr) => (common ? `${tr('srf-map.map.common_map')} · ` : '') + tr('srf-map.map.no_robot_uses_this_map')), common); return; }
    if (fetching === key) return;
    fetching = key;
    panel.showNote(t('srf-map.map.getting_the_saved_map'), common);
    fetchMap(choice.robots[0]).then((grid) => { fetched = { key, grid }; fetching = ''; apply(); })
      .catch((error) => { fetching = ''; panel.showNote(t('srf-map.map.cannot_get_the_map', error.message), common); });
  }
  setInterval(render, 1500);

  // 왼쪽 아래 로봇 줄: 그 로봇이 지금 보는 지도 (바닥 지도와 같은가). 기준 ★ 은 헤더가 고른다
  const robotMapValue = (origin: string) => {
    const name = loaded.get(origin);
    const mapIds = name ? ids.get(origin)?.[name] : null;
    if (mapIds?.id) for (const [value, choice] of choices) if (choice.kind === 'map' && choice.ids?.id === mapIds.id && choice.ids?.origin === mapIds.origin) return value;
    if (name) for (const [value, choice] of choices) if (choice.kind === 'map' && choice.robots.some((r) => r.origin === origin && r.name === name)) return value;
    return 'live:' + origin;
  };
  host.setViewAppExtra((origin) => {
    const name = loaded.get(origin);
    const mapIds = name ? ids.get(origin)?.[name] : null;
    const value = robotMapValue(origin);
    const choice = chosen();
    // 바닥 지도와 같은가: base = 바닥이 이 로봇의 지도, same = 같은 지도 (origin · id), other = 다른 지도 (좌표가 어긋날 수 있다)
    const tone = choice.kind === 'own' ? '' : choice.kind === 'live' ? (choice.origin === origin ? 'base' : 'other') : picked === value ? 'same' : 'other';
    const note = t((tr) => (name ? `${name}${mapIds?.id ? ` · ${short(mapIds.origin)}/${short(mapIds.id)}` : ''}` : `${tr('srf-map.map.slam_running')} (live)`) + (tone === 'other' ? ` · ${tr('srf-map.map.another_map')}` : ''));
    return { note, tone };
  });

  // 저장된 지도 (map.pgm + map.yaml) 를 그 로봇에서 조각으로 받아 OccupancyGrid 모양으로 (map_catalog/get_map_image 를 map/image 로)
  async function fetchMap({ origin, name }: { origin: string; name: string }) {
    let bytes: Uint8Array | null = null, yaml = '', offset = 0;
    for (;;) {
      const part = await host.rpc('map/image', { name, offset }, 15000, origin);
      if (!part.ok) throw new Error(part.message || tr('srf-map.map.not_there'));
      if (part.yaml) yaml = part.yaml;
      if (!bytes) bytes = new Uint8Array(part.total);
      const chunk = Uint8Array.from(atob(part.pgm || ''), (c) => c.charCodeAt(0));
      bytes.set(chunk, offset);
      offset += chunk.length;
      if (!chunk.length || offset >= part.total) break;
    }
    return pgmGrid(bytes, yaml);
  }
  function pgmGrid(bytes: Uint8Array, yaml: string): Grid {
    let at = 0;
    const token = () => {  // PGM 머리: P5 너비 높이 최댓값 (# 주석 건너뛰기)
      for (;;) {
        while (/\s/.test(String.fromCharCode(bytes[at]))) at += 1;
        if (bytes[at] !== 35) break;
        while (bytes[at] !== 10) at += 1;
      }
      let text = '';
      while (at < bytes.length && !/\s/.test(String.fromCharCode(bytes[at]))) text += String.fromCharCode(bytes[at++]);
      return text;
    };
    if (token() !== 'P5') throw new Error(tr('srf-map.map.map_pgm_is_not_p5'));
    const width = Number(token()), height = Number(token());
    token();
    at += 1;
    const number = (key: string, fallback: number) => Number((new RegExp(`^${key}:\\s*([-0-9.eE]+)`, 'm').exec(yaml) || [])[1] ?? fallback);
    const origin = (/^origin:\s*\[([^\]]*)\]/m.exec(yaml) || [])[1]?.split(',').map(Number) ?? [0, 0, 0];
    const negate = number('negate', 0), free = number('free_thresh', 0.196), occupied = number('occupied_thresh', 0.65);
    const data = new Int8Array(width * height);
    for (let y = 0; y < height; ++y) {
      for (let x = 0; x < width; ++x) {
        const p = bytes[at + y * width + x];
        const value = negate ? p / 255 : (255 - p) / 255;  // 어두울수록 막힘 (map_server 와 같은 뜻)
        data[(height - 1 - y) * width + x] = value > occupied ? 100 : value < free ? 0 : -1;  // pgm 첫 줄 = 지도 맨 위
      }
    }
    return {
      header: { frame: 'map' }, width, height, resolution: number('resolution', 0.05), data,
      origin: { position: { x: origin[0] || 0, y: origin[1] || 0, z: 0 }, orientation: { x: 0, y: 0, z: Math.sin((origin[2] || 0) / 2), w: Math.cos((origin[2] || 0) / 2) } },
    };
  }
  // 받아 온 저장 지도: 로봇마다가 아니라 한 번 (once) 바닥에
  host.addOverlay({
    order: 10,
    once: true,
    draw2d() { if (host.mapSource() === 'static' && fetched) host.draw.grid2d(fetched.grid, mapCanvas, 1.0); },
    draw3d: in3d(() => { if (host.mapSource() === 'static' && fetched) draw3dMapPoints(fetched.grid); }),
  });
  // 구독은 맨 끝에서: 지난 값을 바로 주므로 위의 함수 · 변수가 다 준비된 뒤여야 한다
  host.onTopic('map_list', (m, origin) => {
    let maps;
    try { maps = JSON.parse(String(m.data || '[]')); } catch { return; }  // 깨진 JSON
    if (!Array.isArray(maps)) return;
    lists.set(origin || '', maps.map((map) => map.name).filter(Boolean));
    ids.set(origin || '', Object.fromEntries(maps.map((map) => [map.name, { origin: map.origin, id: map.id }])));
    render();
  }, { allOrigins: true });
  host.onTopic('map_name', (m, origin) => { loaded.set(origin || '', String(m.data || '')); apply(); }, { allOrigins: true });
  render();
}
