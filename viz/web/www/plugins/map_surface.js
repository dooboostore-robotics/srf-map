// 3D 지도: map_surface (sensor_msgs/PointCloud2 — 전체 지도의 표면 점 + 색, map 좌표) 를 3D 탭에 색 점으로 그린다.
let host = null;

// 받은 장마다 한 번: x · y · z 와 색 (채널마다 4 비트로 묶는다 — 같은 색끼리 한 번에 칠한다)
// 불러온 지도의 점 (rgb 의 맨 위 바이트 1 — point_cloud_reconstruction 이 표시한다) 과 지금 쌓은 점을 따로 담는다: [지금 쌓은 것, 불러온 것]
function decode(cloud) {
  if (cloud._surface !== undefined) return cloud._surface;
  cloud._surface = null;
  const field = (name) => cloud.fields.find((f) => f.name === name);
  const fx = field('x'), fy = field('y'), fz = field('z'), frgb = field('rgb');
  const count = cloud.width * cloud.height, step = cloud.point_step;
  if (!fx || !fy || !fz || !step || cloud.is_bigendian || cloud.data.length < count * step) return null;
  const view = new DataView(cloud.data.buffer, cloud.data.byteOffset, cloud.data.byteLength);
  const parts = [0, 0];
  if (frgb) for (let i = 0; i < count; ++i) ++parts[view.getUint8(i * step + frgb.offset + 3) ? 1 : 0];
  else parts[0] = count;
  const sets = parts.map((n) => ({ xyz: new Float32Array(n * 3), color: new Uint16Array(n), rgb8: new Uint8Array(n * 3), count: 0 }));
  for (let k = 0; k < count; ++k) {
    const at = k * step;
    const set = sets[frgb && view.getUint8(at + frgb.offset + 3) ? 1 : 0];
    const { xyz, color, rgb8 } = set, i = set.count++;
    xyz[i * 3] = view.getFloat32(at + fx.offset, true);
    xyz[i * 3 + 1] = view.getFloat32(at + fy.offset, true);
    xyz[i * 3 + 2] = view.getFloat32(at + fz.offset, true);
    const rgb = frgb ? view.getUint32(at + frgb.offset, true) : 0xb4b4b4;
    rgb8[i * 3] = (rgb >> 16) & 255, rgb8[i * 3 + 1] = (rgb >> 8) & 255, rgb8[i * 3 + 2] = rgb & 255;
    color[i] = (((rgb >> 20) & 15) << 8) | (((rgb >> 12) & 15) << 4) | ((rgb >> 4) & 15);
  }
  return (cloud._surface = sets);
}

function draw3d(ctx, info, part) {
  // 불러온 지도: map_server 가 내는 map_surface_loaded 가 있으면 그것 전부. 없거나 비었으면 map_surface 안의 표시된 점
  const loaded = part && host.latest('map_surface_loaded');
  const whole = loaded && loaded.width * loaded.height > 0;
  const cloud = whole ? loaded : host.latest('map_surface');
  if (!cloud || !cloud.fields) return;
  const surface = decode(cloud)?.[whole ? 0 : part];
  const frame = host.frameTransform(cloud.header.frame);
  if (!surface || !surface.count || !frame || info.width < 2 || info.height < 2) return;
  // 그래픽카드 (WebGL) 로: 실제 색 그대로. 못 쓰면 아래 CPU 길 (색을 채널마다 4 비트로 묶어 같은 색끼리 칠한다)
  if (info.drawPoints?.({ key: 'map_surface' + part, xyz: surface.xyz, color: surface.rgb8, channels: 3, count: surface.count, frame, size: [14, 1.5, 4] })) return;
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
    let path = paths.get(color[i]);
    if (!path) paths.set(color[i], (path = new Path2D()));
    path.rect(info.width * 0.5 + rx * scale - size * 0.5, info.height * 0.56 - (ry * cyp + z * syp) * scale - size * 0.5, size, size);
  }
  for (const [key, path] of paths) {
    ctx.fillStyle = '#' + key.toString(16).padStart(3, '0');
    ctx.fill(path);
  }
}

export function init(viewerHost) {
  host = viewerHost;
  // 둘을 따로 켜고 끈다 (불러온 지도 위에서 지금 보는 것이 겹쳐 안 보일 때) — 화면 위 단추줄 (tool) 에도 둔다
  host.addOverlay({ key: 'map_surface', topics: ['map_surface'], label: 'Map surface — live (지금 쌓은 것)', tool: 'Live 3D', color: '#d78c3c', order: 20, mapLayer: true, draw2d() {}, draw3d: (ctx, info) => draw3d(ctx, info, 0) });
  host.addOverlay({ key: 'map_surface_loaded', topics: ['map_surface_loaded'], label: 'Map surface — loaded (불러온 지도)', tool: 'Loaded 3D', color: '#8c8c8c', order: 19, mapLayer: true, draw2d() {}, draw3d: (ctx, info) => draw3d(ctx, info, 1) });
}
