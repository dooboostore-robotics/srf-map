/** 토픽 하나. hz 가 없다 = 모른다 (붙은 노드가 없다) */
type Topic = { topic: string; type: string; on: boolean; hz?: number; minor?: boolean; note?: string; attention?: boolean };
/** 지금 앱에 적용된 SLAM 구성 (RPC slam/config): core/slam_config.cpp 의 json() */
export type SlamConfig = {
  started: boolean;
  nodes: { name: string; role: SrfViz.Said; plugins: { slot: string; name: string; description: string }[]; features: string[]; notes: string[]; inputs: Topic[]; outputs: Topic[] }[];
  save?: { node: string; faces: boolean; fill_3d: string; initial_3d: string; fill_2d: string; initial_2d: string };
};
export type SlamConfigHost = { callService(name: 'slam/config', request: { app: string; fresh: boolean }): Promise<SlamConfig> } & SrfViz.Host;
