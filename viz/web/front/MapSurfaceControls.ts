// <srf-map-surface-controls>: the row of the 3D map in the 3D view: how it is drawn, filling the holes, what its nodes say, and its topics. map_surface.ts makes the parts
import { elementDefine, onConnectedAfter, onConnectedBody, query, queryAll } from '@dooboostore/simple-web-component';
import { say, t, type Said } from 'srf-viz/i18n';

export interface MapSurfaceControls extends HTMLElement {
  /** the choice of the style (pointStyle) */
  look: ParentNode;
  /** the lines of fillControl: the map being built, the loaded map, the splats */
  fills: HTMLElement[];
  /** a srf-viz-topic-picker for each topic */
  topics: HTMLElement[];
  /** is the 3D view open? */
  readonly shown: boolean;
  /** what the node of the map being built (0) and the one of the splats (1) say. '': nothing */
  showStatus(node: 0 | 1, text: Said): void;
}

export default (w: Window) => {
  const tagName = 'srf-map-surface-controls';
  if (w.customElements.get(tagName)) return tagName;

  @elementDefine(tagName, { window: w })
  class MapSurfaceControlsImpl extends w.HTMLElement implements MapSurfaceControls {
    look!: ParentNode;
    fills: HTMLElement[] = [];
    topics: HTMLElement[] = [];
    private styles: Element[] = [];
    private said: [Said, Said] = ['', ''];
    @query('.look') private lookBox!: HTMLElement;
    @query('.holes') private holes!: HTMLElement | null;
    @queryAll('.holes .value') private statuses!: NodeListOf<HTMLElement>;
    @query('.topics') private topicBox!: HTMLElement;

    @onConnectedBody
    render() {
      return `
        <style>
          srf-map-surface-controls, srf-map-surface-controls .look { display: contents; }
          srf-map-surface-controls .controls { display: inline-flex; flex-wrap: wrap; justify-content: flex-end; align-items: center; gap: 6px; }
          srf-map-surface-controls .topics { width: min(360px, 80vw); padding: 6px 0; }
        </style>
        <span class="controls">${t('srf-map.common.3d_map')}<span class="look"></span><span class="holes"><span class="value" hidden></span><span class="value" hidden></span></span><details><summary>${t('srf-map.map_surface.topics')}</summary><div class="view-map-note topics"></div></details></span>
      `;
    }

    get shown() { return Boolean(this.holes?.offsetParent); }

    showStatus(node: 0 | 1, text: Said) {
      this.said[node] = text;
      this.drawStatus();
    }

    /** the parts are the same ones when it is put back */
    @onConnectedAfter
    fill() {
      if (!this.styles.length) this.styles = [...this.look.children];
      this.lookBox.append(...this.styles);
      const [live, splats] = this.statuses, [building, loaded, ofSplats] = this.fills;
      live.before(building);
      live.after(loaded, ofSplats);
      say(live, t('srf-map.common.diagnostics_of_the_node_that'), 'title');
      say(splats, t('srf-map.common.saving_the_map_keeps_the'), 'title');
      this.topicBox.append(...this.topics);
      this.drawStatus();
    }

    private drawStatus() {
      if (!this.holes) return;
      this.statuses.forEach((status, i) => {
        status.hidden = !this.said[i];
        if (this.said[i]) say(status, this.said[i]);
      });
    }
  }

  return tagName;
};
