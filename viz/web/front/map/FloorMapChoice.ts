import { t, tr } from 'srf-viz/i18n';
import { appName } from '../app_name.ts';
import { MapLists, type MapIds } from '../MapLists.ts';
import defineFloorMap, { type FloorMap } from './FloorMap.ts';
import type { GridImages } from './GridImages.ts';
import type { GridPoints } from './GridPoints.ts';
import type { MapHost } from './MapHost.ts';
import { fetchGrid } from './saved_grid.ts';

type Robot = { origin: string; name: string };
type Group = { ids?: MapIds; robots: Robot[] };
type Choice = { kind: 'own' } | { kind: 'live'; origin: string; robots: { origin: string; name?: undefined }[] } | { kind: 'map' } & Group;
/** 고른 것 (주소의 floor): 'live,로봇' = 그 로봇의 지금 지도, 'map,로봇,지도 이름,origin,id' = 저장된 지도 */
type Pick = { kind: 'live' | 'map'; robot: string; name?: string; ids?: MapIds | null };

const EVERY = 1500;  // ms
const short = (id?: string) => String(id || '').slice(0, 6);

/**
 * 여러 로봇을 한 지도 위에: 2D · 3D 오른쪽 아래에서 바닥에 깔 지도 하나를 고른다 → 체크한 로봇들 (TF · 모델) 이 그 위에 그려진다. 지도 = 로봇들의 저장된 지도 (map_list) + 지금 지도 (live).
 *   맨 위 "공통": origin · id 가 같은 지도 (같은 내용) 를 가진 로봇이 둘 이상이면 한 줄로 묶는다.
 *   그 지도를 불러와 쓰는 로봇이 있으면 그 로봇의 지도 (map 토픽) 를, 아무도 안 쓰면 저장된 지도 (map.pgm) 를 받아 와 그린다.
 *   shortcut: 로봇마다 map 좌표가 같다고 본다 (같은 지도를 불러와 localization 한 로봇끼리만 맞는다), 받아 온 저장 지도는 2D 칸만 (3D 표면 없음)
 */
export class FloorMapChoice {
  private readonly lists = new MapLists();
  private readonly loaded = new Map<string, string>();  // 로봇 꼬리표 → 불러온 지도 이름
  private readonly panel: FloorMap;
  private choices = new Map<string, Choice>();  // 고르는 칸의 값 → 고른 것
  private picked = 'own';  // 지금 값
  private pick: Pick | null;  // null = 로봇마다 자기 지도
  private drawn = '';
  private fetched: { key: string; grid: SrfViz.Grid } | null = null;
  private fetching = '';
  /** 받아 온 저장 지도: 로봇마다가 아니라 한 번 (once) 바닥에 */
  readonly overlay: SrfViz.Overlay;

  constructor(private readonly host: MapHost, images: GridImages, points: GridPoints) {
    const { window } = host, saved = () => (host.mapSource() === 'static' ? this.fetched?.grid : undefined);
    this.pick = this.kept();
    this.panel = window.document.createElement(defineFloorMap(window)) as FloorMap;
    this.panel.choose = (value) => this.choose(value);
    this.overlay = {
      order: 10, once: true,
      draw2d() { const grid = saved(); if (grid) host.draw.grid2d(grid, images.of, 1.0); },
      draw3d(context, info) { points.draw(context, info, saved()); },
    };
    host.addSceneControl(this.panel);
    host.setViewAppExtra((origin) => this.noteOf(origin));
    host.subscribe('map_list', ({ data }, origin) => { if (this.lists.take(String(data || ''), origin)) this.render(); }, { allOrigins: true });
    host.subscribe('map_name', ({ data }, origin) => { this.loaded.set(origin || '', String(data || '')); this.apply(); }, { allOrigins: true });
    window.setInterval(() => this.render(), EVERY);
    this.render();
  }

