// The frame of the three windows that bring a map in (MapCopy, MapUpload, MapMerge): a box over the page. Each of them closes itself, also when the shade is pressed
import type { Words } from 'srf-viz/i18n';

export const windowFrame = (tag: string, title: Words, body: string) => `
  <style>
    ${tag} { display: contents; }
    ${tag} .shade { position: fixed; inset: 0; background: rgba(0, 0, 0, .55); z-index: 1000; display: flex; align-items: center; justify-content: center; }
    ${tag} .box { background: var(--panel, #10151d); border: 1px solid var(--line, #2a3342); border-radius: 8px; padding: 16px; width: min(380px, 92vw); display: grid; gap: 10px; color: inherit; }
    ${tag} .title { font-weight: 600; }
  </style>
  <div class="shade"><div class="box"><div class="title">${title}</div>${body}</div></div>`;
export const isBadName = (name: string) => !name || /[\\/]/.test(name);

/** the maps of every App, as AppMaps.ts knows them */
export interface SavedMaps {
  /** the App that gets the map */
  here(): string;
  label(app: string): string;
  names(app: string): string[];
  /** ' · origin/id', the same for the same map */
  idText(app: string, name: string): string;
  /** a name that is not there yet: name, name-2, name-3 … */
  freeName(name: string): string;
}
