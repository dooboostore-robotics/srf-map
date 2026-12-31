import { t, tr, type Said } from 'srf-viz/i18n';
import type { AppMaps } from './AppMaps.ts';
import defineMapCopy, { type MapCopy } from './MapCopy.ts';
import defineMapMerge, { type MapMerge, type MapToMerge } from './MapMerge.ts';
import type { MapsHost } from './MapsHost.ts';
import type { MapsPanel } from './MapsPanel.ts';
import defineMapUpload, { type MapUpload } from './MapUpload.ts';

const LONG = 3600000;  // ms. 답이 없는 로봇은 게이트웨이가 알린다: 큰 지도 · 느린 와이파이를 여기서 끊지 않는다
const PIECE = 512 * 1024;  // 바이트

/** 이 로봇 (기준 ★) 에 새 지도를 들여온다, 창 셋: 다른 로봇에서 복사 · 이 PC 의 파일 · 합치기. 원본은 그대로 */
export class MapImport {
  constructor(private readonly host: MapsHost, private readonly panel: MapsPanel, private readonly maps: AppMaps) {}

  /** 로봇 (지금 로봇 빼고) → 그 로봇의 지도 → 저장 이름 → 이 로봇에 한 벌 복사 */
  copy() {
    if (this.hasNoRobot()) return;
    const { host, maps } = this, others = maps.others();
    if (!others.length) { host.toast(t('srf-map.maps.there_is_no_other_robot')); return; }
    this.open<MapCopy>(defineMapCopy, { maps, others, copy: async (from, name, as, use) => {
      const app = host.reference();
      host.noteReferenceOnly(t('srf-map.maps.copy_the_map'));
      const copied = await host.callService('map/copy', { from, name, as }, { timeoutMs: LONG, app });
      if (!copied.ok) throw new Error(copied.message || '');
      await this.arrived(as, use, app);
      host.toast(t((tr) => `${maps.label(from)} · ${name} → "${as}": ${use ? tr('srf-map.maps.copied_and_loaded') : tr('srf-map.maps.copied_press_load_to_use')}`), 4000, true);
    } });
  }

  /** 이 PC 의 지도 폴더 (map.yaml · map.pgm · surface.ply …): 조각으로 올리기 (map/upload) → 로봇에 쓰기 (map/upload_end) */
  upload() {
    if (this.hasNoRobot()) return;
    const { host, maps } = this;
    this.open<MapUpload>(defineMapUpload, { maps, upload: async (files, as, use, tell) => {
      const app = host.reference(), id = String(Date.now()) + Math.random();
      host.noteReferenceOnly(t('srf-map.maps.add_map_files'));
      await this.sendPieces(id, files, app, tell);
      tell(t('srf-map.maps.writing_to_the_robot'));
      const written = await host.callService('map/upload_end', { id, as }, { timeoutMs: LONG, app });
      if (!written.ok) throw new Error(written.message || '');
      await this.arrived(as, use, app);
      host.toast(t(use ? 'srf-map.maps.added_and_loaded' : 'srf-map.maps.added_press_load_to_use', as), 4000, true);
    } });
  }
  private async sendPieces(id: string, files: File[], app: string, tell: (text: Said) => void) {
    const total = files.reduce((sum, file) => sum + file.size, 0);
    let sent = 0;
    for (const file of files) {
      for (let from = 0; from === 0 || from < file.size; from += PIECE) {
        const bytes = new Uint8Array(await file.slice(from, from + PIECE).arrayBuffer());
        let text = '';
        for (let i = 0; i < bytes.length; i += 8192) text += String.fromCharCode(...bytes.subarray(i, i + 8192));
        await this.host.callService('map/upload', { id, file: file.name, data: btoa(text) }, { timeoutMs: 60000, app });
        sent += bytes.length;
        tell(t('srf-map.maps.uploading', Math.round((100 * sent) / total)));
      }
    }
  }

  /** 지금 불러온 지도 + 고른 하나 이상 (다른 로봇의 것이면 복사해 쓰고 지운다) → 창을 연 때의 로봇에 새 지도 하나 */
  merge(loaded: string) {
    const { host, maps } = this;
    if (!loaded) { host.toast(t('srf-map.merge.load_first')); return; }
    const id = `${Date.now()}-${Math.random()}`, app = host.reference(), mine = maps.names(app);
    const others: MapToMerge[] = [
      ...mine.filter((name) => name !== loaded).map((name) => ({ app: '', name })),
      ...maps.others().flatMap((other) => maps.names(other).map((name) => ({ app: other, name }))),
    ];
    this.open<MapMerge>(defineMapMerge, { maps, loaded, mine, others, stop: () => host.cancelGoal('map/merge_cancel', { id }, { app }), merge: async (chosen, as, tell) => {
      host.noteReferenceOnly(t('srf-map.merge.merge_maps'));
      const goal = await host.sendGoal('map/merge', { maps: [{ app: '', name: loaded }, ...chosen], mine, name: as, id }, {
        app, timeoutMs: LONG, feedback: ({ progress, stage }) => tell(t((tr) => `${tr('srf-map.merge.merging')} ${Math.round(100 * progress)} % · ${stage}`)),
      });
      const { message } = await goal.result;
      this.choose(as, app);
      host.toast(t('srf-map.merge.merged', as), 6000, true);
      return message;
    } });
  }

  private open<Made extends HTMLElement>(define: (w: Window) => string, parts: Partial<Made>) {
    const { window } = this.host;
    window.document.body.append(Object.assign(window.document.createElement(define(window)), parts));
  }

  private hasNoRobot() {
    if (this.maps.here() || this.host.apps().length < 2) return false;
    this.host.toast(t('srf-map.maps.choose_the_robot_that_gets'));
    return true;
  }

  /** 들여온 지도를 목록에서 골라 둔다. 그 사이 다른 로봇을 골랐으면 그 로봇의 목록은 그대로 */
  private choose(as: string, app: string) { if (app === this.host.reference()) this.panel.choose(as, true); }

  /** use 면 바로 load */
  private async arrived(as: string, use: boolean, app: string) {
    this.choose(as, app);
    if (!use) return;
    const response = await this.host.callService('map/load', { name: as }, { app });
    if (response.result !== 0) throw new Error(tr('srf-map.maps.not_loaded_3', response.result));
  }
}
