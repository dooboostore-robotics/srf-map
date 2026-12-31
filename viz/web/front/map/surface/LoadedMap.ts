import type { SavedMap } from '../../MapLists.ts';
import type { SurfaceHost } from './SurfaceHost.ts';

/** 지금 불러온 지도에 3D 의 무엇이 저장되어 있나: map_list 의 그 줄 (받지 않고 안다). undefined = 모른다 — C++ 의 saved_mesh 와 같다 */
export class LoadedMap {
  private readonly read = new WeakMap<object, Map<string, SavedMap>>();  // 온 목록마다 한 번

  constructor(private readonly host: SurfaceHost) {}

  /** 면이 있나 */
  get faces() { const map = this.saved(); return map === null ? false : map?.mesh; }
  /** 스플랫 수 */
  get splats() { const map = this.saved(); return map === null ? 0 : map?.splats; }

  /** null = 불러온 것이 없다 */
  private saved() {
    const { host, read } = this, name = host.latest('map_name')?.data, list = host.latest('map_list');
    if (name === '') return null;
    if (!list) return undefined;
    if (!read.has(list)) { try { read.set(list, new Map(JSON.parse(list.data).map((map: SavedMap) => [map.name, map]))); } catch { read.set(list, new Map()); } }
    return read.get(list)!.get(name!);
  }
}
