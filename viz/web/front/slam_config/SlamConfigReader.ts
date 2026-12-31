import type { SlamConfig, SlamConfigHost } from './SlamConfig.ts';

const EVERY = 2000;  // ms

/**
 * 지금 앱에 적용된 SLAM 구성을 읽는다: 도는 노드 · 플러그인 · 켜진 기능 · 받는 값 · 내는 값과 Hz. 보이는 동안만 (start · stop) 묻는다.
 * 이름표를 여기에 박지 않는다 — 라이다 앱이면 라이다가 나온다. SLAM 패널 (srf-nav) · Map 패널 (채우기) 과 앱의 패널 (예: rgbd-slam) 이 같이 쓴다
 */
export class SlamConfigReader {
  private turn = 0;  // 늦게 온 답이 새 값을 덮지 않게
  private known = true;
  private timer = 0;

  /** draw(구성 | null = 모른다: 앱이 없거나 옛 게이트웨이) */
  constructor(private readonly host: SlamConfigHost, private readonly draw: (config: SlamConfig | null) => void) {
    host.references.subscribe(() => { ++this.turn; draw(null); if (this.timer) this.read(); });
  }

  start() {
    if (this.timer) return;
    this.timer = this.host.window.setInterval(() => this.read(), EVERY);
    this.read();
  }
  stop() {
    this.host.window.clearInterval(this.timer);
    this.timer = 0;
  }

  /** 지금 읽는다. fresh: 게이트웨이가 들고 있던 것 말고 새로 */
  async read(fresh = false) {
    if (!this.known) return;
    const { host } = this, mine = ++this.turn;
    const config = await host.callService('slam/config', { app: host.reference(), fresh }).catch((error) => {
      if (/unknown method/.test(error?.message ?? error)) this.known = false;  // 옛 게이트웨이: 새로고침 전까지 다시 묻지 않는다
      return null;
    });
    if (mine === this.turn) this.draw(config);
  }
}
