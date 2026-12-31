/** 지도의 신분: origin = 처음 만들 때 정해 안 바뀐다 (같은 계보), id = 고칠 때마다 새로. 둘 다 같으면 같은 내용의 지도 */
export type MapIds = { origin?: string; id?: string };
/** map_list 의 한 줄 */
export type SavedMap = MapIds & { name: string; mesh?: boolean; splats?: number };

/** App 마다 저장된 지도들 (그 App 의 map_list) */
export class MapLists {
  private readonly all = new Map<string, Map<string, MapIds>>();  // App 의 꼬리표 → 지도 이름 → 신분

  /** false = 읽을 수 없는 글 */
  take(text: string, origin = '') {
    let maps: SavedMap[];
    try { maps = JSON.parse(text || '[]'); } catch { return false; }
    if (!Array.isArray(maps)) return false;
    this.all.set(origin, new Map(maps.filter((map) => map.name).map(({ name, origin, id }) => [name, { origin, id }])));
    return true;
  }

  has(app: string) { return this.all.has(app); }
  names(app: string) { return [...this.all.get(app)?.keys() ?? []]; }
  idsOf(app: string, name: string) { return this.all.get(app)?.get(name); }
}
