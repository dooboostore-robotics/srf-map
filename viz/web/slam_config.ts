// 지금 앱에 적용된 SLAM 구성 (RPC slam/config, C++ core/slam_config.hpp): 도는 노드 · 플러그인 · 켜진 기능 · 받는 값 · 내는 값과 Hz.
//   이름표를 여기에 박지 않는다 — 라이다 앱이면 라이다가 나온다. SLAM 패널 (srf-nav) · Map 패널 (채우기) 과 앱의 패널 (예: rgbd-slam 의 SLAM Test) 이 같이 쓴다
import { t } from 'srf-viz/i18n';
import defineSaveFill, { type SaveFill } from './SaveFill.ts';
import defineSlamConfigView, { type SlamConfigView } from './SlamConfigView.ts';

/** 토픽 하나. hz 가 없다 = 모른다 (붙은 노드가 없다) */
type Topic = { topic: string; type: string; on: boolean; hz?: number; minor?: boolean; note?: string; attention?: boolean };
/** core/slam_config.cpp 의 json() */
export type SlamConfig = {
  started: boolean;
  nodes: { name: string; role: SrfViz.Said; plugins: { slot: string; name: string; description: string }[]; features: string[]; notes: string[]; inputs: Topic[]; outputs: Topic[] }[];
  save?: { node: string; faces: boolean; fill_3d: string; initial_3d: string; fill_2d: string; initial_2d: string };
};
export type SlamConfigHost = { rpc(method: 'slam/config', params: { app: string; fresh: boolean }): Promise<SlamConfig> } & SrfViz.Host;
type Parameters = { results?: SrfViz.ParameterResult[] };

// body 가 보이는 동안 2 초마다 묻는다. draw(구성 | null = 모른다: 앱이 없거나 옛 게이트웨이). 돌려주는 것: 지금 다시 읽기
export function watchSlamConfig(host: SlamConfigHost, body: HTMLElement, draw: (config: SlamConfig | null) => void) {
  let turn = 0, known = true;
  const read = async (fresh = false) => {
    if (!known) return;
    const mine = ++turn, app = host.reference();
    const config = await host.rpc('slam/config', { app, fresh }).catch((error) => {
      if (/unknown method/.test(error?.message ?? error)) known = false;  // 옛 게이트웨이: 새로고침 전까지 다시 묻지 않는다
      return null;
    });
    if (mine === turn) draw(config);
  };
  const tick = () => { if (body.offsetParent !== null) read(); };
  setInterval(tick, 2000);
  window.addEventListener('app-reference', () => { ++turn; draw(null); tick(); });
  tick();
  return () => read(true);
}

// slow: 위치 (odom) 를 내는 노드의 값이 이 Hz 아래면 빨갛게 (손에 든 카메라: 장 사이가 벌어지면 돌기를 놓친다)
export function drawSlamConfig(into: HTMLElement, config: SlamConfig | null, { slow = 0 } = {}) {
  const tag = defineSlamConfigView(window);
  if (into.firstElementChild?.localName !== tag) into.replaceChildren(document.createElement(tag));
  (into.firstElementChild as SlamConfigView).show(config, slow);
}

// 저장할 때의 채우기 두 칸. 돌려주는 것: 구성이 올 때마다 부를 것
export function saveFill(host: SlamConfigHost, parent: ParentNode, refresh: () => void) {
  const fill = document.createElement(defineSaveFill(window)) as SaveFill;
  let node = '';
  fill.refresh = refresh;
  fill.set = async (parameter, value) => {
    const replies = await host.rpcTargets<Parameters>('params/set', { node, parameters: { [parameter]: value } });  // 대상 모두에게 (start SLAM 과 같다)
    const failed = replies.filter(({ value: answer }) => !answer?.results?.[0]?.successful);
    return failed.length ? t((tr) => failed.map(({ origin, value: answer, error }) => `${host.appLabel(origin) || tr('srf-map.maps.robot_2')}: ${error?.message || answer?.results?.[0]?.reason || tr('srf-map.common.no_answer')}`).join(' · ')) : '';
  };
  parent.append(fill);
  window.addEventListener('app-reference', () => fill.clear());
  return (config: SlamConfig | null) => {
    node = config?.save?.node ?? node;
    fill.show(config);
  };
}
