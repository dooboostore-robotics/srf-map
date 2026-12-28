// 저장된 지도 (map_catalog): 고르기 · 불러오기 · 내려놓기 · 저장 · 삭제 · 다른 로봇에서 복사 · 파일로 넣기 · 저장할 때 채우기. 지도를 그리는 것은 map.ts, SLAM 을 켜고 끄는 것은 srf-nav 의 slam.ts
import { t, tr } from 'srf-viz/i18n';
import { initialPoseButton } from './initial_pose.ts';
import type { SavedMap } from './map.ts';
import type { SavedMaps } from './map_window.ts';
import defineMapCopy, { type MapCopy } from './MapCopy.ts';
import defineMapMerge, { type MapMerge } from './MapMerge.ts';
import defineMapsPanel, { type MapsPanel } from './MapsPanel.ts';
import defineMapUpload, { type MapUpload } from './MapUpload.ts';
import { saveFill, watchSlamConfig, type SlamConfigHost } from './slam_config.ts';

type Text = SrfViz.Messages[2];
type Done = { ok: boolean; message?: string };
type MapsHost = {
  onTopic(name: 'map_name' | 'map_status', callback: (message: Text, origin: string) => void, options?: SrfViz.TopicOptions): () => void;
  onTopic(name: 'map_list', callback: (message: Text, origin?: string) => void, options: SrfViz.TopicOptions): () => void;
  /** 돌려주는 것을 부르면 그만 듣는다 */
  onEvent(name: 'map/merge', callback: (said: { id: string; progress: number; stage: string }) => void): () => void;
  /** 2D 화면을 지도 전체에 맞춘다 */
  fitMap(): void;
  rpc(method: 'map/load', params: { name: string }): Promise<{ result: number }>;
  rpc(method: 'map/save' | 'map/delete', params: { name: string }): Promise<{ result: boolean; message?: string }>;
  rpc(method: 'map/upload', params: { id: string; file: string; data: string }, timeoutMs: number): Promise<unknown>;
  rpc(method: 'map/upload_end', params: { id: string; as: string }, timeoutMs: number): Promise<Done>;
  rpc(method: 'map/copy', params: { from: string; name: string; as: string }, timeoutMs: number): Promise<Done>;
  rpc(method: 'map/can_merge', params: object): Promise<Done>;
  rpc(method: 'map/merge', params: { maps: { app: string; name: string }[]; mine: string[]; name: string; id: string }, timeoutMs: number): Promise<{ message: string }>;
  rpc(method: 'map/merge_cancel', params: { id: string }): Promise<unknown>;
} & Parameters<typeof initialPoseButton>[0] & SlamConfigHost;

