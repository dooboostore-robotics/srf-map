// 지도 마커·구역 (map_marker 노드): 찍기·그리기·편집·저장, 2D·3D에 표시.
//   마커: 이름 붙은 3D 자세 (높이 z, 방향 yaw, 크기)
//   구역: 다각형 기둥(높이 범위), 상자(3D), 구 — kind "keepout"(못 들어감), "speed"(properties speed_limit m/s), "info"
//   정보는 properties에 자유롭게 (예: category=can; capacity=5)
import { say, t, tr } from '../i18n.js';
import { button, buttonRow, element, input, parseFields, row, select, setLevel } from './util.js';

const COLORS = {
  keepout: [255, 82, 72],
  speed: [255, 176, 46],
  info: [92, 156, 255],
  cell: [120, 170, 255],    // 셀 (costmap 이 테두리를 벽으로)
  gate: [255, 209, 102],    // 게이트 (셀 사이 문)
  bin: [92, 200, 120],
  dynamic: [255, 122, 182], // 노드가 검출해 올린 휘발성 마커
};
// 색: properties.color ("#rrggbb" 또는 "r,g,b") → kind 기본색 → 보라
const colorOf = (item, alpha) => {
  const own = String(item?.properties?.color || '');
  const hex = /^#([0-9a-f]{6})$/i.exec(own);
  const rgb = hex ? [0, 2, 4].map((i) => parseInt(hex[1].slice(i, i + 2), 16)) : own.split(',').map(Number);
  const [r, g, b] = rgb.length === 3 && rgb.every((v) => v >= 0 && v <= 255) ? rgb : COLORS[item?.kind] || [176, 132, 255];
  return `rgba(${r}, ${g}, ${b}, ${alpha})`;
};
const yawOf = (q) => Math.atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.y * q.y + q.z * q.z));
const quatOfYaw = (yaw) => ({ x: 0, y: 0, z: Math.sin(yaw / 2), w: Math.cos(yaw / 2) });

// 구역의 바닥 투영 (box는 회전 반영 네 모서리, sphere는 원 근사)
function footprint(zone) {
  if (zone.shape === 'polygon' || zone.shape === 'path') return zone.polygon;  // path: 닫지 않는 길
  const c = zone.pose.position;
  if (zone.shape === 'sphere') {
    return Array.from({ length: 32 }, (_, i) => {
      const a = (i / 32) * Math.PI * 2;
      return { x: c.x + zone.size.x * Math.cos(a), y: c.y + zone.size.x * Math.sin(a) };
    });
  }
  const yaw = yawOf(zone.pose.orientation);
  const hx = zone.size.x / 2;
  const hy = zone.size.y / 2;
  return [[-hx, -hy], [hx, -hy], [hx, hy], [-hx, hy]].map(([x, y]) => ({
    x: c.x + x * Math.cos(yaw) - y * Math.sin(yaw),
    y: c.y + x * Math.sin(yaw) + y * Math.cos(yaw),
  }));
}

// 부피가 있는 마커 (scale x·y·z) 크기 — Camera 형태 라벨과 같은 꼴 " 17×7×4 cm"
function sizeText(marker) {
  const s = marker.scale || {};
  return s.x > 0 && s.y > 0 && s.z > 0 ? ` ${[s.x, s.y, s.z].map((v) => (v * 100).toFixed(0)).join('×')} cm` : '';
}

function propertiesText(properties) {
  return Object.entries(properties || {}).map(([k, v]) => `${k}=${v}`).join('; ');
}

