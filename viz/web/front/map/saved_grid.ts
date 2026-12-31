import { tr } from 'srf-viz/i18n';
import type { MapHost } from './MapHost.ts';

/** 저장된 지도 (map.pgm + map.yaml) 를 그 로봇에서 조각으로 받아 OccupancyGrid 모양으로 (map_catalog/get_map_image 를 map/image 로) */
export async function fetchGrid(host: MapHost, { origin, name }: { origin: string; name: string }) {
  let bytes: Uint8Array | null = null, yaml = '', offset = 0;
  for (;;) {
    const part = await host.callService('map/image', { name, offset }, { timeoutMs: 15000, app: origin });
    if (!part.ok) throw new Error(part.message || tr('srf-map.map.not_there'));
    if (part.yaml) yaml = part.yaml;
    if (!bytes) bytes = new Uint8Array(part.total);
    const chunk = Uint8Array.from(atob(part.pgm || ''), (c) => c.charCodeAt(0));
    bytes.set(chunk, offset);
    offset += chunk.length;
    if (!chunk.length || offset >= part.total) break;
  }
  return gridOf(bytes, yaml);
}

function gridOf(bytes: Uint8Array, yaml: string): SrfViz.Grid {
  let at = 0;
  const token = () => {  // PGM 머리: P5 너비 높이 최댓값 (# 주석 건너뛰기)
    for (;;) {
      while (/\s/.test(String.fromCharCode(bytes[at]))) at += 1;
      if (bytes[at] !== 35) break;
      while (bytes[at] !== 10) at += 1;
    }
    let text = '';
    while (at < bytes.length && !/\s/.test(String.fromCharCode(bytes[at]))) text += String.fromCharCode(bytes[at++]);
    return text;
  };
  if (token() !== 'P5') throw new Error(tr('srf-map.map.map_pgm_is_not_p5'));
  const width = Number(token()), height = Number(token());
  token();
  at += 1;
  const number = (key: string, fallback: number) => Number((new RegExp(`^${key}:\\s*([-0-9.eE]+)`, 'm').exec(yaml) || [])[1] ?? fallback);
  const origin = (/^origin:\s*\[([^\]]*)\]/m.exec(yaml) || [])[1]?.split(',').map(Number) ?? [0, 0, 0];
  const negate = number('negate', 0), free = number('free_thresh', 0.196), occupied = number('occupied_thresh', 0.65);
  const data = new Int8Array(width * height);
  for (let y = 0; y < height; ++y) {
    for (let x = 0; x < width; ++x) {
      const p = bytes[at + y * width + x];
      const value = negate ? p / 255 : (255 - p) / 255;  // 어두울수록 막힘 (map_server 와 같은 뜻)
      data[(height - 1 - y) * width + x] = value > occupied ? 100 : value < free ? 0 : -1;  // pgm 첫 줄 = 지도 맨 위
    }
  }
  return {
    header: { frame: 'map' }, width, height, resolution: number('resolution', 0.05), data,
    origin: { position: { x: origin[0] || 0, y: origin[1] || 0, z: 0 }, orientation: { x: 0, y: 0, z: Math.sin((origin[2] || 0) / 2), w: Math.cos((origin[2] || 0) / 2) } },
  };
}
