type Host = Pick<SrfViz.Host, 'frameTransform' | 'yawOf'>;
type Cloud = Parameters<SrfViz.View3d['drawPoints']>[0];
/** 칸의 가운데 (지도 원점에서 m) 와 종류: 0 모름 · 1 빈 곳 · 2 벽 */
type Cells = { xs: Float32Array; ys: Float32Array; kinds: Uint8Array; cloud: Cloud };

const MOST = 20000;  // 점
const Z = 0.012;  // m
const RGBA = [[75, 78, 88, 171], [185, 190, 200, 191], [248, 249, 252, 245]];
const COLORS = ['rgba(75, 78, 88, 0.67)', 'rgba(185, 190, 200, 0.75)', 'rgba(248, 249, 252, 0.96)'];

/** 2D 지도를 3D 화면의 점으로: 모르는 곳 = 어두운 회색, 빈 곳 = 밝은 회색, 벽 = 흰색 (Qt Viz 와 동일) */
export class GridPoints {
  private readonly made = new WeakMap<SrfViz.Grid, Cells>();

  constructor(private readonly host: Host) {}

  draw(context: CanvasRenderingContext2D, info: SrfViz.View3d, grid?: SrfViz.Grid) {
    if (!grid || !grid.width || !grid.height) return;
    const { host } = this, frame = host.frameTransform(grid.header.frame);
    if (!frame) return;
    const cells = this.of(grid), { position, orientation } = grid.origin, c = Math.cos(frame.yaw), s = Math.sin(frame.yaw);
    const at = { x: frame.x + c * position.x - s * position.y, y: frame.y + s * position.x + c * position.y, z: frame.z || 0, yaw: frame.yaw + host.yawOf(orientation) };
    if (info.width < 2 || info.height < 2) return;
    // 그래픽카드 (WebGL) 로. 못 쓰면 CPU 로
    cells.cloud.frame = at;
    if (!info.drawPoints(cells.cloud)) this.drawOnCpu(context, info, cells, at);
  }

  /** 받은 장마다 한 번 만든다 */
  private of(grid: SrfViz.Grid) {
    if (!this.made.has(grid)) this.made.set(grid, this.make(grid));
    return this.made.get(grid)!;
  }

  private make({ width, height, resolution, data }: SrfViz.Grid): Cells {
    const stride = Math.max(1, Math.floor(Math.sqrt((width * height) / MOST))), xs: number[] = [], ys: number[] = [], kinds: number[] = [];
    for (let y = 0; y < height; y += stride) {
      for (let x = 0; x < width; x += stride) {
        const value = data[y * width + x];
        xs.push((x + 0.5) * resolution);
        ys.push((y + 0.5) * resolution);
        kinds.push(value < 0 ? 0 : value >= 50 ? 2 : 1);
      }
    }
    const count = xs.length, xyz = new Float32Array(count * 3), color = new Uint8Array(count * 4);
    for (let i = 0; i < count; ++i) {
      xyz.set([xs[i], ys[i], Z], i * 3);
      color.set(RGBA[kinds[i]], i * 4);
    }
    return { xs: Float32Array.from(xs), ys: Float32Array.from(ys), kinds: Uint8Array.from(kinds), cloud: { key: 'map', xyz, color, channels: 4, count, size: [60, 1, 3] } };
  }

  private drawOnCpu(context: CanvasRenderingContext2D, { camera, width, height }: SrfViz.View3d, { xs, ys, kinds }: Cells, at: { x: number; y: number; yaw: number }) {
    const cy = Math.cos(at.yaw), sy = Math.sin(at.yaw);
    const cyw = Math.cos(camera.yaw), syw = Math.sin(camera.yaw), cyp = Math.cos(camera.pitch), syp = Math.sin(camera.pitch);
    const scaleBase = Math.min(width, height) * 0.95, paths = RGBA.map(() => new Path2D());
    for (let i = 0; i < xs.length; ++i) {
      const dx = at.x + cy * xs[i] - sy * ys[i] - camera.tx, dy = at.y + sy * xs[i] + cy * ys[i] - camera.ty;
      const rx = cyw * dx + syw * dy, ry = -syw * dx + cyw * dy;
      const depth = ry * syp - Z * cyp + camera.distance;
      if (depth <= 0.08) continue;
      const scale = scaleBase / depth, size = Math.max(1, Math.min(3, 60 / depth));
      paths[kinds[i]].rect(width * 0.5 + rx * scale - size * 0.5, height * 0.56 - (ry * cyp + Z * syp) * scale - size * 0.5, size, size);
    }
    paths.forEach((path, kind) => {
      context.fillStyle = COLORS[kind];
      context.fill(path);
    });
  }
}
