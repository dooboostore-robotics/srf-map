// 저장된 지도 (map_catalog): 고르기 · 불러오기 · 내려놓기 · 저장 · 삭제 · 다른 로봇에서 복사 · 저장할 때 채우기. 지도를 그리는 것은 map.js, SLAM 을 켜고 끄는 것은 srf-nav 의 slam.js
import { tr } from '../i18n.js';
import { saveFill, watchSlamConfig } from './slam_config.js';
import { button, buttonRow, row, setLevel } from './util.js';

export function init(host) {
  // load · unload · 채우기 = 대상 모두에게, save · delete · 지도 복사 = 기준 ★ 에게만
  const body = host.addPanel(tr('srf-map.common.map'), { route: 'targets', routeNote: tr('srf-map.maps.save_delete_copy_only_to') });
  const loadedName = row(body, tr('srf-map.maps.loaded_map_3'));
  const mapStatus = row(body, tr('srf-map.maps.map_2'));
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
  mapLabel.textContent = tr('srf-map.common.map');
  const mapSelect = document.createElement('select');
  mapRow.append(mapLabel, mapSelect);
  mapSelect.title = tr('srf-map.maps.name_origin_id_origin_the');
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
  function renderMapList() {
    const current = mapSelect.value;
    mapSelect.replaceChildren(new Option(tr('srf-map.maps.select_a_map'), ''));
    for (const name of mapLists.get(focusTag()) ?? mapLists.get('') ?? []) mapSelect.append(new Option(name + idText(focusTag(), name), name));
    if ([...mapSelect.options].some((option) => option.value === current)) mapSelect.value = current;
  }
  mapSelect.addEventListener('change', () => {
    if (mapSelect.value) {
      host.toast(tr('srf-map.maps.chosen_press_load_to_use', mapSelect.value), 4000, true);
    }
  });

  // 다른 로봇에서 지도를 가져온다: 로봇 (지금 로봇 빼고) → 그 로봇의 지도 → 저장 이름 → 이 로봇에 한 벌 복사 (원본은 그대로)
  function importMap() {
    const here = focusTag();
    const others = (host.apps?.() ?? []).filter((app) => app.origin !== here);
    if (!here && manyRobots()) { host.toast(tr('srf-map.maps.choose_the_robot_that_gets')); return; }
    if (!others.length) { host.toast(tr('srf-map.maps.there_is_no_other_robot')); return; }
    const overlay = document.createElement('div');
    overlay.style.cssText = 'position:fixed;inset:0;background:rgba(0,0,0,.55);z-index:1000;display:flex;align-items:center;justify-content:center';
    const box = document.createElement('div');
    box.style.cssText = 'background:var(--panel,#10151d);border:1px solid var(--line,#2a3342);border-radius:8px;padding:16px;width:min(380px,92vw);display:grid;gap:10px;color:inherit';
    const field = (label, node) => { const f = document.createElement('div'); f.className = 'field'; const l = document.createElement('label'); l.textContent = label; f.append(l, node); box.append(f); return node; };
    const title = document.createElement('div');
    title.textContent = tr('srf-map.maps.copy_a_map_of_another_2', robotTag(here));
    title.style.fontWeight = '600';
    box.append(title);
    const robotPick = field(tr('srf-map.maps.robot'), document.createElement('select'));
    for (const robot of others) robotPick.append(new Option(robotTag(robot.origin), robot.origin));
    const mapPick = field(tr('srf-map.common.map'), document.createElement('select'));
    const nameInput = field(tr('srf-map.maps.save_as'), document.createElement('input'));
    const status = document.createElement('div');
    status.className = 'muted';
    box.append(status);
    let edited = false;
    nameInput.addEventListener('input', () => { edited = true; });
    // 기본 이름 = 원본 지도 이름 그대로 (이 로봇에 이미 있으면 -2, -3 …). 어디서 왔는지는 origin id 가 말해 준다
    const suggest = () => {
      if (edited) return;
      const mine = mapLists.get(here) ?? mapLists.get('') ?? [];
      let name = mapPick.value;
      for (let n = 2; name && mine.includes(name); n += 1) name = `${mapPick.value}-${n}`;
      nameInput.value = name || '';
    };
    const fill = () => {
      mapPick.replaceChildren(...(mapLists.get(robotPick.value) ?? []).map((name) => new Option(name + idText(robotPick.value, name), name)));
      status.textContent = mapPick.options.length ? '' : tr('srf-map.maps.that_robot_has_no_maps');
      suggest();
    };
    robotPick.addEventListener('change', fill);
    mapPick.addEventListener('change', suggest);
    fill();
    const actions = buttonRow(box);
    const close = () => overlay.remove();
    const copy = async (use) => {
      const as = nameInput.value.trim();
      if (!mapPick.value) { status.textContent = tr('srf-map.maps.choose_a_map_to_copy'); return; }
      if (!as || /[\\/]/.test(as)) { status.textContent = tr('srf-map.maps.the_name_is_empty_or'); return; }
      if ((mapLists.get(here) ?? mapLists.get('') ?? []).includes(as) && !window.confirm(tr('srf-map.maps.is_already_there_overwrite_it_2', as))) return;
      for (const node of actions.querySelectorAll('button')) node.disabled = true;
      status.textContent = tr('srf-map.maps.copying_a_large_map_takes');
      try {
        host.noteReferenceOnly(tr('srf-map.maps.copy_the_map'));
        const copied = await host.rpc('map/copy', { from: robotPick.value, name: mapPick.value, as }, 3600000);  // 답이 없는 로봇은 게이트웨이가 알린다: 큰 지도 · 느린 와이파이를 여기서 끊지 않는다
        if (!copied.ok) throw new Error(copied.message || '');
        // 복사한 지도를 목록에서 골라 둔다 — "복사하고 사용" 이면 바로 load
        if (![...mapSelect.options].some((option) => option.value === as)) mapSelect.append(new Option(as, as));
        mapSelect.value = as;
        if (use) {
          const response = await host.rpc('map/load', { name: as });
          if (response.result !== 0) throw new Error(tr('srf-map.maps.not_loaded_3', response.result));
        }
        host.toast(`${robotTag(robotPick.value)} · ${mapPick.value} → "${as}": ${use ? tr('srf-map.maps.copied_and_loaded') : tr('srf-map.maps.copied_press_load_to_use')}`, 4000, true);
        close();
      } catch (error) {
        status.textContent = tr('srf-map.common.failed_2', error.message);
        for (const node of actions.querySelectorAll('button')) node.disabled = false;
      }
    };
    button(actions, tr('srf-map.maps.copy_and_use'), () => copy(true), 'primary');
    button(actions, tr('srf-map.maps.copy_only'), () => copy(false));
    button(actions, tr('srf-map.common.cancel'), close);
    overlay.addEventListener('pointerdown', (event) => { if (event.target === overlay) close(); });
    overlay.append(box);
    document.body.append(overlay);
  }

  // 지도 칸 바로 아래: 다른 로봇의 지도를 이 로봇으로 복사해 온다 (로봇이 여럿일 때만)
  const importRow = buttonRow(body);
  const importButton = button(importRow, tr('srf-map.maps.copy_a_map_from_another'), () => importMap());
  importButton.style.width = '100%';
  const syncImport = () => { importRow.hidden = !manyRobots(); };
  syncImport();

  const buttons = buttonRow(body);
  let loadedMap = '';
  button(buttons, tr('srf-map.maps.load'), async () => {
    if (!mapSelect.value) { host.toast(tr('srf-map.maps.choose_a_map')); return; }
    const name = mapSelect.value;
    try {
      await toTargets('map/load', { name }, (value) => value.result === 0);
    } catch (error) {
      setLevel(mapStatus, tr('srf-map.maps.not_loaded_4', error.message), 'bad');
    }
  });
  button(buttons, tr('srf-map.maps.unload'), async () => {
    try {
      await toTargets('map/unload', {});
    } catch (error) {
      setLevel(mapStatus, tr('srf-map.maps.not_unloaded', error.message), 'bad');
    }
  });
  // 저장/삭제는 로봇 링크가 잠깐 끊겨도 유실되지 않게 몇 번 재시도한다.
  const failed = (kind, name) => (kind === 'save' ? tr('srf-map.maps.not_saved', name) : tr('srf-map.maps.not_deleted', name));
  async function sendPending(kind, name) {
    const method = kind === 'save' ? 'map/save' : 'map/delete';
    host.noteReferenceOnly(kind === 'save' ? tr('srf-map.maps.save_the_map') : tr('srf-map.maps.delete_the_map_2'));
    setLevel(mapStatus, kind === 'save' ? tr('srf-map.maps.saving', name) : tr('srf-map.maps.deleting', name), 'warn');
    for (let tries = 1; tries <= 3; tries += 1) {
      try {
        const response = await host.rpc(method, { name });
        if (response.result) {
          if (kind === 'save' && response.message) setLevel(mapStatus, tr('srf-map.maps.saved_3', name, response.message), 'warn');
          return;
        }
      } catch (error) {
        if (tries === 3) {
          setLevel(mapStatus, `${failed(kind, name)} (${error.message})`, 'bad');
          return;
        }
      }
      if (tries < 3) await new Promise((resolve) => setTimeout(resolve, 1000));
    }
    setLevel(mapStatus, failed(kind, name), 'bad');
  }
  button(buttons, tr('srf-map.maps.save'), () => {
    const name = window.prompt(tr('srf-map.maps.name_of_the_map'), `map_${new Date().toISOString().slice(0, 16).replace(/[:T]/g, '')}`);
    if (name) sendPending('save', name.trim());
  });
  button(buttons, tr('srf-map.common.delete'), () => {
    const name = mapSelect.value;
    if (!name) {
      host.toast(tr('srf-map.maps.choose_the_map_to_delete'));
      return;
    }
    if (!window.confirm(tr('srf-map.common.delete_2', name))) return;
    sendPending('delete', name);
  }, 'danger');

  host.onTopic('map_name', (message) => {
    const name = String(message.data || '');
    loadedMap = name;
    setLevel(loadedName, name ? name + idLong(focusTag(), name) : tr('srf-map.maps.none'), name ? 'ok' : '');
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
