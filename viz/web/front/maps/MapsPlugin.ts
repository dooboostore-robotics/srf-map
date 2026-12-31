import { t } from 'srf-viz/i18n';
import { InitialPose } from '../initial_pose/InitialPose.ts';
import { SlamConfigReader } from '../slam_config/SlamConfigReader.ts';
import { AppMaps } from './AppMaps.ts';
import { MapCommands } from './MapCommands.ts';
import { MapImport } from './MapImport.ts';
import type { MapsHost } from './MapsHost.ts';
import defineMapsPanel, { type MapsPanel } from './MapsPanel.ts';
import { SaveFilling } from './SaveFilling.ts';

const LIST_EVERY = 2000;  // ms. 로봇이 붙고 떨어진다
const MERGE_EVERY = 5000;  // ms

/** 저장된 지도 (map_catalog) 패널: 고르기 · 불러오기 · 내려놓기 · 저장 · 삭제 · 들여오기 · 저장할 때 채우기. 지도를 그리는 것은 MapPlugin, SLAM 을 켜고 끄는 것은 srf-nav 의 SlamPlugin */
export class MapsPlugin implements SrfViz.PluginDefinition {
  readonly menu: SrfViz.PluginMenu<MapsPanel>;
  private readonly panel: MapsPanel;
  private readonly maps: AppMaps;
  private readonly config: SlamConfigReader;
  private readonly loadedOf = new Map<string, string>();  // 꼬리표 → map_name
  private loaded = '';  // 기준 ★ 의 것
  private timers: number[] = [];  // 보이는 동안만

  constructor(private readonly host: MapsHost) {
    const { window } = host, panel = this.panel = window.document.createElement(defineMapsPanel(window)) as MapsPanel;
    this.maps = new AppMaps(host);
    const filling = new SaveFilling(host, () => this.config.read(true));
    this.config = new SlamConfigReader(host, (config) => filling.show(config));
    panel.fill = filling.element;
    panel.pose = InitialPose.of(host).button(window.document.createDocumentFragment());  // 지도를 불러온 다음 하는 일
    panel.toast = host.toast;
    this.fillPanel(new MapCommands(host, panel), new MapImport(host, panel, this.maps));
    this.menu = {
      title: t('srf-map.common.map'), route: 'targets', routeNote: t('srf-map.maps.save_delete_copy_only_to'),
      factory: panel, connected: () => this.start(), disconnected: () => this.stop(),
    };
    this.listen();
  }

  private fillPanel(commands: MapCommands, bring: MapImport) {
    const { panel } = this;
    panel.load = (name) => commands.load(name);
    panel.unload = () => commands.unload();
    panel.save = (name) => commands.save(name);
    panel.erase = (name) => commands.erase(name);
    panel.copy = () => bring.copy();
    panel.upload = () => bring.upload();
    panel.merge = () => bring.merge(this.loaded);
  }

  /** 가려져 있어도 듣는다: 지도를 불러오면 2D 화면을 맞춘다 */
  private listen() {
    const { host, panel, maps } = this;
    host.subscribe('map_name', ({ data }, origin) => { this.loadedOf.set(origin, String(data || '')); this.showTargets(); }, { allOrigins: true });
    host.targetChanges.subscribe(() => this.showTargets());
    host.subscribe('map_name', ({ data }) => {
      this.loaded = String(data || '');
      this.showLoaded();
      panel.choose(this.loaded);
    });
    host.subscribe('map_status', ({ data }) => {
      const text = data || '-';
      panel.showStatus(text);
      if (text.startsWith('loaded ')) host.fitMap();  // 지도 전체가 바로 보이게
    });
    host.subscribe('map_list', ({ data }, origin) => {  // 모든 로봇의 목록 (한 대면 그 로봇 것)
      if (!maps.take(String(data || ''), origin)) return;
      this.showList();
      if (this.loaded) this.showLoaded();
    }, { allOrigins: true });
    // 보는 로봇을 바꾸면 앞 로봇의 값을 지운다 — 새 로봇의 마지막 값은 코어가 곧 다시 준다
    host.references.subscribe(() => {
      panel.showLoaded('-');
      panel.showStatus('-');
      this.showList();
      if (this.timers.length) this.askMerge();
    });
  }

  private start() {
    const { window } = this.host, list = () => { this.showList(); this.panel.showCopy(this.host.apps().length > 1); }, merge = () => this.askMerge();
    list();
    merge();
    this.timers = [window.setInterval(list, LIST_EVERY), window.setInterval(merge, MERGE_EVERY)];
    this.config.start();
  }
  private stop() {
    for (const timer of this.timers.splice(0)) this.host.window.clearInterval(timer);
    this.config.stop();
  }

  private showLoaded() { this.panel.showLoaded(this.loaded ? this.loaded + this.maps.idLong(this.loaded) : t('srf-map.maps.none'), this.loaded ? 'ok' : ''); }

  private showList() {
    const { maps } = this, here = maps.here();
    this.panel.showList(maps.names(here).map((name) => ({ name, text: name + maps.idText(here, name) })));
  }

  /** 대상이 여럿이면 로봇마다 한 줄 (불러온 지도) — 위 칸들은 기준 ★ 것 */
  private showTargets() {
    const { host } = this, targets = host.targets();
    this.panel.showTargets(targets.length < 2 ? [] : targets.map((origin) => `${origin === host.reference() ? '★' : '·'} ${host.appLabel(origin)}  ${this.loadedOf.get(origin) || '-'}`));
  }

  /** 합치는 노드가 있나 */
  private askMerge() {
    const { host, panel } = this;
    host.callService('map/can_merge', {}).then(({ ok }) => panel.showMerge(ok, ok ? '' : t('srf-map.merge.no_node')), () => panel.showMerge(false));
  }
}
