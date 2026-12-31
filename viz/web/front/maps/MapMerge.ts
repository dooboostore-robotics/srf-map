// <srf-map-merge>: a window that joins the loaded map with one or more others into a new map. They all stay as they are
import { elementDefine, eventClickDelegateLight, eventDelegateLight, onConnectedAfter, onConnectedBody, query, queryAll } from '@dooboostore/simple-web-component';
import { say, t, type Said } from 'srf-viz/i18n';
import { isBadName, windowFrame, type SavedMaps } from './map_window.ts';

/** app '': the App that gets the new map */
export interface MapToMerge { app: string; name: string }
export interface MapMerge extends HTMLElement {
  maps: SavedMaps;
  loaded: string;
  /** the names that are taken on the App that gets the new map */
  mine: string[];
  others: MapToMerge[];
  /** tell: how far it is. Gives what the node says about the new map */
  merge(others: MapToMerge[], as: string, tell: (text: Said) => void): Promise<string>;
  stop(): void;
}

export default (w: Window) => {
  const tagName = 'srf-map-merge';
  if (w.customElements.get(tagName)) return tagName;

  @elementDefine(tagName, { window: w })
  class MapMergeImpl extends w.HTMLElement implements MapMerge {
    maps!: SavedMaps;
    loaded = '';
    mine: string[] = [];
    others: MapToMerge[] = [];
    merge!: MapMerge['merge'];
    stop!: MapMerge['stop'];
    private running = false;
    @query('.list') private list!: HTMLElement;
    @queryAll('.list input') private checks!: NodeListOf<HTMLInputElement>;
    @query('.name') private name!: HTMLInputElement;
    @query('.told') private status!: HTMLElement;
    @query('.start') private start!: HTMLButtonElement;
    @query('.cancel') private cancel!: HTMLButtonElement;

    @onConnectedBody
    render() {
      return windowFrame(tagName, t('srf-map.merge.title', this.maps.label(this.maps.here())), `
        <style>
          ${tagName} .list { max-height: 40vh; overflow: auto; display: grid; gap: 4px; }
          ${tagName} .told { white-space: pre-line; }
        </style>
        <div class="muted">${t('srf-map.merge.choose', this.loaded)}</div>
        <div class="list"></div>
        <div class="field"><label>${t('srf-map.maps.save_as')}</label><input class="name"></div>
        <div class="muted told"></div>
        <div class="btn-row">
          <button type="button" class="start primary">${t('srf-map.merge.merge')}</button>
          <button type="button" class="cancel">${t('srf-map.common.cancel')}</button>
        </div>`);
    }

    @onConnectedAfter
    fill() {
      const { maps } = this;
      this.list.replaceChildren(...this.others.map(({ app, name }) => {
        const label = w.document.createElement('label'), check = w.document.createElement('input');
        check.type = 'checkbox';
        label.append(check, ` ${app ? `${maps.label(app)} · ` : ''}${name}${maps.idText(app || maps.here(), name)}`);
        return label;
      }));
      this.name.value = maps.freeName(`${this.loaded}-merged`);
      if (!this.others.length) say(this.status, t('srf-map.merge.no_other_map'));
    }

    @eventClickDelegateLight('.start')
    async onStart() {
      const { status, start } = this, as = this.name.value.trim(), chosen = this.others.filter((_other, i) => this.checks[i].checked);
      if (!chosen.length) { say(status, t('srf-map.merge.choose_one')); return; }
      if (isBadName(as)) { say(status, t('srf-map.maps.the_name_is_empty_or')); return; }
      if (this.mine.includes(as)) { say(status, t('srf-map.merge.name_taken', as)); return; }
      this.running = true;
      start.disabled = true;
      say(status, t('srf-map.merge.merging'));
      try {
        say(status, await this.merge(chosen, as, (text) => say(status, text)));
        say(this.cancel, t('srf-map.merge.close'));
      } catch (error) {
        say(status, t('srf-map.merge.not_merged', (error as Error).message));
        start.disabled = false;
      } finally {
        this.running = false;
      }
    }

    @eventClickDelegateLight('.cancel')
    onCancel() { if (this.running) this.stop(); else this.remove(); }

    @eventDelegateLight('.shade', 'pointerdown')
    onShade(event: Event) { if ((event.target as Element).matches('.shade') && !this.running) this.remove(); }
  }

  return tagName;
};
