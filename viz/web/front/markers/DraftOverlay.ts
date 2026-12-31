import type { MarkersPanel } from './MarkersPanel.ts';

/** 그리는 중인 구역 (표시를 꺼도 보인다) */
export class DraftOverlay implements SrfViz.Overlay {
  constructor(private readonly panel: MarkersPanel) {}

  draw2d(ctx: CanvasRenderingContext2D, { worldToScreen }: SrfViz.View2d) {
    const { panel } = this;
    if (panel.draft.length) {  // 그리는 중
      ctx.strokeStyle = 'rgba(255,255,255,0.9)';
      ctx.setLineDash([4, 3]);
      ctx.beginPath();
      panel.draft.forEach((d, i) => {
        const p = worldToScreen(d.x, d.y);
        i ? ctx.lineTo(p.x, p.y) : ctx.moveTo(p.x, p.y);
      });
      ctx.stroke();
      ctx.setLineDash([]);
      for (const d of panel.draft) {
        const p = worldToScreen(d.x, d.y);
        ctx.fillStyle = '#fff';
        ctx.fillRect(p.x - 3, p.y - 3, 6, 6);
      }
    }
  }
}
