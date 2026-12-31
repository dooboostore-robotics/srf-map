export type Marker = SrfViz.Messages[19]['markers'][number];
export type Zone = SrfViz.Messages[19]['zones'][number];
export type Found = { markers: Marker[]; zones: Zone[] };
export type Point = { x: number; y: number };

const COLORS: Record<string, number[]> = {
  keepout: [255, 82, 72],
  speed: [255, 176, 46],
  info: [92, 156, 255],
  cell: [120, 170, 255],    // 셀 (costmap 이 테두리를 벽으로)
  gate: [255, 209, 102],    // 게이트 (셀 사이 문)
  bin: [92, 200, 120],
  dynamic: [255, 122, 182], // 노드가 검출해 올린 휘발성 마커
};
// 색: properties.color ("#rrggbb" 또는 "r,g,b") → kind 기본색 → 보라
export const colorOf = (item: Marker | Zone, alpha: number) => {
  const own = String(item?.properties?.color || '');
  const hex = /^#([0-9a-f]{6})$/i.exec(own);
  const rgb = hex ? [0, 2, 4].map((i) => parseInt(hex[1].slice(i, i + 2), 16)) : own.split(',').map(Number);
  const [r, g, b] = rgb.length === 3 && rgb.every((v) => v >= 0 && v <= 255) ? rgb : COLORS[item?.kind] || [176, 132, 255];
  return `rgba(${r}, ${g}, ${b}, ${alpha})`;
};
export const yawOf = (q: Marker['pose']['orientation']) => Math.atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.y * q.y + q.z * q.z));

/** 3D 화면에 선 하나씩. 점은 [x, y, z] (m) */
export const lines3d = (context: CanvasRenderingContext2D, { project3d }: SrfViz.View3d) => (a: number[], b: number[]) => {
  const from = project3d(a[0], a[1], a[2]), to = project3d(b[0], b[1], b[2]);
  if (!from || !to) return;
  context.beginPath();
  context.moveTo(from.x, from.y);
  context.lineTo(to.x, to.y);
  context.stroke();
};
