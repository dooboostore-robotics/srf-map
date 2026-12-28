// <srf-map-upload>: a window that puts the map files of this computer (map.yaml, map.pgm, surface.ply …) on an App
import { elementDefine, eventChangeDelegateLight, eventClickDelegateLight, eventDelegateLight, onConnectedBody, query, queryAll } from '@dooboostore/simple-web-component';
import { say, t, tr, type Said } from 'srf-viz/i18n';
import { isBadName, windowFrame, type SavedMaps } from './map_window.ts';

export interface MapUpload extends HTMLElement {
  maps: SavedMaps;
  /** tell: how far it is */
  upload(files: File[], as: string, use: boolean, tell: (text: Said) => void): Promise<void>;
}

const MAP_FILES = ['map.yaml', 'map.pgm', 'map.id', 'markers.yaml', 'surface.ply', 'splats.ply', 'slam_state.bin', 'keyframe_clouds.bin'];

export default (w: Window) => {
  const tagName = 'srf-map-upload';
  if (w.customElements.get(tagName)) return tagName;

  @elementDefine(tagName, { window: w })
  class MapUploadImpl extends w.HTMLElement implements MapUpload {
    maps!: SavedMaps;
    upload!: MapUpload['upload'];
    private files: File[] = [];
    @query('.folder') private folder!: HTMLInputElement;
    @query('.files') private some!: HTMLInputElement;
    @query('.list') private list!: HTMLElement;
    @query('.name') private name!: HTMLInputElement;
    @query('.told') private status!: HTMLElement;
    @queryAll('button') private buttons!: NodeListOf<HTMLButtonElement>;

    @onConnectedBody
    render() {
      return windowFrame(tagName, t('srf-map.maps.add_map_files_to', this.maps.label(this.maps.here())), `
        <div class="btn-row">
          <button type="button" class="pick-folder">${t('srf-map.maps.choose_a_folder')}</button>
          <button type="button" class="pick-files">${t('srf-map.maps.choose_files')}</button>
          <input type="file" class="folder" multiple webkitdirectory hidden>
          <input type="file" class="files" multiple hidden>
        </div>
        <div class="muted list">${t('srf-map.maps.choose_the_map_folder_or')}</div>
        <div class="field"><label>${t('srf-map.maps.save_as')}</label><input class="name"></div>
        <div class="muted told"></div>
        <div class="btn-row">
          <button type="button" class="use primary">${t('srf-map.maps.add_and_use')}</button>
          <button type="button" class="only">${t('srf-map.maps.add_only')}</button>
          <button type="button" class="cancel">${t('srf-map.common.cancel')}</button>
        </div>`);
    }

    @eventClickDelegateLight('.pick-folder')
    onPickFolder() { this.ask(this.folder); }

    @eventClickDelegateLight('.pick-files')
    onPickFiles() { this.ask(this.some); }

    @eventChangeDelegateLight('.folder')
    onFolder() { this.take(this.folder); }

    @eventChangeDelegateLight('.files')
    onFiles() { this.take(this.some); }

    @eventClickDelegateLight('.use')
    onUse() { return this.send(true); }

    @eventClickDelegateLight('.only')
    onOnly() { return this.send(false); }

    @eventClickDelegateLight('.cancel')
    onCancel() { this.remove(); }

    @eventDelegateLight('.shade', 'pointerdown')
    onShade(event: Event) { if ((event.target as Element).matches('.shade')) this.remove(); }

    private ask(chooser: HTMLInputElement) {
      chooser.value = '';  // the same choice again is a change too
      chooser.click();
    }

    private take(chooser: HTMLInputElement) {
      this.files = [...chooser.files!].filter((file) => MAP_FILES.includes(file.name) && file.webkitRelativePath.split('/').length <= 2);  // 고른 폴더의 바로 안
      const missing = ['map.yaml', 'map.pgm'].filter((name) => !this.files.some((file) => file.name === name));
      if (missing.length) { this.files = []; say(this.list, t('srf-map.maps.not_a_map_folder_missing', missing.join(', '))); return; }
      this.list.textContent = this.files.map((file) => `${file.name} (${(file.size / 1e6).toFixed(1)} MB)`).join(' · ');
      if (chooser === this.folder || !this.name.value) this.name.value = this.maps.freeName(this.files[0].webkitRelativePath.split('/')[0] || 'map');
    }

    private async send(use: boolean) {
      const { maps, files, status } = this, as = this.name.value.trim();
      if (!files.length) { say(status, t('srf-map.maps.choose_the_map_folder_or')); return; }
      if (isBadName(as)) { say(status, t('srf-map.maps.the_name_is_empty_or')); return; }
      if (maps.names(maps.here()).includes(as) && !w.confirm(tr('srf-map.maps.is_already_there_overwrite_it_2', as))) return;
      for (const button of this.buttons) button.disabled = true;
      try {
        await this.upload(files, as, use, (text) => say(status, text));
        this.remove();
      } catch (error) {
        say(status, t('srf-map.common.failed_2', (error as Error).message));
        for (const button of this.buttons) button.disabled = false;
      }
    }
  }

  return tagName;
};
