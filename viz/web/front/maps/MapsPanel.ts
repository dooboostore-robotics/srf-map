// <srf-map-maps>: the saved maps of the App that is looked at: choose, load, unload, save, delete, and bring one in (copy, files, merge). MapsPlugin.ts hands the state over
import { elementDefine, eventChangeDelegateLight, eventClickDelegateLight, onConnectedAfter, onConnectedBody, query } from '@dooboostore/simple-web-component';
import { say, t, tr, type Said } from 'srf-viz/i18n';
import { elementOf, setLevel } from 'srf-viz/util';
import { isBadName } from './map_window.ts';

/** what setLevel takes */
type Level = [text: Said, level?: 'ok' | 'warn' | 'bad' | ''];

export interface MapsPanel extends HTMLElement {
  /** the button of InitialPose.ts */
  pose: HTMLElement;
  /** SaveFill.ts: how the holes are filled when saving */
  fill: HTMLElement;
  toast: SrfViz.Host['toast'];
  load(name: string): void;
  unload(): void;
  save(name: string): void;
  erase(name: string): void;
  copy(): void;
  upload(): void;
  merge(): void;
  /** the name of the chosen map, '' = none */
  readonly chosen: string;
  /** add: a map that is new, the list does not have it yet */
  choose(name: string, add?: boolean): void;
  showList(maps: { name: string; text: string }[]): void;
  showLoaded(...text: Level): void;
  showStatus(...text: Level): void;
  /** one line for each target. Empty: there is only one */
  showTargets(lines: string[]): void;
  /** are there other Apps to copy from? */
  showCopy(on: boolean): void;
  showMerge(on: boolean, title?: Said): void;
}

