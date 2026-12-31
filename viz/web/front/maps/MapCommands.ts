import { t, tr } from 'srf-viz/i18n';
import type { MapsHost } from './MapsHost.ts';
import type { MapsPanel } from './MapsPanel.ts';

/** 지도 불러오기 · 내려놓기 (대상 모두에게), 저장 · 삭제 (기준 ★ 에게만) */
export class MapCommands {
  constructor(private readonly host: MapsHost, private readonly panel: MapsPanel) {}

  async load(name: string) {
    await this.toTargets('map/load', { name }, (value) => value.result === 0).catch((error) => this.panel.showStatus(t('srf-map.maps.not_loaded_4', error.message), 'bad'));
  }
  async unload() {
    await this.toTargets('map/unload', {}, () => true).catch((error) => this.panel.showStatus(t('srf-map.maps.not_unloaded', error.message), 'bad'));
  }
  save(name: string) { return this.send('map/save', name, t('srf-map.maps.save_the_map'), t('srf-map.maps.saving', name), t('srf-map.maps.not_saved', name)); }
  erase(name: string) { return this.send('map/delete', name, t('srf-map.maps.delete_the_map_2'), t('srf-map.maps.deleting', name), t('srf-map.maps.not_deleted', name)); }

  /** 한 번만 보낸다: 답이 없어도 로봇은 했을 수 있고, 그 사이 다른 지도를 불러왔으면 다시 보낸 저장이 그것을 이 이름으로 덮는다 */
  private async send(method: 'map/save' | 'map/delete', name: string, what: SrfViz.Said, going: SrfViz.Said, failed: SrfViz.Said) {
    const { host, panel } = this;
    host.noteReferenceOnly(what);
    panel.showStatus(going, 'warn');
    try {
      const response = await host.callService(method, { name });
      if (!response.result) panel.showStatus(failed, 'bad');
      else if (method === 'map/save' && response.message) panel.showStatus(t('srf-map.maps.saved_3', name, response.message), 'warn');
    } catch (error) {  // 했는지 모른다
      panel.showStatus(t((tr) => `${tr(what)} · ${name}: ${tr('srf-map.common.no_answer')} (${(error as Error).message})`), 'bad');
    }
  }

  /** 대상 모두에게 같은 서비스 — 실패한 로봇만 모아 던진다 */
  private async toTargets(method: string, params: object, ok: (value: { result?: number }) => boolean) {
    const { host } = this, replies = await host.callServiceToTargets<{ result?: number }>(method, params), failed = replies.filter((reply) => reply.error || !ok(reply.value!));
    if (failed.length) throw new Error(failed.map((reply) => `${host.appLabel(reply.origin) || tr('srf-map.maps.robot_2')}: ${reply.error?.message || JSON.stringify(reply.value)}`).join(' · '));
  }
}
