import { t } from 'srf-viz/i18n';
import type { SurfaceHost } from './SurfaceHost.ts';

const EVERY = 1000;  // ms
const OLD = 3000;  // ms

export interface NodeStatusOptions {
  /** 진단의 이름은 "<노드>: <what>" */
  node(): string;
  what: string;
  /** 글 앞에 적을 것 */
  label: SrfViz.Said;
  /** '' = 적을 것이 없다 */
  show(text: SrfViz.Said): void;
}

/** 노드의 진단에 온 글 그대로: 탈이 났거나 (level > 0) 만드는 중일 때만 — 기다린다 · 다 만들었다 · 꺼짐, 3 초 넘게 소식이 없으면 감춘다 */
export class NodeStatus {
  private readonly told = new Map<string, { message: string; level: number; at: number }>();  // 로봇 꼬리표 → 마지막 진단

  constructor(private readonly host: SurfaceHost, private readonly options: NodeStatusOptions) {
    host.subscribe('diagnostics', (message, origin = '') => {
      const status = message.status.find((one) => one.name === options.node() + ': ' + options.what);
      if (status) { this.told.set(origin, { message: status.message, level: status.level, at: performance.now() }); this.show(); }
    }, { allOrigins: true });
    host.references.subscribe(() => this.show());
    host.window.setInterval(() => this.show(), EVERY);
    this.show();
  }

  private show() {
    const { told, options } = this, reference = this.host.reference();
    const one = told.get(reference ?? '') ?? (reference ? null : [...told.values()].at(-1));
    const shown = one && (one.level > 0 || one.message.startsWith('building: ')) && performance.now() - one.at <= OLD;
    options.show(shown ? t((tr) => tr(options.label) + ' ' + one.message.replace(/^[^:]+/, (head) => tr(head))) : '');  // 글 = "무엇: 자세한 것"
  }
}