export default (w: Window) => {
  const tagName = 'srf-map-maps';
  if (w.customElements.get(tagName)) return tagName;
  const element = elementOf(w.document);

  @elementDefine(tagName, { window: w })
  class MapsPanelImpl extends w.HTMLElement implements MapsPanel {
    pose!: HTMLElement;
    fill!: HTMLElement;
    toast!: MapsPanel['toast'];
    load!: MapsPanel['load'];
    unload!: MapsPanel['unload'];
    save!: MapsPanel['save'];
    erase!: MapsPanel['erase'];
    copy!: MapsPanel['copy'];
    upload!: MapsPanel['upload'];
    merge!: MapsPanel['merge'];
    chosen = '';
    private maps: { name: string; text: string }[] = [];
    private loaded: Level = ['-'];
    private status: Level = ['-'];
    private lines: string[] = [];
    private canCopy = false;
    private canMerge = false;
    private mergeTitle: Said = '';
    @query('.loaded') private loadedText!: HTMLElement | null;
    @query('.map-status') private statusText!: HTMLElement;
    @query('.targets') private targets!: HTMLElement;
    @query('.maps') private list!: HTMLSelectElement | null;
    @query('.copy-row') private copyRow!: HTMLElement;
    @query('.merge') private mergeButton!: HTMLButtonElement;
    @query('.pose') private poseRow!: HTMLElement;

    @onConnectedBody
    render() {
      return `
        <style>
          srf-map-maps { display: contents; }
          srf-map-maps .targets { font-size: 11px; white-space: pre; margin: 2px 0 6px; }
          srf-map-maps .wide button { width: 100%; }
        </style>
        <div class="field"><label>${t('srf-map.maps.loaded_map_3')}</label><div class="value loaded">-</div></div>
        <div class="field"><label>${t('srf-map.maps.map_2')}</label><div class="value map-status">-</div></div>
        <div class="muted targets" hidden></div>
        <div class="field"><label>${t('srf-map.common.map')}</label><select class="maps"></select></div>
        <div class="btn-row wide copy-row"><button type="button" class="copy">${t('srf-map.maps.copy_a_map_from_another')}</button></div>
        <div class="btn-row wide"><button type="button" class="upload">${t('srf-map.maps.add_map_files')}</button></div>
        <div class="btn-row wide"><button type="button" class="merge">${t('srf-map.merge.merge_maps')}</button></div>
        <div class="btn-row">
          <button type="button" class="load">${t('srf-map.maps.load')}</button>
          <button type="button" class="unload">${t('srf-map.maps.unload')}</button>
          <button type="button" class="save">${t('srf-map.maps.save')}</button>
          <button type="button" class="erase danger">${t('srf-map.common.delete')}</button>
        </div>
        <div class="btn-row wide pose"></div>
      `;
    }

    choose(name: string, add = false) {
      if (add && !this.maps.some((map) => map.name === name)) this.maps = [...this.maps, { name, text: name }];
      this.chosen = name;
      this.drawList();
    }

    showList(maps: { name: string; text: string }[]) {
      this.maps = maps;
      this.drawList();
    }

    showLoaded(...text: Level) {
      this.loaded = text;
      this.draw();
    }

    showStatus(...text: Level) {
      this.status = text;
      this.draw();
    }

    showTargets(lines: string[]) {
      this.lines = lines;
      this.draw();
    }

    showCopy(on: boolean) {
      this.canCopy = on;
      this.drawButtons();
    }

    showMerge(on: boolean, title = this.mergeTitle) {
      this.canMerge = on;
      this.mergeTitle = title;
      this.drawButtons();
    }

    /** also when it was told before there was a body: a latched topic comes at once */
    @onConnectedAfter
    draw() {
      if (!this.loadedText) return;
      setLevel(this.loadedText, ...this.loaded);
      setLevel(this.statusText, ...this.status);
      this.targets.hidden = !this.lines.length;
      this.targets.textContent = this.lines.join('\n');
      if (this.pose.parentNode !== this.poseRow) this.poseRow.append(this.pose);
      if (this.fill.parentNode !== this) this.append(this.fill);
      this.drawButtons();
    }

    /** apart from draw(): it comes every two seconds, and text that is being selected must stay */
    private drawButtons() {
      if (!this.loadedText) return;
      this.copyRow.hidden = !this.canCopy;
      this.mergeButton.disabled = !this.canMerge;
      say(this.mergeButton, this.mergeTitle, 'title');
    }

    /** apart from draw(): it closes a list that is open */
    @onConnectedAfter
    drawList() {
      if (!this.maps.some((map) => map.name === this.chosen)) this.chosen = '';
      if (!this.list) return;
      say(this.list, t('srf-map.maps.name_origin_id_origin_the'), 'title');
      const option = (text: Said, value: string) => Object.assign(element('option', '', text), { value });
      this.list.replaceChildren(option(t('srf-map.maps.select_a_map'), ''), ...this.maps.map(({ name, text }) => option(text, name)));
      this.list.value = this.chosen;
    }

    @eventChangeDelegateLight('.maps')
    onChoose() {
      this.chosen = this.list!.value;
      if (this.chosen) this.toast(t('srf-map.maps.chosen_press_load_to_use', this.chosen), 4000, true);
    }

    @eventClickDelegateLight('.copy')
    onCopy() { this.copy(); }

    @eventClickDelegateLight('.upload')
    onUpload() { this.upload(); }

    @eventClickDelegateLight('.merge')
    onMerge() { this.merge(); }

    @eventClickDelegateLight('.load')
    onLoad() { if (this.chosen) this.load(this.chosen); else this.toast(t('srf-map.maps.choose_a_map')); }

    @eventClickDelegateLight('.unload')
    onUnload() { this.unload(); }

    @eventClickDelegateLight('.save')
    onSave() {
      const name = w.prompt(tr('srf-map.maps.name_of_the_map'), `map_${new Date().toISOString().slice(0, 16).replace(/[:T]/g, '')}`)?.trim();
      if (!name) return;
      if (isBadName(name)) this.toast(t('srf-map.maps.the_name_is_empty_or'));
      else if (!this.maps.some((map) => map.name === name) || w.confirm(tr('srf-map.maps.is_already_there_overwrite_it_2', name))) this.save(name);
    }

    @eventClickDelegateLight('.erase')
    onErase() {
      if (!this.chosen) this.toast(t('srf-map.maps.choose_the_map_to_delete'));
      else if (w.confirm(tr('srf-map.common.delete_2', this.chosen))) this.erase(this.chosen);
    }
  }

  return tagName;
};
