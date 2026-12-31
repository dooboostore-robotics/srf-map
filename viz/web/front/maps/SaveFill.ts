// <srf-map-save-fill>: how the holes are filled when the map is saved. The node owns both values (before it is there, the App), so its values are always the ones shown
import { elementDefine, onConnectedAfter, onConnectedBody, query } from '@dooboostore/simple-web-component';
import { fillControl, FillChoice } from 'srf-viz/fill_choice';
import { say, t, type Said } from 'srf-viz/i18n';
import type { SlamConfig } from '../slam_config/SlamConfig.ts';

export interface SaveFill extends HTMLElement {
  /** to the node of every target. Gives what went wrong */
  set(parameter: string, value: string): Promise<Said>;
  /** reads the values again */
  refresh(): void;
  show(config: SlamConfig | null): void;
  /** another App is looked at */
  clear(): void;
}

const numeric = (value: string) => Number(value) > 0;

// 2D 의 칸 (fillControl 이 부르는 셋만): none · surface · 설정이 지름이면 그것도
class Fill2d {
  constructor(public value: string, public initial: string) {}
  shown() { return this.value; }
  diameter() { return [this.value, this.initial].find(numeric) ?? '0.15'; }
  choices(): ReturnType<FillChoice['choices']> {
    const list: [key: string, label: ReturnType<typeof t>][] = [['none', t('srf-map.common.seen_only')], ['surface', t('srf-map.slam_config.drawn_from_the_3d_faces')]];
    if (numeric(this.value) || numeric(this.initial)) list.splice(1, 0, ['small', t('srf-map.slam_config.clears_small_unknown_spots_only_2')]);
    const from = numeric(this.initial) ? 'small' : this.initial;
    return list.map(([key, label]) => [key, key === from ? t('srf-map.slam_config.from_the_settings_file', label) : label]);
  }
}

export default (w: Window) => {
  const tagName = 'srf-map-save-fill';
  if (w.customElements.get(tagName)) return tagName;

  @elementDefine(tagName, { window: w })
  class SaveFillImpl extends w.HTMLElement implements SaveFill {
    set!: SaveFill['set'];
    refresh!: SaveFill['refresh'];
    private config: SlamConfig | null = null;
    private solid = this.control(t('srf-map.common.3d_faces'), t('srf-map.slam_config.fills_the_holes_of_the'), 'fill_holes_3d');
    private flat = this.control(t('srf-map.common.2d_map'), t('srf-map.slam_config.what_to_do_in_the'), 'fill_holes_2d');
    @query('.fill') private fill!: HTMLElement | null;
    @query('.fill-title') private heading!: HTMLElement;
    @query('.none') private none!: HTMLElement;

    @onConnectedBody
    render() {
      return `
        <style>
          srf-map-save-fill { display: contents; }
          srf-map-save-fill .fill-title { font-weight: 600; padding: 10px 0 4px; }
          srf-map-save-fill .none { font-size: 12px; }
          srf-map-save-fill .fill > label { display: block; padding: 3px 0; }
        </style>
        <div class="fill" hidden><div class="fill-title"></div><div class="muted none"></div></div>
      `;
    }

    show(config: SlamConfig | null) {
      this.config = config;
      this.draw();
    }

    clear() { for (const one of [this.solid, this.flat]) one.error = '', one.reset(); }

    /** also when it was shown before there was a body */
    @onConnectedAfter
    draw() {
      const { fill, solid, flat, config } = this, save = config?.save;
      if (!fill) return;
      fill.hidden = !save;
      if (!save) return;
      if (solid.line.parentNode !== fill) fill.append(solid.line, flat.line);
      say(this.heading, config.started ? t('srf-map.common.filling_when_saving') : t((tr) => `${tr('srf-map.common.filling_when_saving')} · ${tr('srf-map.common.used_for_the_next_slam')}`));
      say(this.none, save.faces ? '' : t('srf-map.common.this_app_makes_no_3d'));
      solid.line.hidden = flat.line.hidden = !save.faces;
      const choice = new FillChoice();
      choice.read(save.fill_3d, save.initial_3d);
      solid.render(choice, solid.error);
      flat.render(new Fill2d(save.fill_2d, save.initial_2d), flat.error || (save.fill_2d === 'surface' ? t('srf-map.common.only_faces_the_camera_saw') : ''));
    }

    private control(label: Said, help: Said, parameter: string) {
      const one = { error: '' as Said, ...fillControl(w.document.createDocumentFragment(), label, help, async (value) => {
        one.busy(true);
        const error = await this.set(parameter, value);
        one.busy(false);
        one.error = error;
        this.refresh();
      }) };
      return one;
    }
  }

  return tagName;
};
