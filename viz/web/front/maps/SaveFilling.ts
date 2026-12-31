import { t } from 'srf-viz/i18n';
import type { SlamConfig, SlamConfigHost } from '../slam_config/SlamConfig.ts';
import defineSaveFill, { type SaveFill } from './SaveFill.ts';

/** 저장할 때의 채우기 두 칸: 값은 SLAM 구성에 실려 오고, 고르면 그 노드의 파라미터를 바꾼다 (대상 모두에게: start SLAM 과 같다) */
export class SaveFilling {
  readonly element: SaveFill;
  private node = '';

  /** refresh: 값을 바꿨다, 구성을 다시 읽을 때다 */
  constructor(private readonly host: SlamConfigHost, refresh: () => void) {
    const { window } = host;
    this.element = window.document.createElement(defineSaveFill(window)) as SaveFill;
    this.element.refresh = refresh;
    this.element.set = (parameter, value) => this.set(parameter, value);
    host.references.subscribe(() => this.element.clear());
  }

  show(config: SlamConfig | null) {
    this.node = config?.save?.node ?? this.node;
    this.element.show(config);
  }

  /** 돌려주는 것: 못 바꾼 로봇과 까닭 */
  private async set(parameter: string, value: string) {
    const { host, node } = this, replies = await host.callServiceToTargets<{ results?: SrfViz.ParameterResult[] }>('params/set', { node, parameters: { [parameter]: value } });
    const failed = replies.filter(({ value: answer }) => !answer?.results?.[0]?.successful);
    return failed.length ? t((tr) => failed.map(({ origin, value: answer, error }) => `${host.appLabel(origin) || tr('srf-map.maps.robot_2')}: ${error?.message || answer?.results?.[0]?.reason || tr('srf-map.common.no_answer')}`).join(' · ')) : '';
  }
}
