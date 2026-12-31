// <srf-map-floor-map>: at the bottom right of 2D and 3D, the one map that lies on the floor under all the robots. FloorMapChoice.ts says what there is to choose
import { elementDefine, eventChangeDelegateLight, onConnectedAfter, onConnectedBody, query } from '@dooboostore/simple-web-component';
import { say, t, type Said } from 'srf-viz/i18n';
import { elementOf } from 'srf-viz/util';

export interface FloorMap extends HTMLElement {
  choose(value: string): void;
  /** first: before the groups */
  show(first: Option, groups: { label: Said; options: Option[] }[], value: string): void;
  /** common: several robots have the chosen map */
  showNote(text: Said, common?: boolean): void;
}
type Option = { value: string; text: Said };

export default (w: Window) => {
  const tagName = 'srf-map-floor-map';
  if (w.customElements.get(tagName)) return tagName;
  const element = elementOf(w.document);

  @elementDefine(tagName, { window: w })
  class FloorMapImpl extends w.HTMLElement implements FloorMap {
    choose!: FloorMap['choose'];
    private options: Parameters<FloorMap['show']> | null = null;
    private note: Said = '';
    private common = false;
    @query('select') private list!: HTMLSelectElement | null;
    @query('.view-map-note') private noteText!: HTMLElement | null;

    @onConnectedBody
    render() {
      return `
        <style>srf-map-floor-map { display: contents; }</style>
        <div><div class="view-map-title">${t('srf-map.map.floor_map_one_for_all')}</div><select></select><div class="view-map-note"></div></div>
      `;
    }

    show(...options: Parameters<FloorMap['show']>) {
      this.options = options;
      this.drawList();
    }

    showNote(text: Said, common = false) {
      this.note = text;
      this.common = common;
      this.drawNote();
    }

    @onConnectedAfter
    drawList() {
      if (!this.list || !this.options) return;
      const [first, groups, value] = this.options, option = ({ value, text }: Option) => Object.assign(element('option', '', text), { value });
      this.list.replaceChildren(option(first), ...groups.map(({ label, options }) => {
        const group = say(element('optgroup'), label, 'label');
        group.append(...options.map(option));
        return group;
      }));
      this.list.value = value;
    }

    @onConnectedAfter
    drawNote() {
      if (!this.noteText) return;
      this.noteText.classList.toggle('common', this.common);
      say(this.noteText, this.note);
    }

    @eventChangeDelegateLight('select')
    onChoose() {
      const value = this.list!.value;
      if (this.options) this.options[2] = value;
      this.choose(value);
    }
  }

  return tagName;
};
