import type { SurfaceHost } from './surface/SurfaceHost.ts';

export type MapHost = {
  subscribe(name: 'map_list' | 'map_name', callback: (message: SrfViz.Messages[2], origin: string) => void, options: SrfViz.TopicOptions): () => void;
  latest(name: 'map'): SrfViz.Grid | undefined;
  latest(name: 'slam_status'): SrfViz.Messages[2] | undefined;
  callService(name: 'map/image', request: { name: string; offset: number }, options: { timeoutMs: number; app: string }): Promise<{ ok: boolean; message?: string; yaml?: string; total: number; pgm?: string }>;
  /** 바닥에 깔 지도: undefined = 로봇마다 자기 것 · 꼬리표 = 그 로봇의 것 · 'static' = 플러그인이 그린다 */
  setMapSource(source?: string): void;
  mapSource(): string | undefined;
  /** 로봇 줄에 덧붙일 것 */
  setViewAppExtra(extra: (origin: string) => { note: SrfViz.Said; tone: string }): void;
} & SurfaceHost;
