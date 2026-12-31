import { t } from 'srf-viz/i18n';
import { colorOf, lines3d, yawOf, type Point, type Zone } from './marker.ts';
import type { MarkerData } from './MarkerData.ts';
import type { MarkersPanel } from './MarkersPanel.ts';

// 구역의 바닥 투영 (box는 회전 반영 네 모서리, sphere는 원 근사)
function footprint(zone: Zone): Point[] {
  if (zone.shape === 'polygon' || zone.shape === 'path') return zone.polygon;  // path: 닫지 않는 길
  const c = zone.pose.position;
  if (zone.shape === 'sphere') {
    return Array.from({ length: 32 }, (_, i) => {
      const a = (i / 32) * Math.PI * 2;
      return { x: c.x + zone.size.x * Math.cos(a), y: c.y + zone.size.x * Math.sin(a) };
    });
  }
  const yaw = yawOf(zone.pose.orientation);
  const hx = zone.size.x / 2;
  const hy = zone.size.y / 2;
  return [[-hx, -hy], [hx, -hy], [hx, hy], [-hx, hy]].map(([x, y]) => ({
    x: c.x + x * Math.cos(yaw) - y * Math.sin(yaw),
    y: c.y + x * Math.sin(yaw) + y * Math.cos(yaw),
  }));
}

/** 구역: 2D 는 바닥 투영, 3D 는 모서리 선 */
export class ZoneOverlay implements SrfViz.Overlay {
  readonly key = 'map_zones';
  readonly topics = ['map_markers'];
  readonly label = t('srf-map.markers.map_zones');

  constructor(private readonly data: MarkerData, private readonly panel: MarkersPanel) {}

  draw2d(ctx: CanvasRenderingContext2D, { worldToScreen }: SrfViz.View2d) {
    for (const zone of this.data.drawn.zones) {
      if (this.panel.off.has(`z:${zone.name}`)) continue;
      const points = footprint(zone).map((p) => worldToScreen(p.x, p.y));
      if (zone.shape === 'path') {  // 길: 선 + 점, 첫 점에 이름
        if (points.length < 2) continue;
        ctx.beginPath();
        points.forEach((p, i) => (i ? ctx.lineTo(p.x, p.y) : ctx.moveTo(p.x, p.y)));
        ctx.strokeStyle = colorOf(zone, 0.95);
        ctx.lineWidth = zone.name === this.panel.selected ? 3 : 2;
        ctx.stroke();
        ctx.fillStyle = colorOf(zone, 1);
        for (const p of points) { ctx.beginPath(); ctx.arc(p.x, p.y, 3, 0, Math.PI * 2); ctx.fill(); }
        ctx.font = '12px system-ui';
        ctx.fillText(zone.name, points[0].x + 6, points[0].y - 6);
        continue;
      }
      if (points.length < 3) continue;
      ctx.beginPath();
      points.forEach((p, i) => (i ? ctx.lineTo(p.x, p.y) : ctx.moveTo(p.x, p.y)));
      ctx.closePath();
      ctx.fillStyle = colorOf(zone, zone.name === this.panel.selected ? 0.35 : 0.18);
      ctx.fill();
      ctx.setLineDash(zone.kind === 'keepout' ? [6, 4] : []);
      ctx.strokeStyle = colorOf(zone, 0.95);
      ctx.lineWidth = zone.name === this.panel.selected ? 2.5 : 1.5;
      ctx.stroke();
      ctx.setLineDash([]);
      const cx = points.reduce((s, p) => s + p.x, 0) / points.length;
      const cy = points.reduce((s, p) => s + p.y, 0) / points.length;
      const limit = zone.properties?.speed_limit ? ` ≤${zone.properties.speed_limit}m/s` : '';
      ctx.fillStyle = colorOf(zone, 1);
      ctx.font = '12px system-ui';
      ctx.fillText(`${zone.name}${limit}`, cx - 20, cy);
    }
  }

  draw3d(ctx: CanvasRenderingContext2D, info: SrfViz.View3d) {
    const line = lines3d(ctx, info);
    for (const zone of this.data.drawn.zones) {
      if (this.panel.off.has(`z:${zone.name}`)) continue;
      ctx.strokeStyle = colorOf(zone, 0.9);
      ctx.lineWidth = 1.2;
      if (zone.shape === 'path') {  // 길: 바닥 선
        for (let i = 1; i < zone.polygon.length; ++i) {
          const a = zone.polygon[i - 1];
          const b = zone.polygon[i];
          line([a.x, a.y, 0.02], [b.x, b.y, 0.02]);
        }
        continue;
      }
      if (zone.shape === 'sphere') {  // 수평·수직 원 세 개
        const c = zone.pose.position;
        const r = zone.size.x;
        for (let ring = 0; ring < 3; ++ring) {
          for (let i = 0; i < 32; ++i) {
            const a0 = (i / 32) * Math.PI * 2;
            const a1 = ((i + 1) / 32) * Math.PI * 2;
            const pt = (a: number) => (ring === 0 ? [c.x + r * Math.cos(a), c.y + r * Math.sin(a), c.z]
              : ring === 1 ? [c.x + r * Math.cos(a), c.y, c.z + r * Math.sin(a)] : [c.x, c.y + r * Math.cos(a), c.z + r * Math.sin(a)]);
            line(pt(a0), pt(a1));
          }
        }
        continue;
      }
      let bottom;
      let top;
      if (zone.shape === 'box') {  // 회전 반영 여덟 꼭짓점 (yaw만 그린다)
        const z0 = zone.pose.position.z - zone.size.z / 2;
        const z1 = zone.pose.position.z + zone.size.z / 2;
        const base = footprint(zone);
        bottom = base.map((p) => [p.x, p.y, z0]);
        top = base.map((p) => [p.x, p.y, z1]);
      } else {
        const z0 = zone.min_z || 0;
        const z1 = zone.max_z || (zone.min_z ? zone.min_z : 0.3);  // 높이 제한 없는 2D 구역은 얇은 벽으로
        bottom = zone.polygon.map((p) => [p.x, p.y, z0]);
        top = zone.polygon.map((p) => [p.x, p.y, z1]);
      }
      for (let i = 0; i < bottom.length; ++i) {
        const j = (i + 1) % bottom.length;
        line(bottom[i], bottom[j]);
        line(top[i], top[j]);
        line(bottom[i], top[i]);
      }
    }
  }
}