export function init(host) {
  const body = host.addPanel(t('srf-map.common.map_markers_zones'));
  let data = { markers: [], zones: [] };
  let draft = [];      // 그리는 중인 점들
  let selected = '';   // 선택한 이름
  // 지도에 그릴지: 끈 항목의 키('z:이름' 구역 · 'm:이름' 마커). 주소 (markersoff) 에 남는다.
  const hidden = new Set(host.router.getSearchParams().getAll('markersoff'));
  const saveHidden = () => host.router.replaceUpsertSearchParam({ markersoff: [...hidden] });

  const toolRow = row(body, t('srf-map.markers.tool_2'));
  toolRow.textContent = '';
  const tool = select(toolRow, [
    { value: 'view', label: t('srf-map.markers.view') },
    { value: 'marker', label: t('srf-map.markers.marker_click') },
    { value: 'polygon', label: t('srf-map.markers.zone_polygon_click_finish') },
    { value: 'box', label: t('srf-map.markers.zone_box_click_two_corners') },
    { value: 'sphere', label: t('srf-map.markers.zone_sphere_click_center_radius') },
  ]);
  const name = input(body, t('srf-map.markers.name_same_name_changed_empty'));
  const kind = input(body, t('srf-map.markers.kind_zone_keepout_speed_info'));
  const geometry = input(body, t('srf-map.markers.height_size_e_g_z'));
  const props = input(body, t('srf-map.markers.properties_free_e_g_speed'));
  const status = row(body, t('srf-map.markers.status'));
  const actions = buttonRow(body);
  button(actions, t('srf-map.markers.finish_zone'), () => finishPolygon(), 'primary');
  button(actions, t('srf-map.common.cancel'), () => { draft = []; setLevel(status, t('srf-map.markers.cancelled')); });
  button(actions, t('srf-map.markers.delete_selected'), () => removeSelected(), 'danger');
  button(actions, t('srf-map.markers.save_to_the_map'), async () => {
    const result = await host.rpc('markers/save', {}).catch((error) => ({ ok: false, error }));
    setLevel(status, result.ok ? t('srf-map.markers.saved_markers_yaml_of_the') : t('srf-map.markers.not_saved_load_a_map'), result.ok ? 'ok' : 'bad');
  });
  const list = element('div', 'marker-list');
  body.append(list);

  const options = () => {
    const g = parseFields(geometry.value);
    const num = (key, fallback) => (g.has(key) && Number.isFinite(Number(g.get(key))) ? Number(g.get(key)) : fallback);
    const size = (g.get('size') || '').split(',').map(Number).filter(Number.isFinite);
    const properties = {};
    for (const [k, v] of parseFields(props.value)) properties[k.trim()] = v.trim();
    return {
      z: num('z', 0), yaw: (num('yaw', 0) * Math.PI) / 180, size,
      min_z: num('min_z', 0), max_z: num('max_z', 0), properties,
    };
  };
  const autoName = (prefix) => {
    const used = new Set([...data.markers, ...data.zones].map((item) => item.name));
    for (let i = 1; ; ++i) if (!used.has(`${prefix}_${i}`)) return `${prefix}_${i}`;
  };
  const send = async (payload, message) => {
    const result = await host.rpc('markers/upsert', payload).catch((error) => ({ ok: false, error }));
    setLevel(status, result.ok ? message : t('srf-map.common.failed_2', result.error?.message || ''), result.ok ? 'ok' : 'bad');
  };

  function finishPolygon() {
    if (tool.value !== 'polygon' || draft.length < 3) {
      setLevel(status, t('srf-map.common.a_polygon_needs_at_least'), 'warn');
      return;
    }
    const o = options();
    const zoneName = name.value.trim() || autoName(kind.value.trim() || 'zone');
    send({ zones: [{ name: zoneName, kind: kind.value.trim() || 'info', shape: 'polygon', polygon: draft,
      min_z: o.min_z, max_z: o.max_z, properties: o.properties }] }, t('srf-map.markers.zone', zoneName));
    draft = [];
  }

  async function removeSelected() {
    if (!selected) {
      setLevel(status, t('srf-map.markers.click_a_name_in_the'), 'warn');
      return;
    }
    if (!confirm(tr('srf-map.common.delete_2', selected))) return;  // 체크박스(표시)와 헛갈려 엉뚱한 걸 지웠다
    const result = await host.rpc('markers/remove', { names: [selected] }).catch(() => ({ ok: false }));
    setLevel(status, result.ok ? t('srf-map.markers.deleted', selected) : t('srf-map.common.not_deleted'), result.ok ? 'ok' : 'bad');
    selected = '';
  }

  tool.addEventListener('change', () => {
    draft = [];
    host.captureMapClick(tool.value === 'view' ? null : onClick);
    setLevel(status, tool.value === 'view' ? t('srf-map.markers.view') : t('srf-map.markers.click_the_map'));
  });

  function onClick(world) {
    const o = options();
    const k = kind.value.trim();
    if (tool.value === 'marker') {
      const markerName = name.value.trim() || autoName(k || 'marker');
      const s = o.size;
      send({ markers: [{ name: markerName, kind: k || 'waypoint',
        pose: { position: { x: world.x, y: world.y, z: o.z }, orientation: quatOfYaw(o.yaw) },
        scale: { x: s[0] || 0, y: s[1] || 0, z: s[2] || 0 }, properties: o.properties }] }, t('srf-map.markers.marker_2', markerName));
    } else if (tool.value === 'polygon') {
      draft.push({ x: world.x, y: world.y });
      setLevel(status, t('srf-map.markers.points_finish_with_finish_zone', draft.length));
    } else if (tool.value === 'box' || tool.value === 'sphere') {
      draft.push({ x: world.x, y: world.y });
      if (draft.length < 2) {
        setLevel(status, tool.value === 'box' ? t('srf-map.markers.click_the_opposite_corner') : t('srf-map.markers.click_the_edge_of_the'));
        return;
      }
      const [a, b] = draft;
      draft = [];
      const zoneName = name.value.trim() || autoName(k || 'zone');
      const height = o.size[2] || (tool.value === 'box' ? 1.0 : 0);
      const zone = tool.value === 'box'
        ? { shape: 'box', pose: { position: { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2, z: o.z + height / 2 }, orientation: quatOfYaw(o.yaw) },
            size: { x: Math.abs(b.x - a.x), y: Math.abs(b.y - a.y), z: height } }
        : { shape: 'sphere', pose: { position: { x: a.x, y: a.y, z: o.z }, orientation: quatOfYaw(0) },
            size: { x: Math.hypot(b.x - a.x, b.y - a.y), y: 0, z: 0 } };
      send({ zones: [{ name: zoneName, kind: k || 'info', properties: o.properties, ...zone }] }, t('srf-map.markers.zone', zoneName));
    }
  }

  function select_(item, isZone) {
    selected = item.name;
    name.value = item.name;
    kind.value = item.kind;
    props.value = propertiesText(item.properties);
    if (isZone) {
      geometry.value = item.shape === 'polygon' ? `min_z=${item.min_z}; max_z=${item.max_z}` :
        `z=${(item.pose.position.z - (item.shape === 'box' ? item.size.z / 2 : 0)).toFixed(2)}; size=${item.size.x.toFixed(2)},${item.size.y.toFixed(2)},${item.size.z.toFixed(2)}`;
    } else {
      geometry.value = `z=${item.pose.position.z.toFixed(2)}; yaw=${((yawOf(item.pose.orientation) * 180) / Math.PI).toFixed(0)}`;
    }
    renderList();
  }

  function renderList() {
    list.textContent = '';
    // 전체 선택: 모두 켜짐 / 모두 꺼짐 / 일부 (중간 표시)
    const all = [...data.zones.map((z) => `z:${z.name}`), ...data.markers.map((m) => `m:${m.name}`)];
    if (all.length) {
      const shown = all.filter((key) => !hidden.has(key)).length;
      const head = element('div', 'marker-item');
      const master = document.createElement('input');
      master.type = 'checkbox';
      master.checked = shown === all.length;
      master.indeterminate = shown > 0 && shown < all.length;
      say(master, t('srf-map.markers.show_or_hide_all'), 'title');
      master.addEventListener('change', () => {
        for (const key of all) (master.checked ? hidden.delete(key) : hidden.add(key));
        saveHidden();
        renderList();
      });
      head.append(master, element('span', 'muted', t((tr) => `  ${tr('srf-map.markers.shown_on_the_map_all_2', shown, all.length)}`)));
      list.append(head);
    }
    const add = (item, isZone) => {
      const line = element('div', `marker-item${item.name === selected ? ' selected' : ''}`);
      const key = `${isZone ? 'z' : 'm'}:${item.name}`;
      const toggle = document.createElement('input');
      toggle.type = 'checkbox';
      toggle.checked = !hidden.has(key);
      say(toggle, t('srf-map.markers.show_on_the_map'), 'title');
      toggle.addEventListener('click', (event) => event.stopPropagation());  // 줄 선택과 구분
      toggle.addEventListener('change', () => {
        if (toggle.checked) hidden.delete(key); else hidden.add(key);
        saveHidden();
        renderList();
      });
      line.append(toggle, document.createTextNode(' '));
      const badge = element('span', 'marker-badge', isZone ? item.shape : '●');
      badge.style.color = colorOf(item, 1);
      const label = element('span', '', t((tr) => ` ${item.name}  ·  ${item.kind}${item.persistent ? '' : `  ${tr('srf-map.common.temporary')}`}`));
      const extra = element('span', 'muted', propertiesText(item.properties) ? `  ${propertiesText(item.properties)}` : '');
      line.append(badge, label, extra);
      line.style.cursor = 'pointer';
      line.addEventListener('click', () => select_(item, isZone));
      list.append(line);
    };
    data.zones.forEach((zone) => add(zone, true));
    data.markers.forEach((marker) => add(marker, false));
    if (!data.zones.length && !data.markers.length) list.append(element('div', 'muted', t('srf-map.markers.no_markers_or_zones')));
  }

  // 로봇마다 자기 마커 · 구역 (지도가 달라질 수 있다). 패널 (목록 · 편집) 은 보는 로봇 것, 2D · 3D 는 그리는 로봇 것
  const byOrigin = new Map();
  const empty = { markers: [], zones: [] };
  const focusKey = () => host.reference?.() || '';
  host.onTopic('map_markers', (message, origin) => {
    if (!message) return;
    byOrigin.set(origin || '', { markers: message.markers || [], zones: message.zones || [] });
    syncData();
  }, { allOrigins: true });
  function syncData() {
    const next = byOrigin.get(focusKey()) ?? (byOrigin.size === 1 ? [...byOrigin.values()][0] : empty);  // 꼬리표 없는 단일 로봇 · 아직 안 정해진 포커스
    if (next === data) return;
    data = next;
    renderList();
  }
  setInterval(syncData, 500);  // 보는 로봇이 바뀌면 패널도
  const drawData = () => {
    const origin = host.drawingApp?.()?.origin;
    return origin ? byOrigin.get(origin) ?? empty : data;
  };

  host.addOverlay({
    key: 'map_zones', topics: ['map_markers'],
    label: t('srf-map.markers.map_zones'),
    draw2d(ctx, { worldToScreen, scale }) {
      for (const zone of drawData().zones) {
        if (hidden.has(`z:${zone.name}`)) continue;
        const points = footprint(zone).map((p) => worldToScreen(p.x, p.y));
        if (zone.shape === 'path') {  // 길: 선 + 점, 첫 점에 이름
          if (points.length < 2) continue;
          ctx.beginPath();
          points.forEach((p, i) => (i ? ctx.lineTo(p.x, p.y) : ctx.moveTo(p.x, p.y)));
          ctx.strokeStyle = colorOf(zone, 0.95);
          ctx.lineWidth = zone.name === selected ? 3 : 2;
          ctx.stroke();
          ctx.fillStyle = colorOf(zone, 1);
          for (const p of points) { ctx.beginPath(); ctx.arc(p.x, p.y, 3, 0, Math.PI * 2); ctx.fill(); }
          ctx.font = '12px system-ui';
          ctx.fillText(zone.name, points[0].x + 6, points[0].y - 6);
          continue;
        }
        if (points.length < 3) continue;
        ctx.beginPath();
        points.forEach((p, i) => (i ? ctx.lineTo(p.x, p.y) : ctx.moveTo(p.x, p.y)));
        ctx.closePath();
        ctx.fillStyle = colorOf(zone, zone.name === selected ? 0.35 : 0.18);
        ctx.fill();
        ctx.setLineDash(zone.kind === 'keepout' ? [6, 4] : []);
        ctx.strokeStyle = colorOf(zone, 0.95);
        ctx.lineWidth = zone.name === selected ? 2.5 : 1.5;
        ctx.stroke();
        ctx.setLineDash([]);
        const cx = points.reduce((s, p) => s + p.x, 0) / points.length;
        const cy = points.reduce((s, p) => s + p.y, 0) / points.length;
        const limit = zone.properties?.speed_limit ? ` ≤${zone.properties.speed_limit}m/s` : '';
        ctx.fillStyle = colorOf(zone, 1);
        ctx.font = '12px system-ui';
        ctx.fillText(`${zone.name}${limit}`, cx - 20, cy);
      }
    },
    draw3d(ctx, { project3d }) {
      const line = (a, b) => {
        const pa = project3d(a[0], a[1], a[2]);
        const pb = project3d(b[0], b[1], b[2]);
        if (!pa || !pb) return;
        ctx.beginPath();
        ctx.moveTo(pa.x, pa.y);
        ctx.lineTo(pb.x, pb.y);
        ctx.stroke();
      };
      for (const zone of drawData().zones) {
        if (hidden.has(`z:${zone.name}`)) continue;
        ctx.strokeStyle = colorOf(zone, 0.9);
        ctx.lineWidth = 1.2;
        if (zone.shape === 'path') {  // 길: 바닥 선
          for (let i = 1; i < zone.polygon.length; ++i) {
            const a = zone.polygon[i - 1];
            const b = zone.polygon[i];
            line([a.x, a.y, 0.02], [b.x, b.y, 0.02]);
          }
          continue;
        }
        if (zone.shape === 'sphere') {  // 수평·수직 원 세 개
          const c = zone.pose.position;
          const r = zone.size.x;
          for (let ring = 0; ring < 3; ++ring) {
            for (let i = 0; i < 32; ++i) {
              const a0 = (i / 32) * Math.PI * 2;
              const a1 = ((i + 1) / 32) * Math.PI * 2;
              const pt = (a) => (ring === 0 ? [c.x + r * Math.cos(a), c.y + r * Math.sin(a), c.z]
                : ring === 1 ? [c.x + r * Math.cos(a), c.y, c.z + r * Math.sin(a)] : [c.x, c.y + r * Math.cos(a), c.z + r * Math.sin(a)]);
              line(pt(a0), pt(a1));
            }
          }
          continue;
        }
        let bottom;
        let top;
        if (zone.shape === 'box') {  // 회전 반영 여덟 꼭짓점 (yaw만 그린다)
          const z0 = zone.pose.position.z - zone.size.z / 2;
          const z1 = zone.pose.position.z + zone.size.z / 2;
          const base = footprint(zone);
          bottom = base.map((p) => [p.x, p.y, z0]);
          top = base.map((p) => [p.x, p.y, z1]);
        } else {
          const z0 = zone.min_z || 0;
          const z1 = zone.max_z || (zone.min_z ? zone.min_z : 0.3);  // 높이 제한 없는 2D 구역은 얇은 벽으로
          bottom = zone.polygon.map((p) => [p.x, p.y, z0]);
          top = zone.polygon.map((p) => [p.x, p.y, z1]);
        }
        for (let i = 0; i < bottom.length; ++i) {
          const j = (i + 1) % bottom.length;
          line(bottom[i], bottom[j]);
          line(top[i], top[j]);
          line(bottom[i], top[i]);
        }
      }
    },
  });
  host.addOverlay({
    key: 'map_markers', topics: ['map_markers'],
    label: t('srf-map.markers.map_markers'),
    draw2d(ctx, { worldToScreen, scale }) {
      for (const marker of drawData().markers) {
        if (hidden.has(`m:${marker.name}`)) continue;
        const p = worldToScreen(marker.pose.position.x, marker.pose.position.y);
        const yaw = yawOf(marker.pose.orientation);
        const sx = (marker.scale?.x || 0) * scale, sy = (marker.scale?.y || 0) * scale;
        const radius = Math.max(5, Math.max(sx, sy) / 2);
        ctx.fillStyle = colorOf(marker, marker.name === selected ? 0.6 : 0.35);
        ctx.strokeStyle = colorOf(marker, 1);
        ctx.lineWidth = 1.5;
        ctx.beginPath();
        // 가로·세로 크기가 따로 있는 큰 마커 (작업 매트·바구니) 는 실제 모양대로 사각형, 점 같은 마커는 원
        if (sx > 12 && sy > 12) {
          ctx.save();
          ctx.translate(p.x, p.y);
          ctx.rotate(-yaw);
          ctx.rect(-sx / 2, -sy / 2, sx, sy);
          ctx.restore();
        } else {
          ctx.arc(p.x, p.y, radius, 0, Math.PI * 2);
        }
        ctx.fill();
        ctx.stroke();
        const pose = marker.properties?.pose;  // 물품: standing | lying — 누운 것은 orientation 이 긴 축
        ctx.beginPath();
        if (pose === 'lying') {  // 긴 축: 가운데를 지나는 양 끝 선 (길이 properties.length, 모르면 12 cm)
          const half = Math.max(radius + 6, ((Number(marker.properties.length) || 0.12) / 2) * scale);
          ctx.moveTo(p.x - Math.cos(yaw) * half, p.y + Math.sin(yaw) * half);
          ctx.lineTo(p.x + Math.cos(yaw) * half, p.y - Math.sin(yaw) * half);
          ctx.lineWidth = 3;
        } else {  // 방향
          ctx.moveTo(p.x, p.y);
          ctx.lineTo(p.x + Math.cos(yaw) * (radius + 8), p.y - Math.sin(yaw) * (radius + 8));
        }
        ctx.stroke();
        ctx.lineWidth = 1.5;
        ctx.fillStyle = '#e8eef8';
        ctx.font = '12px system-ui';
        const z = marker.pose.position.z ? ` z${marker.pose.position.z.toFixed(2)}` : '';
        const how = pose === 'lying' ? ` ${tr('srf-map.markers.lying', Math.round(((yaw * 180) / Math.PI + 360) % 180))}` : pose === 'standing' ? ` ${tr('srf-map.common.standing')}` : '';
        // 종류 (properties.class — 확인해 적은 것) · lock on (properties.locked) 도 라벨에
        const klass = marker.properties?.class ? ` ${marker.properties.class}` : '';
        const lock = marker.properties?.locked === 'yes' ? '🔒 ' : '';
        ctx.fillText(`${lock}${marker.name}${klass}${sizeText(marker)}${z}${how}`, p.x + radius + 4, p.y - radius - 2);
      }
    },
    draw3d(ctx, { project3d }) {
      const line = (a, b) => {
        const pa = project3d(a[0], a[1], a[2]);
        const pb = project3d(b[0], b[1], b[2]);
        if (!pa || !pb) return;
        ctx.beginPath();
        ctx.moveTo(pa.x, pa.y);
        ctx.lineTo(pb.x, pb.y);
        ctx.stroke();
      };
      for (const marker of drawData().markers) {
        if (hidden.has(`m:${marker.name}`)) continue;
        const p = marker.pose.position;
        ctx.strokeStyle = colorOf(marker, 1);
        ctx.lineWidth = 1.5;
        line([p.x, p.y, 0], [p.x, p.y, p.z]);  // 바닥에서 높이까지 기둥
        const yaw = yawOf(marker.pose.orientation);
        const sc = marker.scale || {};
        if (sc.x > 0 && sc.y > 0 && sc.z > 0) {  // 부피가 있으면 (scale x·y·z) 자리(가운데)·방향대로 상자
          const c = Math.cos(yaw), sn = Math.sin(yaw);
          const corners = [[1, 1], [1, -1], [-1, -1], [-1, 1]].map(([u, v]) => {
            const dx = (u * sc.x) / 2, dy = (v * sc.y) / 2;
            return [p.x + dx * c - dy * sn, p.y + dx * sn + dy * c];
          });
          const z0 = p.z - sc.z / 2, z1 = p.z + sc.z / 2;
          for (let i = 0; i < 4; ++i) {
            const a = corners[i], b = corners[(i + 1) % 4];
            line([a[0], a[1], z0], [b[0], b[1], z0]);
            line([a[0], a[1], z1], [b[0], b[1], z1]);
            line([a[0], a[1], z0], [a[0], a[1], z1]);
          }
        }
        line([p.x, p.y, p.z], [p.x + Math.cos(yaw) * 0.15, p.y + Math.sin(yaw) * 0.15, p.z]);
        const s = project3d(p.x, p.y, p.z);
        if (s) {
          ctx.fillStyle = colorOf(marker, 1);
          ctx.beginPath();
          ctx.arc(s.x, s.y, 4, 0, Math.PI * 2);
          ctx.fill();
          ctx.fillStyle = '#e8eef8';
          ctx.font = '11px system-ui';
          ctx.fillText(`${marker.name}${sizeText(marker)}`, s.x + 6, s.y - 6);
        }
      }
    },
  });
  host.addOverlay({  // 그리는 중인 구역 (레이어를 꺼도 보인다)
    draw2d(ctx, { worldToScreen }) {
      if (draft.length) {  // 그리는 중
        ctx.strokeStyle = 'rgba(255,255,255,0.9)';
        ctx.setLineDash([4, 3]);
        ctx.beginPath();
        draft.forEach((d, i) => {
          const p = worldToScreen(d.x, d.y);
          i ? ctx.lineTo(p.x, p.y) : ctx.moveTo(p.x, p.y);
        });
        ctx.stroke();
        ctx.setLineDash([]);
        for (const d of draft) {
          const p = worldToScreen(d.x, d.y);
          ctx.fillStyle = '#fff';
          ctx.fillRect(p.x - 3, p.y - 3, 6, 6);
        }
      }
    },
  });
  renderList();
}
