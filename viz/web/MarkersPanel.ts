// <srf-map-markers>: puts markers and zones on the map, changes, deletes and saves them, and lists them. markers.ts hands them over and draws them
import { elementDefine, eventChangeDelegateLight, eventClickDelegateLight, eventInputDelegateLight, onConnectedAfter, onConnectedBody, query, queryAll, replaceChildren } from '@dooboostore/simple-web-component';
import { say, t, tr, type Said } from 'srf-viz/i18n';
import { element, parseFields, setLevel } from 'srf-viz/util';

export type Marker = SrfViz.Messages[19]['markers'][number];
export type Zone = SrfViz.Messages[19]['zones'][number];
export type Found = { markers: Marker[]; zones: Zone[] };
export type Point = { x: number; y: number };
export type Done = { ok: boolean; error?: Error };
type Item = Marker | Zone;
/** what setLevel takes */
type Level = [text: Said, level?: 'ok' | 'warn' | 'bad' | ''];

export interface MarkersPanel extends HTMLElement {
  /** what is not drawn: 'z:name' a zone, 'm:name' a marker */
  off: Set<string>;
  /** the points of the zone that is being drawn */
  readonly draft: Point[];
  /** the name of the chosen marker or zone */
  readonly selected: string;
  /** the next presses on the map come to press() */
  capture(on: boolean): void;
  upsert(items: { markers?: object[]; zones?: object[] }): Promise<Done>;
  erase(name: string): Promise<Done>;
  save(): Promise<Done>;
  /** off changed */
  keepOff(): void;
  press(world: Point): void;
  show(found: Found): void;
}

const COLORS: Record<string, number[]> = {
  keepout: [255, 82, 72],
  speed: [255, 176, 46],
  info: [92, 156, 255],
  cell: [120, 170, 255],    // 셀 (costmap 이 테두리를 벽으로)
  gate: [255, 209, 102],    // 게이트 (셀 사이 문)
  bin: [92, 200, 120],
  dynamic: [255, 122, 182], // 노드가 검출해 올린 휘발성 마커
};
// 색: properties.color ("#rrggbb" 또는 "r,g,b") → kind 기본색 → 보라
export const colorOf = (item: Item, alpha: number) => {
  const own = String(item?.properties?.color || '');
  const hex = /^#([0-9a-f]{6})$/i.exec(own);
  const rgb = hex ? [0, 2, 4].map((i) => parseInt(hex[1].slice(i, i + 2), 16)) : own.split(',').map(Number);
  const [r, g, b] = rgb.length === 3 && rgb.every((v) => v >= 0 && v <= 255) ? rgb : COLORS[item?.kind] || [176, 132, 255];
  return `rgba(${r}, ${g}, ${b}, ${alpha})`;
};
export const yawOf = (q: Marker['pose']['orientation']) => Math.atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.y * q.y + q.z * q.z));
const quatOfYaw = (yaw: number) => ({ x: 0, y: 0, z: Math.sin(yaw / 2), w: Math.cos(yaw / 2) });
const propertiesText = (properties: Record<string, string>) => Object.entries(properties || {}).map(([k, v]) => `${k}=${v}`).join('; ');
const TOOLS = [
  ['view', t('srf-map.markers.view')],
  ['marker', t('srf-map.markers.marker_click')],
  ['polygon', t('srf-map.markers.zone_polygon_click_finish')],
  ['box', t('srf-map.markers.zone_box_click_two_corners')],
  ['sphere', t('srf-map.markers.zone_sphere_click_center_radius')],
] as const;
const HINTS = {
  name: t('srf-map.markers.name_same_name_changed_empty'),
  kind: t('srf-map.markers.kind_zone_keepout_speed_info'),
  geometry: t('srf-map.markers.height_size_e_g_z'),
  props: t('srf-map.markers.properties_free_e_g_speed'),
};

