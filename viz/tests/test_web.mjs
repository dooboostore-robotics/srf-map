// 웹 Map 패널 (artifacts/viz/web/srf_map.js) 을 진짜 Chrome 에서, host 만 흉내 내어: 로봇의 자리 (initialpose) 는 놓을 때까지 그대로일 때만 나가고, 지도 저장 · 삭제 · 합치기는 묻고 나서 누를 때의 로봇에게 한 번만 간다.
//   node test_web.mjs <srf-viz 폴더> [srf_map.js]
import assert from 'node:assert/strict';
import { resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const viz = resolve(process.argv[2]), js = process.argv[3] ?? fileURLToPath(new URL('../../artifacts/viz/web/srf_map.js', import.meta.url));
const { playPage } = await import(viz + '/tests/web/play_page.mjs');

// 브라우저 안에서 돈다. sent = 나간 것 [무엇, 받는 App]
const PAGE = async () => {
  const sent = [], topics = {}, tools2 = [], tools3 = [], body = document.createElement('div');
  let star = 'A';
  const answer = { 'map/can_merge': () => ({ ok: true }) };
  document.body.append(body);
  const references = told();
  const hostOf = () => ({  // 플러그인마다 다른 것, 창은 하나
    window, references, targetChanges: told(), subscribe: (name, callback) => { (topics[name] ??= []).push(callback); }, addMapTool: (tool) => tools2.push(tool), add3dTool: (tool) => tools3.push(tool), addOverlay() {},
    callService: async (method, params, { app = star } = {}) => { sent.push([method, app]); return answer[method]?.() ?? {}; }, callServiceToTargets: async () => [],
    publish: (topic) => sent.push([topic, star]), Writer: class { f64() {} str() {} result() { return []; } },
    reference: () => star, targets: () => [star], apps: () => [{ origin: 'A' }, { origin: 'B' }], appLabel: (origin) => origin, noteReferenceOnly() {}, toast() {}, fitMap() {},
    sendGoal: async (action, goal, { app }) => { sent.push([action, app]); return { accepted: true, result: new Promise(() => {}) }; }, cancelGoal: async (action, params, { app }) => { sent.push([action, app]); },
  });
  const host = hostOf(), { InitialPose, default: plugins } = await import('/srf_map.js'), { menu } = plugins.maps(host), { factory: panel } = menu;
  const other = document.createElement('div');
  InitialPose.of(hostOf()).button(other);  // Navigation 패널의 단추
  body.append(panel);
  menu.connected(host, panel);
  await wait(50);
  const pose = panel.querySelector('.pose button'), otherPose = other.querySelector('button'), press = (css) => panel.querySelector(css).click();
  const down = (tools = tools2) => { const tool = tools.find((one) => one.active()); tool?.down(tools === tools2 ? { x: 1, y: 2 } : { onPlane: () => ({ x: 1, y: 2 }) }); return { up: () => tool?.up() }; };
  const choose = (name, mode = 'localization') => { star = name; references.next(name); for (const heard of topics.slam_status) heard({ data: mode }, name); };
  let typed = '', yes = true;
  globalThis.prompt = () => typed;
  globalThis.confirm = () => { sent.push(['asked', yes]); return yes; };
  const maps = () => { for (const heard of topics.map_list) heard({ data: '[{"name":"one"},{"name":"two"}]' }, 'A'); for (const heard of topics.map_name) heard({ data: 'one' }, 'A'); };
  const save = (name, answer) => { typed = name, yes = answer; maps(); press('.save'); };
  const steps = {
    'no map is loaded': () => { choose('A', 'idle'); pose.click(); down().up(); },
    'press and release, once': () => { pose.click(); down().up(); down().up(); },
    'in the 3D view': () => { pose.click(); down(tools3).up(); },
    'the button of the other panel': () => { otherPose.click(); if (pose.className === 'primary') down().up(); },
    'switched off between press and release': () => { pose.click(); const at = down(); otherPose.click(); at.up(); },
    'disarmed between press and release': () => { pose.click(); const at = down(); InitialPose.of(host).disarm(); at.up(); },
    'another robot while it is on': () => { pose.click(); choose('B'); down().up(); },
    'another robot between press and release': () => { pose.click(); const at = down(); choose('B'); at.up(); },
    'another robot while the tab is not shown': () => { pose.click(); menu.disconnected(host, panel); choose('B'); menu.connected(host, panel); down().up(); },
    'SLAM ends between press and release': () => { pose.click(); const at = down(); for (const heard of topics.slam_status) heard({ data: 'idle' }, 'A'); at.up(); },
    'a map is saved under a new name': () => save(' new ', true),
    'saved over one that is there: no': () => save(' one ', false),
    'saved over one that is there: yes': () => save(' one ', true),
    'saved as one/map, which the robot reads as one': () => save('one/map', true),
    'the robot does not answer a delete: not sent again': async () => {
      yes = true;
      maps();
      answer['map/delete'] = () => { throw new Error('map/delete timeout'); };
      press('.erase');
      await wait(2500);
      sent.push(['said', panel.querySelector('.map-status').textContent.includes('srf-map.common.no_answer')]);
    },
    'another robot while the merge window is open': async () => {
      maps();
      press('.merge');
      await wait(50);
      const merge = document.querySelector('srf-map-merge');
      merge.querySelector('.list input').click();
      choose('B');
      merge.querySelector('.start').click();
      merge.querySelector('.cancel').click();
      await wait(20);
      merge.remove();
    },
    'nothing is asked while the tab is not shown': async () => { menu.disconnected(host, panel); sent.length = 0; await wait(5200); sent.push(...sent.splice(0).map(([method]) => ['asked ' + method, ''])); menu.connected(host, panel); },
  };
  const got = {}, quiet = ['slam/config', 'map/can_merge'];
  for (const [name, step] of Object.entries(steps)) {
    choose('A');
    InitialPose.of(host).disarm();
    sent.length = 0;
    await step();
    await wait(20);
    got[name] = sent.filter(([method]) => !quiet.includes(method)).map((one) => one.join(' '));
  }
  return got;
};
const page = await playPage({ '/srf_map.js': js });
const got = await page.evaluate('(' + PAGE + ')()');
await page.close();
assert.deepEqual(got, {
  'no map is loaded': [],
  'press and release, once': ['initialpose A'],
  'in the 3D view': ['initialpose A'],
  'the button of the other panel': ['initialpose A'],
  'switched off between press and release': [],
  'disarmed between press and release': [],
  'another robot while it is on': [],
  'another robot between press and release': [],
  'another robot while the tab is not shown': [],
  'SLAM ends between press and release': [],
  'a map is saved under a new name': ['map/save A'],
  'saved over one that is there: no': ['asked false'],
  'saved over one that is there: yes': ['asked true', 'map/save A'],
  'saved as one/map, which the robot reads as one': [],
  'the robot does not answer a delete: not sent again': ['asked true', 'map/delete A', 'said true'],
  'another robot while the merge window is open': ['map/merge A', 'map/merge_cancel A'],
  'nothing is asked while the tab is not shown': [],
});
console.log('ok');
