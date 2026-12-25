// 저장된 지도 (map_catalog): 고르기 · 불러오기 · 내려놓기 · 저장 · 삭제 · 다른 로봇에서 복사 · 파일로 넣기 · 저장할 때 채우기. 지도를 그리는 것은 map.js, SLAM 을 켜고 끄는 것은 srf-nav 의 slam.js
import { say, t, tr } from '../i18n.js';
import { initialPoseButton } from './initial_pose.js';
import { saveFill, watchSlamConfig } from './slam_config.js';
import { button, buttonRow, row, setLevel } from './util.js';

export function init(host) {
  // load · unload · 채우기 = 대상 모두에게, save · delete · 지도 복사 = 기준 ★ 에게만
  const body = host.addPanel(t('srf-map.common.map'), { route: 'targets', routeNote: t('srf-map.maps.save_delete_copy_only_to') });
  const loadedName = row(body, t('srf-map.maps.loaded_map_3'));
  const mapStatus = row(body, t('srf-map.maps.map_2'));
  // 대상이 여럿이면 로봇마다 한 줄 (불러온 지도) — 위 칸들은 기준 ★ 것
  const perTarget = document.createElement('div');
  perTarget.className = 'muted';
  perTarget.style.cssText = 'font-size:11px;white-space:pre;margin:2px 0 6px';
  body.append(perTarget);
  const mapOf = new Map();   // 꼬리표 → map_name
  const renderPerTarget = () => {
    const targets = host.targets?.() ?? [];
    perTarget.hidden = targets.length < 2;
    perTarget.textContent = targets.map((origin) => `${origin === host.reference() ? '★' : '·'} ${host.appLabel(origin)}  ${mapOf.get(origin) || '-'}`).join('\n');
  };
  host.onTopic('map_name', (message, origin) => { mapOf.set(origin, String(message.data || '')); renderPerTarget(); }, { allOrigins: true });
  window.addEventListener('app-targets', renderPerTarget);
  // 대상 모두에게 같은 rpc — 실패한 로봇만 모아 알린다
  const toTargets = async (method, params, ok = () => true) => {
    const replies = await host.rpcTargets(method, params);
    const failed = replies.filter((reply) => reply.error || !ok(reply.value));
    if (failed.length) throw new Error(failed.map((reply) => `${host.appLabel(reply.origin) || tr('srf-map.maps.robot_2')}: ${reply.error?.message || JSON.stringify(reply.value)}`).join(' · '));
    return replies;
  };

  const mapRow = document.createElement('div');
  mapRow.className = 'field';
  const mapLabel = document.createElement('label');
  say(mapLabel, t('srf-map.common.map'));
  const mapSelect = document.createElement('select');
  mapRow.append(mapLabel, mapSelect);
  say(mapSelect, t('srf-map.maps.name_origin_id_origin_the'), 'title');
  body.append(mapRow);
  // map 목록 = 지금 고른 로봇 것만. 다른 로봇의 지도는 아래 "import" 로 이 로봇에 한 벌 복사해 온다
  const mapLists = new Map();  // 로봇 꼬리표 → 지도 이름들 (그 로봇의 map_list) — import 팝업이 쓴다
  // 로봇 꼬리표 → {지도 이름: {origin, id}} (같은 map_list 에서). origin = 처음 만들 때 정해 안 바뀐다 (같은 계보), id = 고칠 때마다 새로
  //   origin · id 가 같으면 같은 내용의 지도, origin 만 같으면 같은 지도에서 갈라진 것
  const mapIds = new Map();
  const idsOf = (origin, name) => (mapIds.get(origin) ?? mapIds.get(''))?.[name];
  const idText = (origin, name) => { const ids = idsOf(origin, name); return ids?.id ? ` · ${(ids.origin || '').slice(0, 6)}/${ids.id.slice(0, 6)}` : ''; };
  const idLong = (origin, name) => { const ids = idsOf(origin, name); return ids?.id ? ` · origin ${(ids.origin || '').slice(0, 6)} · id ${ids.id.slice(0, 6)}` : ''; };
  const manyRobots = () => (host.apps?.() ?? []).length > 1;
  const focusTag = () => host.reference?.() || '';
  const robotTag = (origin) => host.appLabel?.(origin) || origin;
  const sources = () => (host.apps?.() ?? []).filter((app) => app.origin !== focusTag() && mapLists.has(app.origin));  // 지도 목록을 내는 다른 App
  function renderMapList() {
    const current = mapSelect.value;
    mapSelect.replaceChildren(say(new Option('', ''), t('srf-map.maps.select_a_map')));
    for (const name of mapLists.get(focusTag()) ?? mapLists.get('') ?? []) mapSelect.append(new Option(name + idText(focusTag(), name), name));
    if ([...mapSelect.options].some((option) => option.value === current)) mapSelect.value = current;
  }
  mapSelect.addEventListener('change', () => {
    if (mapSelect.value) {
      host.toast(t('srf-map.maps.chosen_press_load_to_use', mapSelect.value), 4000, true);
    }
  });

  // 지도를 들여오는 창 하나 (다른 로봇에서 · 파일에서 · 합치기): 칸들 · 상태 줄 · 단추 줄. 바깥을 누르면 닫힌다 (closable 이 false 면 그대로)
  function openPopup(titleText, closable = () => true) {
    const overlay = document.createElement('div');
    overlay.style.cssText = 'position:fixed;inset:0;background:rgba(0,0,0,.55);z-index:1000;display:flex;align-items:center;justify-content:center';
    const box = document.createElement('div');
    box.style.cssText = 'background:var(--panel,#10151d);border:1px solid var(--line,#2a3342);border-radius:8px;padding:16px;width:min(380px,92vw);display:grid;gap:10px;color:inherit';
    const field = (label, node) => { const f = document.createElement('div'); f.className = 'field'; const l = document.createElement('label'); say(l, label); f.append(l, node); box.append(f); return node; };
    const title = document.createElement('div');
    say(title, titleText);
    title.style.fontWeight = '600';
    box.append(title);
    const close = () => overlay.remove();
    overlay.addEventListener('pointerdown', (event) => { if (event.target === overlay && closable()) close(); });
    overlay.append(box);
    document.body.append(overlay);
    return { box, field, close };
  }
  const myMaps = () => mapLists.get(focusTag()) ?? mapLists.get('') ?? [];
  // 아직 없는 이름: name, 있으면 name-2, name-3 …
  const freeName = (name) => {
    let free = name;
    for (let n = 2; name && myMaps().includes(free); n += 1) free = `${name}-${n}`;
    return free;
  };
  const nameProblem = (as) => !as || /[\\/]/.test(as);
  const mayReplace = (as) => !myMaps().includes(as) || window.confirm(tr('srf-map.maps.is_already_there_overwrite_it_2', as));
  // 들여온 지도를 목록에서 골라 둔다. use 면 바로 load
  async function arrived(as, use) {
    if (![...mapSelect.options].some((option) => option.value === as)) mapSelect.append(new Option(as, as));
    mapSelect.value = as;
    if (!use) return;
    const response = await host.rpc('map/load', { name: as });
    if (response.result !== 0) throw new Error(tr('srf-map.maps.not_loaded_3', response.result));
  }

  // 이 PC 의 지도 폴더 (map.yaml · map.pgm · surface.ply …) 를 이 로봇에 넣는다: 고르기 → 이름 → 조각으로 올리기 (map/upload) → 로봇에 쓰기 (map/upload_end)
  const MAP_FILES = ['map.yaml', 'map.pgm', 'map.id', 'markers.yaml', 'surface.ply', 'splats.ply', 'slam_state.bin', 'keyframe_clouds.bin'];
  function uploadMap() {
    if (!focusTag() && manyRobots()) { host.toast(t('srf-map.maps.choose_the_robot_that_gets')); return; }
    const { box, field, close } = openPopup(t('srf-map.maps.add_map_files_to', robotTag(focusTag())));
    let files = [];
    const list = document.createElement('div');
    const status = document.createElement('div');
    list.className = 'muted';
    status.className = 'muted';
    say(list, t('srf-map.maps.choose_the_map_folder_or'));
    const picks = buttonRow(box);
    const pick = (label, folder) => {
      const chooser = document.createElement('input');
      chooser.type = 'file';
      chooser.multiple = true;
      chooser.webkitdirectory = folder;
      chooser.addEventListener('change', () => {
        files = [...chooser.files].filter((file) => MAP_FILES.includes(file.name) && file.webkitRelativePath.split('/').length <= 2);  // 고른 폴더의 바로 안
        const missing = ['map.yaml', 'map.pgm'].filter((name) => !files.some((file) => file.name === name));
        if (missing.length) { files = []; say(list, t('srf-map.maps.not_a_map_folder_missing', missing.join(', '))); return; }
        list.textContent = files.map((file) => `${file.name} (${(file.size / 1e6).toFixed(1)} MB)`).join(' · ');
        if (folder || !nameInput.value) nameInput.value = freeName(files[0].webkitRelativePath.split('/')[0] || 'map');
      });
      button(picks, label, () => { chooser.value = ''; chooser.click(); });
    };
    pick(t('srf-map.maps.choose_a_folder'), true);
    pick(t('srf-map.maps.choose_files'), false);
    box.append(list);
    const nameInput = field(t('srf-map.maps.save_as'), document.createElement('input'));
    box.append(status);
    const actions = buttonRow(box);
    const upload = async (use) => {
      const as = nameInput.value.trim();
      if (!files.length) { say(status, t('srf-map.maps.choose_the_map_folder_or')); return; }
      if (nameProblem(as)) { say(status, t('srf-map.maps.the_name_is_empty_or')); return; }
      if (!mayReplace(as)) return;
      const locked = [...box.querySelectorAll('button')];
      for (const node of locked) node.disabled = true;
      try {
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
            say(status, t('srf-map.maps.uploading', Math.round((100 * sent) / total)));
          }
        }
        say(status, t('srf-map.maps.writing_to_the_robot'));
        const written = await host.rpc('map/upload_end', { id, as }, 3600000);
        if (!written.ok) throw new Error(written.message || '');
        await arrived(as, use);
        host.toast(t(use ? 'srf-map.maps.added_and_loaded' : 'srf-map.maps.added_press_load_to_use', as), 4000, true);
        close();
      } catch (error) {
        say(status, t('srf-map.common.failed_2', error.message));
        for (const node of locked) node.disabled = false;
      }
    };
    button(actions, t('srf-map.maps.add_and_use'), () => upload(true), 'primary');
    button(actions, t('srf-map.maps.add_only'), () => upload(false));
    button(actions, t('srf-map.common.cancel'), close);
  }

  // 다른 로봇에서 지도를 가져온다: 로봇 (지금 로봇 빼고) → 그 로봇의 지도 → 저장 이름 → 이 로봇에 한 벌 복사 (원본은 그대로)
  function importMap() {
    const here = focusTag();
    const others = (host.apps?.() ?? []).filter((app) => app.origin !== here);
    if (!here && manyRobots()) { host.toast(t('srf-map.maps.choose_the_robot_that_gets')); return; }
    if (!others.length) { host.toast(t('srf-map.maps.there_is_no_other_robot')); return; }
    const { box, field, close } = openPopup(t('srf-map.maps.copy_a_map_of_another_2', robotTag(here)));
    const robotPick = field(t('srf-map.maps.robot'), document.createElement('select'));
    for (const robot of others) robotPick.append(new Option(robotTag(robot.origin), robot.origin));
    const mapPick = field(t('srf-map.common.map'), document.createElement('select'));
    const nameInput = field(t('srf-map.maps.save_as'), document.createElement('input'));
    const status = document.createElement('div');
    status.className = 'muted';
    box.append(status);
    let edited = false;
    nameInput.addEventListener('input', () => { edited = true; });
    // 기본 이름 = 원본 지도 이름 그대로 (이 로봇에 이미 있으면 -2, -3 …). 어디서 왔는지는 origin id 가 말해 준다
    const suggest = () => {
      if (!edited) nameInput.value = freeName(mapPick.value) || '';
    };
    const fill = () => {
      mapPick.replaceChildren(...(mapLists.get(robotPick.value) ?? []).map((name) => new Option(name + idText(robotPick.value, name), name)));
      say(status, mapPick.options.length ? '' : t('srf-map.maps.that_robot_has_no_maps'));
      suggest();
    };
    robotPick.addEventListener('change', fill);
    mapPick.addEventListener('change', suggest);
    fill();
    const actions = buttonRow(box);
    const copy = async (use) => {
      const as = nameInput.value.trim();
      if (!mapPick.value) { say(status, t('srf-map.maps.choose_a_map_to_copy')); return; }
      if (nameProblem(as)) { say(status, t('srf-map.maps.the_name_is_empty_or')); return; }
      if (!mayReplace(as)) return;
      for (const node of actions.querySelectorAll('button')) node.disabled = true;
      say(status, t('srf-map.maps.copying_a_large_map_takes'));
      try {
        host.noteReferenceOnly(t('srf-map.maps.copy_the_map'));
        const copied = await host.rpc('map/copy', { from: robotPick.value, name: mapPick.value, as }, 3600000);  // 답이 없는 로봇은 게이트웨이가 알린다: 큰 지도 · 느린 와이파이를 여기서 끊지 않는다
        if (!copied.ok) throw new Error(copied.message || '');
        await arrived(as, use);
        host.toast(t((tr) => `${robotTag(robotPick.value)} · ${mapPick.value} → "${as}": ${use ? tr('srf-map.maps.copied_and_loaded') : tr('srf-map.maps.copied_press_load_to_use')}`), 4000, true);
        close();
      } catch (error) {
        say(status, t('srf-map.common.failed_2', error.message));
        for (const node of actions.querySelectorAll('button')) node.disabled = false;
      }
    };
    button(actions, t('srf-map.maps.copy_and_use'), () => copy(true), 'primary');
    button(actions, t('srf-map.maps.copy_only'), () => copy(false));
    button(actions, t('srf-map.common.cancel'), close);
  }

  // 지도 합치기: 지금 불러온 지도 + 고른 하나 이상 (다른 로봇의 것이면 복사해 쓰고 지운다) → 보는 로봇에 새 지도 하나. 원본은 그대로
  function mergeMaps() {
    const here = focusTag();
    const mine = myMaps();
    if (!loadedMap) { host.toast(t('srf-map.merge.load_first')); return; }
    const { box, field, close } = openPopup(t('srf-map.merge.title', robotTag(here)), () => !running);
    const muted = (text = '') => { const node = document.createElement('div'); node.className = 'muted'; box.append(say(node, text)); return node; };
    muted(t('srf-map.merge.choose', loadedMap));
    const list = document.createElement('div');
    list.style.cssText = 'max-height:40vh;overflow:auto;display:grid;gap:4px';
    const picks = [];
    const add = (app, name) => {
      const label = document.createElement('label');
      const check = document.createElement('input');
      check.type = 'checkbox';
      label.append(check, ` ${app ? `${robotTag(app)} · ` : ''}${name}${idText(app || here, name)}`);
      list.append(label);
      picks.push({ app, name, check });
    };
    for (const name of mine) if (name !== loadedMap) add('', name);
    for (const robot of sources()) for (const name of mapLists.get(robot.origin)) add(robot.origin, name);
    box.append(list);
    const nameInput = field(t('srf-map.maps.save_as'), document.createElement('input'));
    nameInput.value = freeName(`${loadedMap}-merged`);
    const status = muted();
    status.style.whiteSpace = 'pre-line';
    if (!picks.length) say(status, t('srf-map.merge.no_other_map'));
    const actions = buttonRow(box);
    const id = `${Date.now()}-${Math.random()}`;
    let running = false;
    const start = button(actions, t('srf-map.merge.merge'), async () => {
      const chosen = picks.filter((pick) => pick.check.checked);
      const as = nameInput.value.trim();
      if (!chosen.length) { say(status, t('srf-map.merge.choose_one')); return; }
      if (nameProblem(as)) { say(status, t('srf-map.maps.the_name_is_empty_or')); return; }
      if (mine.includes(as)) { say(status, t('srf-map.merge.name_taken', as)); return; }
      running = true;
      start.disabled = true;
      say(status, t('srf-map.merge.merging'));
      const off = host.onEvent('map/merge', (said) => { if (said.id === id) say(status, t((tr) => `${tr('srf-map.merge.merging')} ${Math.round(100 * said.progress)} % · ${said.stage}`)); });
      try {
        host.noteReferenceOnly(t('srf-map.merge.merge_maps'));
        const maps = [{ app: '', name: loadedMap }, ...chosen.map(({ app, name }) => ({ app, name }))];
        const done = await host.rpc('map/merge', { maps, mine, name: as, id }, 3600000);
        await arrived(as, false);
        host.toast(t('srf-map.merge.merged', as), 6000, true);
        say(status, done.message);
        say(cancel, t('srf-map.merge.close'));
      } catch (error) {
        say(status, t('srf-map.merge.not_merged', error.message));
        start.disabled = false;
      } finally {
        off();
        running = false;
      }
    }, 'primary');
    const cancel = button(actions, t('srf-map.common.cancel'), () => (running ? host.rpc('map/merge_cancel', { id }) : close()));
  }

  // 지도 칸 바로 아래: 다른 로봇의 지도를 이 로봇으로 복사해 온다 (로봇이 여럿일 때만)
  const importRow = buttonRow(body);
  const importButton = button(importRow, t('srf-map.maps.copy_a_map_from_another'), () => importMap());
  importButton.style.width = '100%';
  button(buttonRow(body), t('srf-map.maps.add_map_files'), () => uploadMap()).style.width = '100%';
  const syncImport = () => { importRow.hidden = !manyRobots(); };
  syncImport();

  const mergeButton = button(buttonRow(body), t('srf-map.merge.merge_maps'), mergeMaps);
  mergeButton.style.width = '100%';
  const syncMerge = () => host.rpc('map/can_merge', {}).then((reply) => {
    mergeButton.disabled = !reply.ok;
    say(mergeButton, reply.ok ? '' : t('srf-map.merge.no_node'), 'title');
  }, () => { mergeButton.disabled = true; });
  mergeButton.disabled = true;
  setInterval(syncMerge, 5000);
  window.addEventListener('app-reference', syncMerge);

  const buttons = buttonRow(body);
  initialPoseButton(host, buttonRow(body)).style.width = '100%';  // 지도를 불러온 다음 하는 일
  let loadedMap = '';
  button(buttons, t('srf-map.maps.load'), async () => {
    if (!mapSelect.value) { host.toast(t('srf-map.maps.choose_a_map')); return; }
    const name = mapSelect.value;
    try {
      await toTargets('map/load', { name }, (value) => value.result === 0);
    } catch (error) {
      setLevel(mapStatus, t('srf-map.maps.not_loaded_4', error.message), 'bad');
    }
  });
  button(buttons, t('srf-map.maps.unload'), async () => {
    try {
      await toTargets('map/unload', {});
    } catch (error) {
      setLevel(mapStatus, t('srf-map.maps.not_unloaded', error.message), 'bad');
    }
  });
  // 저장/삭제는 로봇 링크가 잠깐 끊겨도 유실되지 않게 몇 번 재시도한다.
  const failed = (kind, name) => (kind === 'save' ? t('srf-map.maps.not_saved', name) : t('srf-map.maps.not_deleted', name));
  async function sendPending(kind, name) {
    const method = kind === 'save' ? 'map/save' : 'map/delete';
    host.noteReferenceOnly(kind === 'save' ? t('srf-map.maps.save_the_map') : t('srf-map.maps.delete_the_map_2'));
    setLevel(mapStatus, kind === 'save' ? t('srf-map.maps.saving', name) : t('srf-map.maps.deleting', name), 'warn');
    for (let tries = 1; tries <= 3; tries += 1) {
      try {
        const response = await host.rpc(method, { name });
        if (response.result) {
          if (kind === 'save' && response.message) setLevel(mapStatus, t('srf-map.maps.saved_3', name, response.message), 'warn');
          return;
        }
      } catch (error) {
        if (tries === 3) {
          setLevel(mapStatus, t((tr) => `${tr(failed(kind, name))} (${error.message})`), 'bad');
          return;
        }
      }
      if (tries < 3) await new Promise((resolve) => setTimeout(resolve, 1000));
    }
    setLevel(mapStatus, failed(kind, name), 'bad');
  }
  button(buttons, t('srf-map.maps.save'), () => {
    const name = window.prompt(tr('srf-map.maps.name_of_the_map'), `map_${new Date().toISOString().slice(0, 16).replace(/[:T]/g, '')}`);
    if (name) sendPending('save', name.trim());
  });
  button(buttons, t('srf-map.common.delete'), () => {
    const name = mapSelect.value;
    if (!name) {
      host.toast(t('srf-map.maps.choose_the_map_to_delete'));
      return;
    }
    if (!window.confirm(tr('srf-map.common.delete_2', name))) return;
    sendPending('delete', name);
  }, 'danger');

  host.onTopic('map_name', (message) => {
    const name = String(message.data || '');
    loadedMap = name;
    setLevel(loadedName, name ? name + idLong(focusTag(), name) : t('srf-map.maps.none'), name ? 'ok' : '');
    mapSelect.value = name;
  });
  host.onTopic('map_status', (message) => {
    const text = message.data || '-';
    setLevel(mapStatus, text);
    // 지도 load 직후에는 지도 전체가 보이게 맞춘다 (새로고침 없이 바로 보이도록)
    if (text.startsWith('loaded ')) {
      if (host.fitMap) host.fitMap();
    }
  });
  host.onTopic('map_list', (message, origin) => {  // 모든 로봇의 목록 (한 대면 그 로봇 것): [{name, origin, id}, ...]
    let maps;
    try { maps = JSON.parse(String(message.data || '[]')); } catch { return; }
    if (!Array.isArray(maps)) return;
    mapLists.set(origin || '', maps.map((map) => map.name).filter(Boolean));
    mapIds.set(origin || '', Object.fromEntries(maps.map((map) => [map.name, { origin: map.origin, id: map.id }])));
    renderMapList();
    if (loadedMap) setLevel(loadedName, loadedMap + idLong(focusTag(), loadedMap), 'ok');
  }, { allOrigins: true });
  setInterval(() => { renderMapList(); syncImport(); }, 2000);  // 로봇이 붙고 떨어지거나 보는 로봇이 바뀌면 다시
  // 보는 로봇을 바꾸면 앞 로봇의 값을 지운다 — 새 로봇의 마지막 값은 코어가 곧 다시 준다
  window.addEventListener('app-reference', () => {
    for (const node of [loadedName, mapStatus]) setLevel(node, '-');
    renderMapList();
  });

  let refresh = () => {};
  const renderFill = saveFill(host, body, () => refresh());
  refresh = watchSlamConfig(host, body, renderFill);
}
