// <srf-map-copy>: a window that copies a map of another App to this one. The one there stays as it is
import { elementDefine, eventChangeDelegateLight, eventClickDelegateLight, eventDelegateLight, eventInputDelegateLight, onConnectedAfter, onConnectedBody, query, queryAll } from '@dooboostore/simple-web-component';
import { say, t, tr } from 'srf-viz/i18n';
import { elementOf } from 'srf-viz/util';
import { isBadName, windowFrame, type SavedMaps } from './map_window.ts';

export interface MapCopy extends HTMLElement {
  maps: SavedMaps;
  others: string[];
  copy(from: string, name: string, as: string, use: boolean): Promise<void>;
}

export default (w: Window) => {
  const tagName = 'srf-map-copy';
  if (w.customElements.get(tagName)) return tagName;
  const element = elementOf(w.document), option = (text: string, value: string) => Object.assign(element('option', '', text), { value });

  @elementDefine(tagName, { window: w })
  class MapCopyImpl extends w.HTMLElement implements MapCopy {
    maps!: SavedMaps;
    others: string[] = [];
    copy!: MapCopy['copy'];
    private edited = false;
    @query('.app') private app!: HTMLSelectElement;
    @query('.map') private map!: HTMLSelectElement;
    @query('.name') private name!: HTMLInputElement;
    @query('.told') private status!: HTMLElement;
    @queryAll('.btn-row button') private buttons!: NodeListOf<HTMLButtonElement>;

    @onConnectedBody
    render() {
      return windowFrame(tagName, t('srf-map.maps.copy_a_map_of_another_2', this.maps.label(this.maps.here())), `
        <div class="field"><label>${t('srf-map.maps.robot')}</label><select class="app"></select></div>
        <div class="field"><label>${t('srf-map.common.map')}</label><select class="map"></select></div>
        <div class="field"><label>${t('srf-map.maps.save_as')}</label><input class="name"></div>
        <div class="muted told"></div>
        <div class="btn-row">
          <button type="button" class="use primary">${t('srf-map.maps.copy_and_use')}</button>
          <button type="button" class="only">${t('srf-map.maps.copy_only')}</button>
          <button type="button" class="cancel">${t('srf-map.common.cancel')}</button>
        </div>`);
    }

    @onConnectedAfter
    start() {
      this.app.replaceChildren(...this.others.map((app) => option(this.maps.label(app), app)));
      this.fill();
    }

    @eventChangeDelegateLight('.app')
    fill() {
      const from = this.app.value;
      this.map.replaceChildren(...this.maps.names(from).map((name) => option(name + this.maps.idText(from, name), name)));
      say(this.status, this.map.options.length ? '' : t('srf-map.maps.that_robot_has_no_maps'));
      this.suggest();
    }

    // 기본 이름 = 원본 지도 이름 그대로 (이 로봇에 이미 있으면 -2, -3 …). 어디서 왔는지는 origin id 가 말해 준다
    @eventChangeDelegateLight('.map')
    suggest() { if (!this.edited) this.name.value = this.maps.freeName(this.map.value); }

    @eventInputDelegateLight('.name')
    onName() { this.edited = true; }

    @eventClickDelegateLight('.use')
    onUse() { return this.send(true); }

    @eventClickDelegateLight('.only')
    onOnly() { return this.send(false); }

    @eventClickDelegateLight('.cancel')
    onCancel() { this.remove(); }

    @eventDelegateLight('.shade', 'pointerdown')
    onShade(event: Event) { if ((event.target as Element).matches('.shade')) this.remove(); }

    private async send(use: boolean) {
      const { maps, app, map, name, status } = this, as = name.value.trim();
      if (!map.value) { say(status, t('srf-map.maps.choose_a_map_to_copy')); return; }
      if (isBadName(as)) { say(status, t('srf-map.maps.the_name_is_empty_or')); return; }
      if (maps.names(maps.here()).includes(as) && !w.confirm(tr('srf-map.maps.is_already_there_overwrite_it_2', as))) return;
      for (const button of this.buttons) button.disabled = true;
      say(status, t('srf-map.maps.copying_a_large_map_takes'));
      try {
        await this.copy(app.value, map.value, as, use);
        this.remove();
      } catch (error) {
        say(status, t('srf-map.common.failed_2', (error as Error).message));
        for (const button of this.buttons) button.disabled = false;
      }
    }
  }

  return tagName;
};
