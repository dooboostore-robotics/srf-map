import type { InitialPoseHost } from '../initial_pose/InitialPose.ts';
import type { SlamConfigHost } from '../slam_config/SlamConfig.ts';

type Text = SrfViz.Messages[2];
type Done = { ok: boolean; message?: string };
/** app: 이 App 에게 (없으면 그때의 기준 ★) */
export type MapsHost = {
  subscribe(name: 'map_name' | 'map_status', callback: (message: Text, origin: string) => void, options?: SrfViz.TopicOptions): () => void;
  subscribe(name: 'map_list', callback: (message: Text, origin?: string) => void, options: SrfViz.TopicOptions): () => void;
  /** 2D 화면을 지도 전체에 맞춘다 */
  fitMap(): void;
  callService(name: 'map/load', request: { name: string }, options?: SrfViz.CallOptions): Promise<{ result: number }>;
  callService(name: 'map/save' | 'map/delete', request: { name: string }, options?: SrfViz.CallOptions): Promise<{ result: boolean; message?: string }>;
  callService(name: 'map/upload', request: { id: string; file: string; data: string }, options: { timeoutMs: number; app?: string }): Promise<unknown>;
  callService(name: 'map/upload_end', request: { id: string; as: string }, options: { timeoutMs: number; app?: string }): Promise<Done>;
  callService(name: 'map/copy', request: { from: string; name: string; as: string }, options: { timeoutMs: number; app?: string }): Promise<Done>;
  callService(name: 'map/can_merge', request: object): Promise<Done>;
  sendGoal(action: 'map/merge', goal: { maps: { app: string; name: string }[]; mine: string[]; name: string; id: string }, options: SrfViz.GoalOptions<{ progress: number; stage: string }>): Promise<SrfViz.Goal<{ message: string }>>;
  cancelGoal(action: 'map/merge_cancel', params: { id: string }, options: { app: string }): Promise<unknown>;
} & InitialPoseHost & SlamConfigHost;