  private kept(): Pick | null {
    const [kind, robot, name, origin, id] = this.host.router.getSearchParams().getAll('floor');
    return kind === 'live' || kind === 'map' ? { kind, robot, name, ids: id ? { origin, id } : null } : null;
  }
  private keep() {
    const { pick } = this;
    this.host.router.replaceUpsertSearchParam({ floor: pick ? [pick.kind, pick.robot, ...(pick.kind === 'map' ? [pick.name!, ...(pick.ids?.id ? [pick.ids.origin!, pick.ids.id] : [])] : [])] : [] });
  }

  private label(origin: string) { return this.host.appLabel(origin) || origin; }
  private chosen(): Choice { return this.choices.get(this.picked) || { kind: 'own' }; }

  private choose(value: string) {
    this.picked = value;
    const choice = this.chosen();
    this.pick = choice.kind === 'own' ? null : { kind: choice.kind, robot: appName(choice.robots[0].origin), name: choice.robots[0].name, ids: choice.kind === 'map' ? choice.ids : undefined };
    this.keep();
    this.apply();
  }

  /** 같은 지도 (origin · id 같음) 끼리 묶는다 */
  private groups(robots: string[]) {
    const groups = new Map<string, Group>();
    for (const origin of robots) {
      for (const name of this.lists.names(origin)) {
        const ids = this.lists.idsOf(origin, name), key = ids?.id ? `${ids.origin}/${ids.id}` : `${origin}\t${name}`;
        if (!groups.has(key)) groups.set(key, { ids, robots: [] });
        groups.get(key)!.robots.push({ origin, name });
      }
    }
    return groups;
  }

  private render() {
    const robots = this.host.apps().map((app) => app.origin), groups = this.groups(robots);
    const now = JSON.stringify([robots.map((origin) => this.label(origin)), [...groups].map(([key, group]) => [key, group.robots]), this.pick]);
    if (now === this.drawn) return this.apply();
    this.drawn = now;
    const shown: Parameters<FloorMap['show']>[1] = [], choices = new Map<string, Choice>([['own', { kind: 'own' }]]);
    const common = new Map([...groups].filter(([, group]) => group.ids?.id && new Set(group.robots.map((robot) => robot.origin)).size > 1));
    const option = (key: string, group: Group, text: string) => {
      choices.set('map:' + key, { kind: 'map', ...group });
      return { value: 'map:' + key, text };
    };
    if (common.size) {
      shown.push({ label: t('srf-map.map.common_the_same_map_same'), options: [...common].map(([key, group]) =>
        option(key, group, `${group.robots[0].name} · ${short(group.ids!.origin)}/${short(group.ids!.id)} — ${[...new Set(group.robots.map((robot) => this.label(robot.origin)))].join(', ')}`)) });
    }
    for (const origin of robots) {
      choices.set('live:' + origin, { kind: 'live', origin, robots: [{ origin }] });
      const options: { value: string; text: SrfViz.Said }[] = [{ value: 'live:' + origin, text: t('srf-map.map.current_map_live', this.label(origin)) }];
      for (const [key, group] of groups) {
        const mine = group.robots.find((robot) => robot.origin === origin);
        if (mine && !common.has(key)) options.push(option(key, group, `${this.label(origin)}-${mine.name}${group.ids?.id ? ` · ${short(group.ids.origin)}/${short(group.ids.id)}` : ''}`));
      }
      shown.push({ label: this.label(origin), options });
    }
    this.choices = choices;
    this.picked = this.valueOfPick();
    this.panel.show({ value: 'own', text: t('srf-map.map.each_robots_own_map_drawn') }, shown, this.picked);
    this.apply();
  }

