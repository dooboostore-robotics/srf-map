import { t } from 'srf-viz/i18n';
import { button } from 'srf-viz/util';

type Point = { x: number; y: number };
export type InitialPoseHost = { subscribe(name: 'slam_status', callback: (message: SrfViz.Messages[2]) => void): () => void } & SrfViz.Host;

const COLOR = '#ff5fa2';

/**
 * 지도에서 로봇의 지금 자리 찍기 (initialpose): 누른 곳 = 자리, 끌면 방향. 한 번 보내면 꺼진다. 2D · 3D 탭에서 같다.
 * 화면 (window) 마다 하나: Map 패널과 srf-nav 의 Navigation 패널이 같이 쓴다. 어느 단추로 켜도 둘 다 켜져 보인다
 */
export class InitialPose {
  private static readonly made = new WeakMap<Window, InitialPose>();
  private on = false;
  private slamMode = 'idle';
  private draft: Point & { cx: number; cy: number } | null = null;  // 누른 곳 + 끌고 있는 곳
  private readonly watchers = new Set<(on: boolean) => void>();

  static of(host: InitialPoseHost) {
    if (!this.made.has(host.window)) this.made.set(host.window, new InitialPose(host));
    return this.made.get(host.window)!;
  }

  private constructor(private readonly host: InitialPoseHost) {
    const active = () => this.on, cancel = () => { this.draft = null; }, up = () => this.release();
    host.addMapTool({ active, cancel, up, down: (at) => this.press(at), move: (at) => this.drag(at) });
    host.add3dTool({  // 바닥에 깔린 2D 지도를 보고 찍는다
      active, cancel, up,
      down: (pointer) => { const at = pointer.onPlane(0); if (at) this.press(at); return Boolean(at); },
      move: (pointer) => { const at = pointer.onPlane(0); if (at) this.drag(at); },
    });
    host.addOverlay({ order: 51, order3d: 51, draw2d: (context, info) => this.draw2d(context, info), draw3d: (context, info) => this.draw3d(context, info) });
    host.subscribe('slam_status', (message) => { this.slamMode = String(message.data || 'idle'); if (this.slamMode === 'idle') this.arm(false); });
    host.references.subscribe(() => { this.slamMode = 'idle'; this.arm(false); });
  }

  /** 지도를 누르면 자리가 되나 */
  get armed() { return this.on; }
  disarm() { this.arm(false); }

  /** row 에 단추를 단다. changed(켜졌나): 다른 지도 도구를 가진 패널이 제 것을 끄게 */
  button(row: ParentNode, changed: (on: boolean) => void = () => {}) {
    const made = button(row, t('srf-map.initial_pose.estimate'), () => this.toggle());
    this.watchers.add((on) => { made.className = on ? 'primary' : ''; changed(on); });
    return made;
  }

  private arm(on: boolean) {
    this.on = on;
    this.draft = null;
    for (const watcher of this.watchers) watcher(on);
  }

  private toggle() {
    if (this.on) { this.arm(false); return; }
    if (this.slamMode === 'idle') { this.host.toast(t('srf-map.initial_pose.load_a_map_first')); return; }
    this.arm(true);
    this.host.toast(t('srf-map.initial_pose.press_and_drag'), 5000, true);
  }

  private press({ x, y }: Point) { this.draft = { x, y, cx: x, cy: y }; }
  private drag({ x, y }: Point) { if (this.draft) { this.draft.cx = x; this.draft.cy = y; } }
  private release() {
    if (!this.draft) return;
    const { x, y } = this.draft, dx = this.draft.cx - x, dy = this.draft.cy - y;
    this.send(x, y, dx * dx + dy * dy > 1e-4 ? Math.atan2(dy, dx) : 0);
    this.arm(false);
  }

  /** geometry_msgs/PoseWithCovarianceStamped (kind 13) → initialpose. 기준 ★ 에게만 */
  private send(x: number, y: number, yaw: number) {
    const { host } = this, writer = new host.Writer();
    writer.f64(Date.now() / 1000);
    writer.str('map');
    writer.f64(x); writer.f64(y); writer.f64(0);
    writer.f64(0); writer.f64(0); writer.f64(Math.sin(yaw / 2)); writer.f64(Math.cos(yaw / 2));
    for (let index = 0; index < 36; ++index) writer.f64(index === 0 || index === 7 ? 0.25 : index === 35 ? 0.0685 : 0.0);
    host.noteReferenceOnly('initialpose');
    host.publish('initialpose', 13, writer.result());
  }

  private draw2d(context: CanvasRenderingContext2D, info: SrfViz.View2d) {
    const { draft } = this;
    if (draft) this.drawArrow(context, info.worldToScreen(draft.x, draft.y), info.worldToScreen(draft.cx, draft.cy));
  }
  private draw3d(context: CanvasRenderingContext2D, info: SrfViz.View3d) {
    const { draft } = this, from = draft && info.project3d(draft.x, draft.y, 0.05), to = draft && info.project3d(draft.cx, draft.cy, 0.05);
    if (from && to) this.drawArrow(context, from, to);
  }

  private drawArrow(ctx: CanvasRenderingContext2D, from: Point, to: Point) {
    const angle = Math.atan2(to.y - from.y, to.x - from.x);
    ctx.strokeStyle = ctx.fillStyle = COLOR;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(from.x, from.y);
    ctx.lineTo(to.x, to.y);
    ctx.stroke();
    if (Math.hypot(to.x - from.x, to.y - from.y) > 6) {
      ctx.beginPath();
      ctx.moveTo(to.x, to.y);
      ctx.lineTo(to.x - 10 * Math.cos(angle - 0.4), to.y - 10 * Math.sin(angle - 0.4));
      ctx.lineTo(to.x - 10 * Math.cos(angle + 0.4), to.y - 10 * Math.sin(angle + 0.4));
      ctx.closePath();
      ctx.fill();
    }
    ctx.beginPath();
    ctx.arc(from.x, from.y, 5, 0, Math.PI * 2);
    ctx.fill();
  }
}
