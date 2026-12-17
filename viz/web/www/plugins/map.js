import { init as initSurface } from './map_surface.js';  // 3D 지도 (map_surface) 도 Map 플러그인이 같이 그린다
// 지도 표시 (srf-map): map 토픽 (nav_msgs/OccupancyGrid) — 2D 는 이미지 (벽 어두움 · 빈 곳 밝음 · 모름 투명), 3D 는 점.
// slam_status 가 오는데 mapping · localization 이 아니면 (idle) 래치된 옛 지도를 숨긴다. Fit 은 지도 전체를 맞춘다.
// ---- srf-viz 코어 app.js 에서 옮긴 그리기 함수가 그대로 돌게, 코어의 전역 이름을 host 로 잇는다 ----
let host = null;
let context3d = null, camera3d = null, canvas3d = null, drawPoints3d = null;
const topic = (name) => host.latest(name);
const frameTransform = (...args) => host.frameTransform(...args);
const yawOf = (...args) => host.yawOf(...args);
function bindHost(viewerHost) {
  host = viewerHost;
}
const in3d = (draw) => (ctx, info) => {
  drawPoints3d = info.drawPoints;  // 코어가 주는 GPU 점 그리기 (없는 코어면 undefined → CPU)
  context3d = ctx;
  camera3d = info.camera;
  canvas3d = { clientWidth: info.width, clientHeight: info.height };
  draw();
};

function mapCanvas(grid) {
  if (grid._canvas) return grid._canvas;
  if (!grid.width || !grid.height) return null;
  const image = document.createElement('canvas');
  image.width = grid.width;
  image.height = grid.height;
  const imageContext = image.getContext('2d');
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

function mapPointCache(grid) {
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

function draw3dMapPoints() {
  const grid = topic('map');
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

export function init(viewerHost) {
  bindHost(viewerHost);
  initSurface(viewerHost);
  const visible = () => {
    const slam = host.latest('slam_status');
    if (!slam || typeof slam.data !== 'string') return true;  // SLAM 이 없는 구성: 받은 지도를 그대로
    return slam.data === 'mapping' || slam.data === 'localization';
  };
  host.addOverlay({
    key: 'map',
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
}
