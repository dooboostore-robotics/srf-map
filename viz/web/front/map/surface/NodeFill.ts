import { FillChoice, fillControl } from 'srf-viz/fill_choice';
import { t } from 'srf-viz/i18n';
import { appName } from '../../app_name.ts';
import type { ParameterReply, SurfaceHost } from './SurfaceHost.ts';

const EVERY = 5000;  // ms

export interface NodeFillOptions {
  label: SrfViz.Said;
  help: SrfViz.Said;
  /** 노드 이름 */
  node(): string;
  /** 노드가 있는 것을 안다: 답이 없으면 늦은 것뿐이다 */
  late?(): boolean;
  /** 칸이 보이나 */
  shown(): boolean;
}

/** 구멍 채우기 고르기 (Style 옆): 재구성 노드나 스플랫 노드의 fill_holes. 대상 모두에게, 노드가 있을 때만 보인다 */
export class NodeFill {
  private readonly fills = new Map<string, FillChoice>();  // 로봇 이름 → 그 로봇의 칸 (앱이 [시작] 에서 새 id 로 다시 떠도 고른 값이 남는다)
  private readonly control: ReturnType<typeof fillControl>;
  private fill = new FillChoice();
  private turn = 0;  // 늦게 온 답이 새 값을 덮지 않게
  private error = '';

  constructor(private readonly host: SurfaceHost, private readonly options: NodeFillOptions) {
    const { window } = host;
    this.control = fillControl(window.document.createDocumentFragment(), options.label, options.help, (value) => this.pick(value));
    host.references.subscribe(() => this.restart());
    window.setInterval(() => { if (options.shown()) this.read(); }, EVERY);  // 다른 화면이 바꾼 것 · 늦게 붙은 노드
    this.restart();
  }

  get line() { return this.control.line; }

  /** 다른 노드로 바뀌었다: 다시 읽는다 */
  again() {
    this.fills.clear();
    this.restart();
  }

  private restart() {
    const name = appName(this.host.reference());
    if (!this.fills.has(name)) this.fills.set(name, new FillChoice());
    this.fill = this.fills.get(name)!;
    this.fill.value = this.error = '';
    this.control.reset();
    this.show();
    this.read();
  }

  private show() {
    this.line.hidden = !this.fill.value;
    this.control.render(this.fill, this.error);
  }

  private async read() {
    const { host, fill, options } = this, mine = ++this.turn, node = options.node(), origin = host.reference();
    const reply = node ? await host.getParameters(node, ['fill_holes', 'fill_holes_initial']).then((answer) => answer.values, () => null) : null;
    const text = (value: unknown) => (typeof value === 'string' ? value : '');
    if (mine !== this.turn || (!text(reply?.fill_holes) && options.late?.())) return;  // 노드가 있는데 답이 늦은 것이면 그대로 둔다
    const send = fill.read(text(reply?.fill_holes), text(reply?.fill_holes_initial));
    this.show();
    if (!send) return;
    const failed = await host.callService('params/set', this.change(send), { timeoutMs: 10000, app: origin || undefined }).then((value) => this.failures([{ origin, value }]), (error: Error) => this.failures([{ origin, error }]));
    if (mine !== this.turn) return;
    this.error = failed;
    this.read();
  }

  private async pick(want: string) {
    const { fill, control } = this, mine = ++this.turn;
    fill.picked = want;
    this.error = '';
    control.busy(true);
    const replies = await this.host.callServiceToTargets<ParameterReply>('params/set', this.change(want));
    control.busy(false);
    if (mine !== this.turn) return;  // 그 사이 로봇이 바뀌었다
    this.error = this.failures(replies);
    if (!this.error) fill.value = want;  // 받았다. 거절됐으면 옛 값
    this.show();
    this.read();
  }

  private change(value: string) { return { node: this.options.node(), parameters: { fill_holes: value } }; }

  private failures(replies: SrfViz.TargetReply<ParameterReply>[]) {
    return replies.map(({ origin, value, error }) => {
      const result = value?.results?.[0];
      return result?.successful ? '' : t((tr) => `${this.host.appLabel(origin) || tr('srf-map.maps.robot_2')}: ${error?.message || result?.reason || tr('srf-map.common.no_answer')}`);
    }).filter(Boolean).join(' · ');
  }
}
