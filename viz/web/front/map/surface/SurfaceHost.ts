import { t } from 'srf-viz/i18n';

export type Picker = HTMLElementTagNameMap['srf-viz-topic-picker'];
/** 토픽 고르개 하나를 더한다 */
export type Pick = (choice: Parameters<Picker['start']>[1]) => Picker;
export type ParameterReply = { results?: SrfViz.ParameterResult[] };
/** 토픽 이름: 점 · 면 · 스플랫 노드 (C++ 의 Map3dTopics) */
export type SurfaceOptions = { points?: string; mesh?: string; splats?: string };
export type SurfaceHost = {
  subscribe(name: 'diagnostics', callback: (message: SrfViz.Messages[10], origin?: string) => void, options: SrfViz.TopicOptions): () => void;
  latest(name: 'map_name' | 'map_list'): SrfViz.Messages[2] | undefined;
  latest(name: string): SrfViz.Messages[21] | undefined;
  callService(name: 'map/get_mesh', request: { topic: string }, options: { timeoutMs: number; app?: string }): Promise<SrfViz.Messages[24]>;
  callService(name: 'params/set', request: { node: string; parameters: Record<string, unknown> }, options: { timeoutMs: number; app?: string }): Promise<ParameterReply>;
} & Parameters<Picker['start']>[0];
/** 0 = 지금 쌓는 것, 1 = 불러온 지도 */
export type Part = 0 | 1;

/** 떠난 App 의 꼬리표인가 (다시 켜면 id 가 바뀐다). '' = 꼬리표가 없는 App 은 아니다 */
export const leftFrom = (host: SurfaceHost) => {
  const here = new Set(host.apps().map((app) => app.origin));
  return (origin: string) => origin !== '' && !here.has(origin);
};
/** 큰 것이 몇 % 왔나. '' = 오는 중이 아니다 */
export const receiving = (host: SurfaceHost, what: SrfViz.Said, topic: string, origin: string) => {
  const text = host.receivingText(topic, origin);
  return text && t('srf-map.map_surface.receiving', what, text);
};