  /** 저장한 고르기 → 지금 목록의 값 (같은 지도는 origin · id 로 찾는다 — 로봇이 바뀌거나 공통으로 묶여도 그대로) */
  private valueOfPick() {
    const { pick } = this;
    if (!pick) return 'own';
    for (const [value, choice] of this.choices) {
      if (choice.kind === 'own' || choice.kind !== pick.kind) continue;
      if (choice.kind === 'live') { if (appName(choice.origin) === pick.robot) return value; continue; }
      if (pick.ids?.id ? choice.ids?.id === pick.ids.id && choice.ids?.origin === pick.ids.origin : choice.robots.some((robot) => appName(robot.origin) === pick.robot && robot.name === pick.name)) return value;
    }
    return 'own';
  }

  /** 고른 것을 그리기에 반영: 그 지도를 불러와 쓰는 로봇 → 그 로봇의 지도 (live). 아무도 → 저장 지도를 받아 와서 */
  private apply() {
    const { host, panel, loaded } = this, choice = this.chosen();
    if (choice.kind === 'own') { host.setMapSource(undefined); panel.showNote(t('srf-map.map.draws_each_robots_own_map')); return; }
    if (choice.kind === 'live') { host.setMapSource(choice.origin); panel.showNote(t('srf-map.map.the_map_uses_now', this.label(choice.origin), loaded.get(choice.origin) || t('srf-map.map.slam_running'))); return; }
    const using = choice.robots.filter((robot) => loaded.get(robot.origin) === robot.name);
    const common = new Set(choice.robots.map((robot) => robot.origin)).size > 1, told = (text: SrfViz.Said) => (common ? t((tr) => `${tr('srf-map.map.common_map')} · ${tr(text)}`) : text);
    if (using.length) {
      host.setMapSource(using[0].origin);
      panel.showNote(told(t('srf-map.map.robots_using_this_map_drawn', using.map((robot) => this.label(robot.origin)).join(', '))), common);
      return;
    }
    const key = choice.ids?.id || `${choice.robots[0].origin}\t${choice.robots[0].name}`;
    host.setMapSource('static');
    if (this.fetched?.key === key) { panel.showNote(told(t('srf-map.map.no_robot_uses_this_map')), common); return; }
    if (this.fetching === key) return;
    this.fetching = key;
    panel.showNote(t('srf-map.map.getting_the_saved_map'), common);
    fetchGrid(host, choice.robots[0]).then((grid) => { this.fetched = { key, grid }; this.fetching = ''; this.apply(); })
      .catch((error) => { this.fetching = ''; panel.showNote(t('srf-map.map.cannot_get_the_map', error.message), common); });
  }

  /** 왼쪽 아래 로봇 줄: 그 로봇이 지금 보는 지도. 바닥 지도와 같은가: base = 바닥이 이 로봇의 지도, same = 같은 지도 (origin · id), other = 다른 지도 (좌표가 어긋날 수 있다) */
  private noteOf(origin: string) {
    const name = this.loaded.get(origin), ids = name ? this.lists.idsOf(origin, name) : undefined, choice = this.chosen();
    const tone = choice.kind === 'own' ? '' : choice.kind === 'live' ? (choice.origin === origin ? 'base' : 'other') : this.picked === this.valueOf(origin, name, ids) ? 'same' : 'other';
    const note = t((tr) => (name ? `${name}${ids?.id ? ` · ${short(ids.origin)}/${short(ids.id)}` : ''}` : `${tr('srf-map.map.slam_running')} (live)`) + (tone === 'other' ? ` · ${tr('srf-map.map.another_map')}` : ''));
    return { note, tone };
  }
  /** 이 로봇이 쓰는 지도는 고르는 칸의 어느 값인가 */
  private valueOf(origin: string, name?: string, ids?: MapIds) {
    const maps = [...this.choices].flatMap(([value, choice]) => (choice.kind === 'map' ? [{ value, ...choice }] : []));
    const same = ids?.id && maps.find((map) => map.ids?.id === ids.id && map.ids?.origin === ids.origin);
    return (same || (name && maps.find((map) => map.robots.some((robot) => robot.origin === origin && robot.name === name))) || { value: 'live:' + origin }).value;
  }
}
