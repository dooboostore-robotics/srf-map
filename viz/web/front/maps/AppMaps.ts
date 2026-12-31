import { MapLists } from '../MapLists.ts';
import type { SavedMaps } from './map_window.ts';
import type { MapsHost } from './MapsHost.ts';

/** App 마다의 저장된 지도를 이 패널이 보이는 꼴로. 다른 로봇의 지도는 "copy" 로 이 로봇에 한 벌 복사해 온다 */
export class AppMaps implements SavedMaps {
  private readonly lists = new MapLists();

  constructor(private readonly host: MapsHost) {}

  take(text: string, origin?: string) { return this.lists.take(text, origin); }

  here() { return this.host.reference(); }
  label(app: string) { return this.host.appLabel(app) || app; }
  names(app: string) { return this.lists.names(!this.lists.has(app) && app === this.here() ? '' : app); }  // '' = 꼬리표 없는 로봇 하나
  others() { return this.host.apps().map((app) => app.origin).filter((app) => app !== this.here()); }

  idText(app: string, name: string) { const ids = this.shortIds(app, name); return ids ? ` · ${ids.origin}/${ids.id}` : ''; }
  idLong(name: string) { const ids = this.shortIds(this.here(), name); return ids ? ` · origin ${ids.origin} · id ${ids.id}` : ''; }

  freeName(name: string) {
    let free = name;
    for (let n = 2; name && this.names(this.here()).includes(free); n += 1) free = `${name}-${n}`;
    return free;
  }

  private shortIds(app: string, name: string) {
    const ids = this.lists.idsOf(this.lists.has(app) ? app : '', name);
    return ids?.id ? { origin: (ids.origin || '').slice(0, 6), id: ids.id.slice(0, 6) } : null;
  }
}
