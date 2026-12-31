// <srf-map-slam-config>: the SLAM setup in use, as SlamConfigReader.ts reads it: the nodes with their plugins, what is on, what they receive and publish with the Hz
import { elementDefine, onConnectedAfter, onConnectedBody, replaceChildren } from '@dooboostore/simple-web-component';
import { say, t, type Said } from 'srf-viz/i18n';
import { elementOf } from 'srf-viz/util';
import type { SlamConfig } from './SlamConfig.ts';

type Node = SlamConfig['nodes'][number];
type Topic = Node['inputs'][number];

export interface SlamConfigView extends HTMLElement {
  /** null: not known. slow: a node that publishes the position (odom) has its values below this Hz in red */
  show(config: SlamConfig | null, slow?: number): void;
}

const short = (name: string) => name.slice(name.lastIndexOf(':') + 1);  // srf_cartographer::VisualLoopCloser → VisualLoopCloser, the whole name is in the title
const hertz = (hz?: number) => (hz === undefined ? '– Hz' : `${hz < 9.95 ? +hz.toFixed(1) : Math.round(hz)} Hz`);

const define = (w: Window) => {
  const tagName = 'srf-map-slam-config';
  if (w.customElements.get(tagName)) return tagName;
  const element = elementOf(w.document);

  function line(left: Said, right: Said, color: string, title: Said = '') {
    const row = element('div', 'line'), value = element('span', '', right);
    value.style.color = color;
    row.append(element('span', '', left), value);
    return say(row, title, 'title');
  }

  function topicLine({ topic, type, on, hz, note, attention }: Topic, started: boolean, slow: number) {
    const row = line(topic, !on ? t('srf-map.slam_config.off') : started || hz !== undefined ? hertz(hz) : '',
      started && hz !== undefined && hz < slow ? 'var(--bad)' : hz! > 0 ? 'var(--accent)' : 'var(--muted)',
      started && hz === undefined ? t((tr) => `${type} · ${tr('srf-map.slam_config.hz_unknown_nobody_in_this')}`) : type);
    if (note) row.append(element('div', attention ? 'note warn' : 'note', note));
    return row;
  }

  function topics(head: Said, list: Topic[], started: boolean, slow: number) {
    if (!list.length) return [];
    const rest = list.filter((topic) => topic.minor).map((topic) => topic.topic).join(' · ');
    return [
      element('div', 'muted head', head),
      ...list.filter((topic) => !topic.minor).map((topic) => topicLine(topic, started, slow)),
      ...(rest ? [element('div', 'muted rest', t((tr) => `${tr('srf-map.slam_config.others')}: ${rest}`))] : []),
    ];
  }

  function nodeBox({ name, role, plugins, features, notes, inputs, outputs }: Node, started: boolean, slow: number) {
    const box = element('div', 'node'), title = element('div', 'title', t((tr) => `${tr(role)} `));
    const limit = outputs.some((topic) => topic.topic === 'odom') ? slow : 0;
    title.append(element('span', 'muted', name));
    box.append(title,
      ...plugins.map((plugin) => line(plugin.slot, short(plugin.name) || t('srf-map.slam_config.none'), 'var(--text)', [plugin.name, plugin.description].filter(Boolean).join(' — '))),
      ...(features.length ? [element('div', 'features', t((tr) => `${tr('srf-map.slam_config.on')}: ${features.join(' · ')}`))] : []),
      ...notes.map((note) => element('div', 'warning', note)),
      ...topics(t('srf-map.slam_config.receives'), inputs, started, limit),
      ...topics(t('srf-map.slam_config.publishes'), outputs, started, limit));
    return box;
  }

  @elementDefine(tagName, { window: w })
  class SlamConfigViewImpl extends w.HTMLElement implements SlamConfigView {
    private config: SlamConfig | null = null;
    private slow = 0;

    @onConnectedBody
    render() {
      return `
        <style>
          srf-map-slam-config, srf-map-slam-config > .all { display: contents; }
          srf-map-slam-config .title { font-weight: 600; }
          srf-map-slam-config .all > .title { padding-top: 10px; }
          srf-map-slam-config .title .waiting { color: var(--warn); }
          srf-map-slam-config .title .muted { font-weight: 400; }
          srf-map-slam-config .node { border-top: 1px solid var(--line); margin-top: 6px; padding-top: 6px; }
          srf-map-slam-config .line { display: grid; grid-template-columns: minmax(0, 1fr) auto; gap: 2px 10px; padding: 3px 0; }
          srf-map-slam-config .line > :first-child { overflow-wrap: anywhere; }
          srf-map-slam-config .line > :nth-child(2) { text-align: right; font-variant-numeric: tabular-nums; }
          srf-map-slam-config .note { grid-column: 1 / -1; font-size: 12px; color: var(--muted); }
          srf-map-slam-config .note.warn { color: var(--warn); }
          srf-map-slam-config .head { font-size: 11px; padding-top: 6px; }
          srf-map-slam-config .rest { font-size: 11px; overflow-wrap: anywhere; }
          srf-map-slam-config .features { font-size: 12px; overflow-wrap: anywhere; padding: 3px 0; }
          srf-map-slam-config .warning { font-size: 12px; color: var(--warn); padding: 3px 0; }
        </style>
        <div class="all"></div>
      `;
    }

    show(config: SlamConfig | null, slow = 0) {
      this.config = config;
      this.slow = slow;
      this.draw();
    }

    /** also when it was shown before there was a body */
    @onConnectedAfter
    @replaceChildren('.all')
    draw() {
      const { config, slow } = this;
      if (!config) return [];
      const { nodes, started } = config;
      const title = element('div', 'title', nodes.length ? t('srf-map.slam_config.setup_in_use') : t('srf-map.slam_config.this_app_has_no_slam'));
      if (nodes.length && !started) {
        title.append(element('span', 'waiting', t((tr) => ` · ${tr('srf-map.slam_config.not_started')}`)));
        say(title, t('srf-map.slam_config.it_starts_with_this_setup'), 'title');
      }
      return [title, ...nodes.map((node) => nodeBox(node, started, slow))];
    }
  }

  return tagName;
};

/** slow: 위치 (odom) 를 내는 노드의 값이 이 Hz 아래면 빨갛게 (손에 든 카메라: 장 사이가 벌어지면 돌기를 놓친다) */
export function drawSlamConfig(into: HTMLElement, config: SlamConfig | null, { slow = 0 } = {}) {
  const { ownerDocument: document } = into, tag = define(document.defaultView!);
  if (into.firstElementChild?.localName !== tag) into.replaceChildren(document.createElement(tag));
  (into.firstElementChild as SlamConfigView).show(config, slow);
}
