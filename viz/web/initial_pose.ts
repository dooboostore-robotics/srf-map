// 지도에서 로봇의 지금 자리 찍기 (initialpose): 누른 곳 = 자리, 끌면 방향. 한 번 보내면 꺼진다. 2D · 3D 탭에서 같다.
//   Map 패널 (maps.ts) 과 Navigation 패널 (srf-nav 의 navigation.ts) 이 이것 하나를 같이 쓴다: 어느 단추로 켜도 둘 다 켜져 보인다
import { t } from 'srf-viz/i18n';
import { button } from 'srf-viz/util';

type Point = { x: number; y: number };
type InitialPoseHost = { onTopic(name: 'slam_status', callback: (message: SrfViz.Messages[2]) => void): () => void } & SrfViz.Host;

const COLOR = '#ff5fa2';
let host: InitialPoseHost, armed = false, slamMode = 'idle';
let draft: Point & { cx: number; cy: number } | null = null;  // 누른 곳 + 끌고 있는 곳
const watchers = new Set<(on: boolean) => void>();

export const initialPoseArmed = () => armed;
export function disarmInitialPose() { arm(false); }

function arm(next: boolean) {
  armed = next;
  draft = null;
  for (const watcher of watchers) watcher(armed);
}

function toggle() {
  if (armed) { arm(false); return; }
  if (slamMode === 'idle') { host.toast(t('srf-map.initial_pose.load_a_map_first')); return; }
  arm(true);
  host.toast(t('srf-map.initial_pose.press_and_drag'), 5000, true);
}

// geometry_msgs/PoseWithCovarianceStamped (kind 13) → initialpose. 기준 ★ 에게만
function send(x: number, y: number, yaw: number) {
  const writer = new host.Writer();
  writer.f64(Date.now() / 1000);
  writer.str('map');
  writer.f64(x); writer.f64(y); writer.f64(0);
  writer.f64(0); writer.f64(0); writer.f64(Math.sin(yaw / 2)); writer.f64(Math.cos(yaw / 2));
  for (let index = 0; index < 36; ++index) writer.f64(index === 0 || index === 7 ? 0.25 : index === 35 ? 0.0685 : 0.0);
  host.noteReferenceOnly('initialpose');
  return host.sendBinary('initialpose', 13, writer.result());
}

function drawArrow(ctx: CanvasRenderingContext2D, from: Point, to: Point) {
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

function install(viewerHost: InitialPoseHost) {
  host = viewerHost;
  const tool = {
    active: () => armed,
    down(world: Point) { draft = { x: world.x, y: world.y, cx: world.x, cy: world.y }; },
    move(world: Point) { if (draft) { draft.cx = world.x; draft.cy = world.y; } },
    cancel() { draft = null; },
    up() {
      if (!draft) return;
      const { x, y } = draft, dx = draft.cx - x, dy = draft.cy - y;
      send(x, y, dx * dx + dy * dy > 1e-4 ? Math.atan2(dy, dx) : 0);
      arm(false);
    },
  };
  host.addMapTool(tool);
  host.add3dTool({  // 바닥에 깔린 2D 지도를 보고 찍는다
    active: tool.active,
    down(pointer) { const at = pointer.onPlane(0); if (at) tool.down(at); return Boolean(at); },
    move(pointer) { const at = pointer.onPlane(0); if (at) tool.move(at); },
    cancel: tool.cancel,
    up: tool.up,
  });
  host.addOverlay({
    order: 51, order3d: 51,
    draw2d(ctx, info) { if (draft) drawArrow(ctx, info.worldToScreen(draft.x, draft.y), info.worldToScreen(draft.cx, draft.cy)); },
    draw3d(ctx, info) {
      const from = draft && info.project3d(draft.x, draft.y, 0.05), to = draft && info.project3d(draft.cx, draft.cy, 0.05);
      if (from && to) drawArrow(ctx, from, to);
    },
  });
  host.onTopic('slam_status', (message) => { slamMode = String(message.data || 'idle'); });
  window.addEventListener('app-reference', () => { slamMode = 'idle'; arm(false); });
}

// row 에 단추를 단다. changed(켜졌나): 다른 지도 도구를 가진 패널이 제 것을 끄게
export function initialPoseButton(viewerHost: InitialPoseHost, row: ParentNode, changed: (on: boolean) => void = () => {}) {
  if (!host) install(viewerHost);
  const made = button(row, t('srf-map.initial_pose.estimate'), toggle);
  watchers.add((on) => { made.className = on ? 'primary' : ''; changed(on); });
  return made;
}