export function maps(host: MapsHost) {
  // load · unload · 채우기 = 대상 모두에게, save · delete · 지도 복사 = 기준 ★ 에게만
  const body = host.addPanel(t('srf-map.common.map'), { route: 'targets', routeNote: t('srf-map.maps.save_delete_copy_only_to') });
  const panel = document.createElement(defineMapsPanel(window)) as MapsPanel;
  let loadedMap = '';

  // map 목록 = 지금 고른 로봇 것만. 다른 로봇의 지도는 "copy" 로 이 로봇에 한 벌 복사해 온다
  const lists = new Map<string, string[]>();  // 로봇 꼬리표 → 지도 이름들 (그 로봇의 map_list)
  // 로봇 꼬리표 → {지도 이름: {origin, id}} (같은 map_list 에서). origin = 처음 만들 때 정해 안 바뀐다 (같은 계보), id = 고칠 때마다 새로
  //   origin · id 가 같으면 같은 내용의 지도, origin 만 같으면 같은 지도에서 갈라진 것
  const ids = new Map<string, Record<string, Pick<SavedMap, 'origin' | 'id'>>>();
  const idsOf = (app: string, name: string) => { const of = (ids.get(app) ?? ids.get(''))?.[name]; return of?.id ? { origin: (of.origin || '').slice(0, 6), id: of.id.slice(0, 6) } : null; };
  const idLong = (name: string) => { const of = idsOf(host.reference(), name); return of ? ` · origin ${of.origin} · id ${of.id}` : ''; };
  const saved: SavedMaps = {
    here: () => host.reference(),
    label: (app) => host.appLabel(app) || app,
    names: (app) => lists.get(app) ?? (app === host.reference() ? lists.get('') : undefined) ?? [],
    idText(app, name) { const of = idsOf(app, name); return of ? ` · ${of.origin}/${of.id}` : ''; },
    freeName(name) {
      let free = name;
      for (let n = 2; name && saved.names(saved.here()).includes(free); n += 1) free = `${name}-${n}`;
      return free;
    },
  };
  const others = () => host.apps().map((app) => app.origin).filter((app) => app !== saved.here());
  const manyApps = () => host.apps().length > 1;
  const showList = () => panel.showList(saved.names(saved.here()).map((name) => ({ name, text: name + saved.idText(saved.here(), name) })));

  // 대상이 여럿이면 로봇마다 한 줄 (불러온 지도) — 위 칸들은 기준 ★ 것
  const mapOf = new Map<string, string>();  // 꼬리표 → map_name
  const showTargets = () => {
    const targets = host.targets();
    panel.showTargets(targets.length < 2 ? [] : targets.map((origin) => `${origin === host.reference() ? '★' : '·'} ${host.appLabel(origin)}  ${mapOf.get(origin) || '-'}`));
  };
  // 대상 모두에게 같은 rpc — 실패한 로봇만 모아 알린다
  const toTargets = async (method: string, params: object, ok: (value: { result?: number }) => boolean = () => true) => {
    const replies = await host.rpcTargets<{ result?: number }>(method, params);
    const failed = replies.filter((reply) => reply.error || !ok(reply.value!));
    if (failed.length) throw new Error(failed.map((reply) => `${host.appLabel(reply.origin) || tr('srf-map.maps.robot_2')}: ${reply.error?.message || JSON.stringify(reply.value)}`).join(' · '));
  };
  // 들여온 지도를 목록에서 골라 둔다. use 면 바로 load
  async function arrived(as: string, use: boolean) {
    panel.choose(as, true);
    if (!use) return;
    const response = await host.rpc('map/load', { name: as });
    if (response.result !== 0) throw new Error(tr('srf-map.maps.not_loaded_3', response.result));
  }
  const missing = () => {
    if (saved.here() || !manyApps()) return false;
    host.toast(t('srf-map.maps.choose_the_robot_that_gets'));
    return true;
  };

  // 다른 로봇에서 지도를 가져온다: 로봇 (지금 로봇 빼고) → 그 로봇의 지도 → 저장 이름 → 이 로봇에 한 벌 복사 (원본은 그대로)
  panel.copy = () => {
    if (missing()) return;
    if (!others().length) { host.toast(t('srf-map.maps.there_is_no_other_robot')); return; }
    const copy = document.createElement(defineMapCopy(window)) as MapCopy;
    Object.assign(copy, { maps: saved, others: others() });
    copy.copy = async (from, name, as, use) => {
      host.noteReferenceOnly(t('srf-map.maps.copy_the_map'));
      const copied = await host.rpc('map/copy', { from, name, as }, 3600000);  // 답이 없는 로봇은 게이트웨이가 알린다: 큰 지도 · 느린 와이파이를 여기서 끊지 않는다
      if (!copied.ok) throw new Error(copied.message || '');
      await arrived(as, use);
      host.toast(t((tr) => `${saved.label(from)} · ${name} → "${as}": ${use ? tr('srf-map.maps.copied_and_loaded') : tr('srf-map.maps.copied_press_load_to_use')}`), 4000, true);
    };
    document.body.append(copy);
  };

  // 이 PC 의 지도 폴더 (map.yaml · map.pgm · surface.ply …) 를 이 로봇에 넣는다: 조각으로 올리기 (map/upload) → 로봇에 쓰기 (map/upload_end)
  panel.upload = () => {
    if (missing()) return;
    const upload = document.createElement(defineMapUpload(window)) as MapUpload;
    upload.maps = saved;
    upload.upload = async (files, as, use, tell) => {
      host.noteReferenceOnly(t('srf-map.maps.add_map_files'));
      const id = String(Date.now()) + Math.random();
      const total = files.reduce((sum, file) => sum + file.size, 0);
      let sent = 0;
      for (const file of files) {
        for (let from = 0; from === 0 || from < file.size; from += 512 * 1024) {
          const bytes = new Uint8Array(await file.slice(from, from + 512 * 1024).arrayBuffer());
          let text = '';
          for (let i = 0; i < bytes.length; i += 8192) text += String.fromCharCode(...bytes.subarray(i, i + 8192));
          await host.rpc('map/upload', { id, file: file.name, data: btoa(text) }, 60000);
          sent += bytes.length;
          tell(t('srf-map.maps.uploading', Math.round((100 * sent) / total)));
        }
      }
      tell(t('srf-map.maps.writing_to_the_robot'));
      const written = await host.rpc('map/upload_end', { id, as }, 3600000);
      if (!written.ok) throw new Error(written.message || '');
      await arrived(as, use);
      host.toast(t(use ? 'srf-map.maps.added_and_loaded' : 'srf-map.maps.added_press_load_to_use', as), 4000, true);
    };
    document.body.append(upload);
  };

  // 지도 합치기: 지금 불러온 지도 + 고른 하나 이상 (다른 로봇의 것이면 복사해 쓰고 지운다) → 보는 로봇에 새 지도 하나. 원본은 그대로
  panel.merge = () => {
    if (!loadedMap) { host.toast(t('srf-map.merge.load_first')); return; }
    const merge = document.createElement(defineMapMerge(window)) as MapMerge;
    const id = `${Date.now()}-${Math.random()}`, mine = saved.names(saved.here());
    Object.assign(merge, { maps: saved, loaded: loadedMap, others: [
      ...mine.filter((name) => name !== loadedMap).map((name) => ({ app: '', name })),
      ...others().flatMap((app) => (lists.get(app) ?? []).map((name) => ({ app, name }))),
    ] });
    merge.merge = async (chosen, as, tell) => {
      const off = host.onEvent('map/merge', (said) => { if (said.id === id) tell(t((tr) => `${tr('srf-map.merge.merging')} ${Math.round(100 * said.progress)} % · ${said.stage}`)); });
      try {
        host.noteReferenceOnly(t('srf-map.merge.merge_maps'));
        const done = await host.rpc('map/merge', { maps: [{ app: '', name: loadedMap }, ...chosen], mine, name: as, id }, 3600000);
        await arrived(as, false);
        host.toast(t('srf-map.merge.merged', as), 6000, true);
        return done.message;
      } finally {
        off();
      }
    };
    merge.stop = () => host.rpc('map/merge_cancel', { id });
    document.body.append(merge);
  };
  const askMerge = () => host.rpc('map/can_merge', {}).then((reply) => panel.showMerge(reply.ok, reply.ok ? '' : t('srf-map.merge.no_node')), () => panel.showMerge(false));

  panel.toast = host.toast;
  panel.load = (name) => toTargets('map/load', { name }, (value) => value.result === 0).catch((error) => panel.showStatus(t('srf-map.maps.not_loaded_4', error.message), 'bad'));
  panel.unload = () => toTargets('map/unload', {}).catch((error) => panel.showStatus(t('srf-map.maps.not_unloaded', error.message), 'bad'));
  // 저장/삭제는 로봇 링크가 잠깐 끊겨도 유실되지 않게 몇 번 재시도한다.
  async function sendPending(method: 'map/save' | 'map/delete', name: string) {
    const saving = method === 'map/save', failed = saving ? t('srf-map.maps.not_saved', name) : t('srf-map.maps.not_deleted', name);
    host.noteReferenceOnly(saving ? t('srf-map.maps.save_the_map') : t('srf-map.maps.delete_the_map_2'));
    panel.showStatus(saving ? t('srf-map.maps.saving', name) : t('srf-map.maps.deleting', name), 'warn');
    for (let tries = 1; tries <= 3; tries += 1) {
      try {
        const response = await host.rpc(method, { name });
        if (response.result) {
          if (saving && response.message) panel.showStatus(t('srf-map.maps.saved_3', name, response.message), 'warn');
          return;
        }
      } catch (error) {
        if (tries === 3) {
          panel.showStatus(t((tr) => `${tr(failed)} (${(error as Error).message})`), 'bad');
          return;
        }
      }
      if (tries < 3) await new Promise((resolve) => setTimeout(resolve, 1000));
    }
    panel.showStatus(failed, 'bad');
  }
  panel.save = (name) => sendPending('map/save', name);
  panel.erase = (name) => sendPending('map/delete', name);
  panel.pose = initialPoseButton(host, new DocumentFragment());  // 지도를 불러온 다음 하는 일
  body.append(panel);

  const showApps = () => panel.showCopy(manyApps());
  showApps();
  setInterval(askMerge, 5000);
  window.addEventListener('app-reference', askMerge);
  host.onTopic('map_name', (message, origin) => { mapOf.set(origin, String(message.data || '')); showTargets(); }, { allOrigins: true });
  window.addEventListener('app-targets', showTargets);
  host.onTopic('map_name', (message) => {
    loadedMap = String(message.data || '');
    panel.showLoaded(loadedMap ? loadedMap + idLong(loadedMap) : t('srf-map.maps.none'), loadedMap ? 'ok' : '');
    panel.choose(loadedMap);
  });
  host.onTopic('map_status', (message) => {
    const text = message.data || '-';
    panel.showStatus(text);
    // 지도 load 직후에는 지도 전체가 보이게 맞춘다 (새로고침 없이 바로 보이도록)
    if (text.startsWith('loaded ')) host.fitMap();
  });
  host.onTopic('map_list', (message, origin) => {  // 모든 로봇의 목록 (한 대면 그 로봇 것): [{name, origin, id}, ...]
    let maps: SavedMap[];
    try { maps = JSON.parse(String(message.data || '[]')); } catch { return; }
    if (!Array.isArray(maps)) return;
    lists.set(origin || '', maps.map((map) => map.name).filter(Boolean));
    ids.set(origin || '', Object.fromEntries(maps.map((map) => [map.name, { origin: map.origin, id: map.id }])));
    showList();
    if (loadedMap) panel.showLoaded(loadedMap + idLong(loadedMap), 'ok');
  }, { allOrigins: true });
  setInterval(() => { showList(); showApps(); }, 2000);  // 로봇이 붙고 떨어지거나 보는 로봇이 바뀌면 다시
  // 보는 로봇을 바꾸면 앞 로봇의 값을 지운다 — 새 로봇의 마지막 값은 코어가 곧 다시 준다
  window.addEventListener('app-reference', () => {
    panel.showLoaded('-');
    panel.showStatus('-');
    showList();
  });

  let refresh = () => {};
  const renderFill = saveFill(host, body, () => refresh());
  refresh = watchSlamConfig(host, body, renderFill);
}
