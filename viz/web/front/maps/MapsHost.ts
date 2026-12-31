import type { InitialPoseHost } from '../initial_pose/InitialPose.ts';
import type { SlamConfigHost } from '../slam_config/SlamConfig.ts';

type Text = SrfViz.Messages[2];
type Done = { ok: boolean; message?: string };
/** app: 이 App 에게 (없으면 그때의 기준 ★) */
export type MapsHost = {
  onTopic(name: 'map_name' | 'map_status', callback: (message: Text, origin: string) => void, options?: SrfViz.TopicOptions): () => void;
  onTopic(name: 'map_list', callback: (message: Text, origin?: string) => void, options: SrfViz.TopicOptions): () => void;
  /** 돌려주는 것을 부르면 그만 듣는다 */
  onEvent(name: 'map/merge', callback: (said: { id: string; progress: number; stage: string }) => void): () => void;
  /** 2D 화면을 지도 전체에 맞춘다 */
  fitMap(): void;
  rpc(method: 'map/load', params: { name: string }, timeoutMs?: number, app?: string): Promise<{ result: number }>;
  rpc(method: 'map/save' | 'map/delete', params: { name: string }, timeoutMs?: number, app?: string): Promise<{ result: boolean; message?: string }>;
  rpc(method: 'map/upload', params: { id: string; file: string; data: string }, timeoutMs: number, app?: string): Promise<unknown>;
  rpc(method: 'map/upload_end', params: { id: string; as: string }, timeoutMs: number, app?: string): Promise<Done>;
  rpc(method: 'map/copy', params: { from: string; name: string; as: string }, timeoutMs: number, app?: string): Promise<Done>;
  rpc(method: 'map/can_merge', params: object): Promise<Done>;
  rpc(method: 'map/merge', params: { maps: { app: string; name: string }[]; mine: string[]; name: string; id: string }, timeoutMs: number, app: string): Promise<{ message: string }>;
  rpc(method: 'map/merge_cancel', params: { id: string }, timeoutMs: undefined, app: string): Promise<unknown>;
} & InitialPoseHost & SlamConfigHost;