export default (w: Window) => {
  const tagName = 'srf-map-markers';
  if (w.customElements.get(tagName)) return tagName;

  @elementDefine(tagName, { window: w })
  class MarkersPanelImpl extends w.HTMLElement implements MarkersPanel {
    off!: Set<string>;
    draft: Point[] = [];
    selected = '';
    capture!: MarkersPanel['capture'];
    upsert!: MarkersPanel['upsert'];
    erase!: MarkersPanel['erase'];
    save!: MarkersPanel['save'];
    keepOff!: MarkersPanel['keepOff'];
    private found: Found = { markers: [], zones: [] };
    private status: Level = ['-'];
    private tool = 'view';
    private form = { name: '', kind: '', geometry: '', props: '' };
    @query('.tool') private tools!: HTMLSelectElement | null;
    @queryAll('.form') private inputs!: NodeListOf<HTMLInputElement>;
    @query('.told') private told!: HTMLElement;

    @onConnectedBody
    render() {
      return `
        <style>
          srf-map-markers { display: contents; }
          srf-map-markers .marker-item[data-name] { cursor: pointer; }
        </style>
        <div class="field"><label>${t('srf-map.markers.tool_2')}</label><div class="value"><select class="tool"></select></div></div>
        ${Object.keys(HINTS).map((of) => `<input class="form" data-of="${of}">`).join('')}
        <div class="field"><label>${t('srf-map.markers.status')}</label><div class="value told">-</div></div>
        <div class="btn-row">
          <button type="button" class="finish primary">${t('srf-map.markers.finish_zone')}</button>
          <button type="button" class="cancel">${t('srf-map.common.cancel')}</button>
          <button type="button" class="erase danger">${t('srf-map.markers.delete_selected')}</button>
          <button type="button" class="save">${t('srf-map.markers.save_to_the_map')}</button>
        </div>
        <div class="marker-list"></div>
      `;
    }

    show(found: Found) {
      this.found = found;
      this.drawList();
    }

    /** also when it was told before there was a body */
    @onConnectedAfter
    draw() {
      if (!this.tools) return;
      if (!this.tools.options.length) this.tools.append(...TOOLS.map(([value, label]) => say(new Option('', value), label)));
      this.tools.value = this.tool;
      for (const input of this.inputs) {
        const of = input.dataset.of as keyof typeof HINTS;
        say(input, HINTS[of], 'placeholder');
        input.value = this.form[of];
      }
      setLevel(this.told, ...this.status);
    }

    @onConnectedAfter
    @replaceChildren('.marker-list')
    drawList() {
      const { markers, zones } = this.found;
      const all = [...zones.map((zone) => `z:${zone.name}`), ...markers.map((marker) => `m:${marker.name}`)];
      return all.length ? [this.allLine(all), ...zones.map((zone) => this.line(zone, 'z')), ...markers.map((marker) => this.line(marker, 'm'))]
        : [element('div', 'muted', t('srf-map.markers.no_markers_or_zones'))];
    }

    press(world: Point) {
      const { tool, draft, form } = this, { z, yaw, size, properties } = this.options(), kind = form.kind.trim(), point = { x: world.x, y: world.y };
      if (tool === 'marker') {
        const name = form.name.trim() || this.freeName(kind || 'marker');
        this.send({ markers: [{ name, kind: kind || 'waypoint', pose: { position: { ...point, z }, orientation: quatOfYaw(yaw) }, scale: { x: size[0] || 0, y: size[1] || 0, z: size[2] || 0 }, properties }] }, t('srf-map.markers.marker_2', name));
      } else if (tool === 'polygon') {
        draft.push(point);
        this.tell(t('srf-map.markers.points_finish_with_finish_zone', draft.length));
      } else if (tool === 'box' || tool === 'sphere') {
        draft.push(point);
        if (draft.length < 2) { this.tell(tool === 'box' ? t('srf-map.markers.click_the_opposite_corner') : t('srf-map.markers.click_the_edge_of_the')); return; }
        const [a, b] = draft;
        this.draft = [];
        const name = form.name.trim() || this.freeName(kind || 'zone'), height = size[2] || (tool === 'box' ? 1.0 : 0);
        const shape = tool === 'box'
          ? { shape: 'box', pose: { position: { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2, z: z + height / 2 }, orientation: quatOfYaw(yaw) }, size: { x: Math.abs(b.x - a.x), y: Math.abs(b.y - a.y), z: height } }
          : { shape: 'sphere', pose: { position: { x: a.x, y: a.y, z }, orientation: quatOfYaw(0) }, size: { x: Math.hypot(b.x - a.x, b.y - a.y), y: 0, z: 0 } };
        this.send({ zones: [{ name, kind: kind || 'info', properties, ...shape }] }, t('srf-map.markers.zone', name));
      }
    }

    @eventChangeDelegateLight('.tool')
    onTool() {
      this.tool = this.tools!.value;
      this.draft = [];
      this.capture(this.tool !== 'view');
      this.tell(this.tool === 'view' ? t('srf-map.markers.view') : t('srf-map.markers.click_the_map'));
    }

    @eventInputDelegateLight('.form')
    onForm(event: Event) {
      const { dataset, value } = event.target as HTMLInputElement;
      this.form[dataset.of as keyof typeof HINTS] = value;
    }

    @eventClickDelegateLight('.finish')
    onFinish() {
      if (this.tool !== 'polygon' || this.draft.length < 3) { this.tell(t('srf-map.common.a_polygon_needs_at_least'), 'warn'); return; }
      const { min_z, max_z, properties } = this.options(), kind = this.form.kind.trim(), name = this.form.name.trim() || this.freeName(kind || 'zone');
      this.send({ zones: [{ name, kind: kind || 'info', shape: 'polygon', polygon: this.draft, min_z, max_z, properties }] }, t('srf-map.markers.zone', name));
      this.draft = [];
    }

    @eventClickDelegateLight('.cancel')
    onCancel() {
      this.draft = [];
      this.tell(t('srf-map.markers.cancelled'));
    }

    @eventClickDelegateLight('.erase')
    async onErase() {
      const name = this.selected;
      if (!name) { this.tell(t('srf-map.markers.click_a_name_in_the'), 'warn'); return; }
      if (!w.confirm(tr('srf-map.common.delete_2', name))) return;  // 체크박스(표시)와 헛갈려 엉뚱한 걸 지웠다
      const { ok } = await this.erase(name).catch(() => ({ ok: false }));
      this.tell(ok ? t('srf-map.markers.deleted', name) : t('srf-map.common.not_deleted'), ok ? 'ok' : 'bad');
      this.selected = '';
    }

    @eventClickDelegateLight('.save')
    async onSave() {
      const { ok } = await this.save().catch(() => ({ ok: false }));
      this.tell(ok ? t('srf-map.markers.saved_markers_yaml_of_the') : t('srf-map.markers.not_saved_load_a_map'), ok ? 'ok' : 'bad');
    }

    private tell(...status: Level) {
      this.status = status;
      if (this.told) setLevel(this.told, ...status);
    }

    private async send(items: Parameters<MarkersPanel['upsert']>[0], done: Said) {
      const { ok, error } = await this.upsert(items).catch((error): Done => ({ ok: false, error }));
      this.tell(ok ? done : t('srf-map.common.failed_2', error?.message || ''), ok ? 'ok' : 'bad');
    }

    private options() {
      const fields = parseFields(this.form.geometry);
      const number = (key: string) => (fields.has(key) && Number.isFinite(Number(fields.get(key))) ? Number(fields.get(key)) : 0);
      return {
        z: number('z'), yaw: (number('yaw') * Math.PI) / 180, min_z: number('min_z'), max_z: number('max_z'),
        size: (fields.get('size') || '').split(',').map(Number).filter(Number.isFinite),
        properties: Object.fromEntries([...parseFields(this.form.props)].map(([key, value]) => [key.trim(), value.trim()])),
      };
    }

    private freeName(prefix: string) {
      const used = new Set([...this.found.markers, ...this.found.zones].map((item) => item.name));
      for (let i = 1; ; ++i) if (!used.has(`${prefix}_${i}`)) return `${prefix}_${i}`;
    }

    private pick(item: Item) {
      this.selected = item.name;
      this.form = { name: item.name, kind: item.kind, props: propertiesText(item.properties), geometry: !('shape' in item)
        ? `z=${item.pose.position.z.toFixed(2)}; yaw=${((yawOf(item.pose.orientation) * 180) / Math.PI).toFixed(0)}`
        : item.shape === 'polygon' ? `min_z=${item.min_z}; max_z=${item.max_z}`
          : `z=${(item.pose.position.z - (item.shape === 'box' ? item.size.z / 2 : 0)).toFixed(2)}; size=${item.size.x.toFixed(2)},${item.size.y.toFixed(2)},${item.size.z.toFixed(2)}` };
      this.draw();
      this.drawList();
    }

    private check(title: Said, on: boolean, change: (on: boolean) => void) {
      const box = say(element('input'), title, 'title');
      box.type = 'checkbox';
      box.checked = on;
      box.addEventListener('click', (event) => event.stopPropagation());  // 줄 선택과 구분
      box.addEventListener('change', () => {
        change(box.checked);
        this.keepOff();
        this.drawList();
      });
      return box;
    }

    // 모두 켜짐 / 모두 꺼짐 / 일부 (중간 표시)
    private allLine(all: string[]) {
      const { off } = this, shown = all.filter((key) => !off.has(key)).length, line = element('div', 'marker-item');
      const box = this.check(t('srf-map.markers.show_or_hide_all'), shown === all.length, (on) => { for (const key of all) (on ? off.delete(key) : off.add(key)); });
      box.indeterminate = shown > 0 && shown < all.length;
      line.append(box, element('span', 'muted', t((tr) => `  ${tr('srf-map.markers.shown_on_the_map_all_2', shown, all.length)}`)));
      return line;
    }

    private line(item: Item, of: 'z' | 'm') {
      const { off } = this, key = `${of}:${item.name}`, line = element('div', `marker-item${item.name === this.selected ? ' selected' : ''}`);
      const badge = element('span', 'marker-badge', 'shape' in item ? item.shape : '●'), about = propertiesText(item.properties);
      badge.style.color = colorOf(item, 1);
      line.dataset.name = item.name;
      line.append(this.check(t('srf-map.markers.show_on_the_map'), !off.has(key), (on) => { if (on) off.delete(key); else off.add(key); }), ' ', badge,
        element('span', '', t((tr) => ` ${item.name}  ·  ${item.kind}${item.persistent ? '' : `  ${tr('srf-map.common.temporary')}`}`)),
        element('span', 'muted', about ? `  ${about}` : ''));
      line.addEventListener('click', () => this.pick(item));
      return line;
    }
  }

  return tagName;
};
