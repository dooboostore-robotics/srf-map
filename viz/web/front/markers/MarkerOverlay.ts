import { t, tr } from 'srf-viz/i18n';
import { colorOf, lines3d, yawOf, type Marker } from './marker.ts';
import type { MarkerData } from './MarkerData.ts';
import type { MarkersPanel } from './MarkersPanel.ts';

// 부피가 있는 마커 (scale x·y·z) 크기 — Camera 형태 라벨과 같은 꼴 " 17×7×4 cm"
function sizeText(marker: Marker) {
  const s = marker.scale;
  return s.x > 0 && s.y > 0 && s.z > 0 ? ` ${[s.x, s.y, s.z].map((v) => (v * 100).toFixed(0)).join('×')} cm` : '';
}

/** 마커: 자리 · 방향 · 크기와 이름 */
export class MarkerOverlay implements SrfViz.Overlay {
  readonly key = 'map_markers';
  readonly topics = ['map_markers'];
  readonly label = t('srf-map.markers.map_markers');

  constructor(private readonly data: MarkerData, private readonly panel: MarkersPanel) {}

  draw2d(ctx: CanvasRenderingContext2D, { worldToScreen, scale }: SrfViz.View2d) {
    for (const marker of this.data.drawn.markers) {
      if (this.panel.off.has(`m:${marker.name}`)) continue;
      const p = worldToScreen(marker.pose.position.x, marker.pose.position.y);
      const yaw = yawOf(marker.pose.orientation);
      const sx = (marker.scale?.x || 0) * scale, sy = (marker.scale?.y || 0) * scale;
      const radius = Math.max(5, Math.max(sx, sy) / 2);
      ctx.fillStyle = colorOf(marker, marker.name === this.panel.selected ? 0.6 : 0.35);
      ctx.strokeStyle = colorOf(marker, 1);
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      // 가로·세로 크기가 따로 있는 큰 마커 (작업 매트·바구니) 는 실제 모양대로 사각형, 점 같은 마커는 원
      if (sx > 12 && sy > 12) {
        ctx.save();
        ctx.translate(p.x, p.y);
        ctx.rotate(-yaw);
        ctx.rect(-sx / 2, -sy / 2, sx, sy);
        ctx.restore();
      } else {
        ctx.arc(p.x, p.y, radius, 0, Math.PI * 2);
      }
      ctx.fill();
      ctx.stroke();
      const pose = marker.properties?.pose;  // 물품: standing | lying — 누운 것은 orientation 이 긴 축
      ctx.beginPath();
      if (pose === 'lying') {  // 긴 축: 가운데를 지나는 양 끝 선 (길이 properties.length, 모르면 12 cm)
        const half = Math.max(radius + 6, ((Number(marker.properties.length) || 0.12) / 2) * scale);
        ctx.moveTo(p.x - Math.cos(yaw) * half, p.y + Math.sin(yaw) * half);
        ctx.lineTo(p.x + Math.cos(yaw) * half, p.y - Math.sin(yaw) * half);
        ctx.lineWidth = 3;
      } else {  // 방향
        ctx.moveTo(p.x, p.y);
        ctx.lineTo(p.x + Math.cos(yaw) * (radius + 8), p.y - Math.sin(yaw) * (radius + 8));
      }
      ctx.stroke();
      ctx.lineWidth = 1.5;
      ctx.fillStyle = '#e8eef8';
      ctx.font = '12px system-ui';
      const z = marker.pose.position.z ? ` z${marker.pose.position.z.toFixed(2)}` : '';
      const how = pose === 'lying' ? ` ${tr('srf-map.markers.lying', Math.round(((yaw * 180) / Math.PI + 360) % 180))}` : pose === 'standing' ? ` ${tr('srf-map.common.standing')}` : '';
      // 종류 (properties.class — 확인해 적은 것) · lock on (properties.locked) 도 라벨에
      const klass = marker.properties?.class ? ` ${marker.properties.class}` : '';
      const lock = marker.properties?.locked === 'yes' ? '🔒 ' : '';
      ctx.fillText(`${lock}${marker.name}${klass}${sizeText(marker)}${z}${how}`, p.x + radius + 4, p.y - radius - 2);
    }
  }

  draw3d(ctx: CanvasRenderingContext2D, info: SrfViz.View3d) {
    const line = lines3d(ctx, info);
    for (const marker of this.data.drawn.markers) {
      if (this.panel.off.has(`m:${marker.name}`)) continue;
      const p = marker.pose.position;
      ctx.strokeStyle = colorOf(marker, 1);
      ctx.lineWidth = 1.5;
      line([p.x, p.y, 0], [p.x, p.y, p.z]);  // 바닥에서 높이까지 기둥
      const yaw = yawOf(marker.pose.orientation);
      const sc = marker.scale;
      if (sc.x > 0 && sc.y > 0 && sc.z > 0) {  // 부피가 있으면 (scale x·y·z) 자리(가운데)·방향대로 상자
        const c = Math.cos(yaw), sn = Math.sin(yaw);
        const corners = [[1, 1], [1, -1], [-1, -1], [-1, 1]].map(([u, v]) => {
          const dx = (u * sc.x) / 2, dy = (v * sc.y) / 2;
          return [p.x + dx * c - dy * sn, p.y + dx * sn + dy * c];
        });
        const z0 = p.z - sc.z / 2, z1 = p.z + sc.z / 2;
        for (let i = 0; i < 4; ++i) {
          const a = corners[i], b = corners[(i + 1) % 4];
          line([a[0], a[1], z0], [b[0], b[1], z0]);
          line([a[0], a[1], z1], [b[0], b[1], z1]);
          line([a[0], a[1], z0], [a[0], a[1], z1]);
        }
      }
      line([p.x, p.y, p.z], [p.x + Math.cos(yaw) * 0.15, p.y + Math.sin(yaw) * 0.15, p.z]);
      const s = info.project3d(p.x, p.y, p.z);
      if (s) {
        ctx.fillStyle = colorOf(marker, 1);
        ctx.beginPath();
        ctx.arc(s.x, s.y, 4, 0, Math.PI * 2);
        ctx.fill();
        ctx.fillStyle = '#e8eef8';
        ctx.font = '11px system-ui';
        ctx.fillText(`${marker.name}${sizeText(marker)}`, s.x + 6, s.y - 6);
      }
    }
  }
}
