import { FillChoice, diameterOf, fillControl } from 'srf-viz/fill_choice';
import { t } from 'srf-viz/i18n';
import { appName } from '../../app_name.ts';
import type { Faces } from './Faces.ts';
import type { SurfaceHost } from './SurfaceHost.ts';

const EVERY = 500;  // ms. 메우기가 끝났는지 · 새로 온 면

/** 불러온 면에 남은 구멍을 이 화면에서 메운다 (주소의 fill.로봇). 고르지 않았으면 저장된 그대로 */
export class LoadedFill {
  private readonly control: ReturnType<typeof fillControl>;
  private readonly choice = new FillChoice();

  constructor(private readonly host: SurfaceHost, private readonly faces: Faces) {
    const { window } = host;
    this.choice.full = false;
    this.control = fillControl(window.document.createDocumentFragment(), t('srf-map.map_surface.fill_holes_of_the_loaded'), t('srf-map.common.closes_the_holes_left_in'), (value) => this.pick(value));
    host.references.subscribe(() => { this.control.reset(); this.show(); });
    window.setInterval(() => this.show(), EVERY);
    this.show();
  }

  get line() { return this.control.line; }

  private keptOf(origin: string) {
    const kept = diameterOf(this.host.router.getSearchParams().get('fill.' + appName(origin)) ?? '');
    return kept.error ? undefined : kept.value;
  }

  private pick(value: string) {
    this.host.router.replaceUpsertSearchParam({ ['fill.' + appName(this.host.reference())]: value === 'none' ? [] : [value] });
    this.show();
  }

  private show() {
    const { host, faces, choice, control } = this;
    faces.fillLoaded((origin) => Number(this.keptOf(origin) ?? 0));
    const mesh = faces.loadedOf(host.reference() ?? '');
    choice.value = this.keptOf(host.reference()) ?? 'none';
    control.line.hidden = !faces.hasLoaded;
    control.render(choice, choice.value === 'none' || !mesh?.triangles ? '' : mesh.holes === null ? t('srf-map.map_surface.filling') : t('srf-map.map_surface.filled_2', mesh.holes));
  }
}
