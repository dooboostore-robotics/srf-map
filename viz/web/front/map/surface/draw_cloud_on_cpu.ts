import type { decodeCloud } from 'srf-viz/points3d';

type Cloud = NonNullable<ReturnType<typeof decodeCloud>>[number];

/** 그래픽카드 (WebGL) 를 못 쓸 때의 3D 지도: 점만. 색을 채널마다 4 비트로 묶어 같은 색끼리 칠한다 */
export function drawCloudOnCpu(ctx: CanvasRenderingContext2D, info: SrfViz.View3d, { xyz, color, count }: Cloud, frame: { x: number; y: number; yaw: number }) {
  const camera = info.camera;
  const c0 = Math.cos(frame.yaw), s0 = Math.sin(frame.yaw);
  const cyw = Math.cos(camera.yaw), syw = Math.sin(camera.yaw), cyp = Math.cos(camera.pitch), syp = Math.sin(camera.pitch);
  const scaleBase = Math.min(info.width, info.height) * 0.95;  // 지도 점 (GridPoints.ts) 과 같은 투영
  const paths = new Map<number, Path2D>();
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

