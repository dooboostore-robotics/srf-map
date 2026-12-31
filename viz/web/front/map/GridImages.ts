/** 2D 지도를 그림으로: 벽 어두움 · 빈 곳 밝음 · 모름 투명. 받은 장마다 한 번 만든다 */
export class GridImages {
  private readonly made = new WeakMap<SrfViz.Grid, HTMLCanvasElement>();

  constructor(private readonly document: Document) {}

  /** 떼어 줘도 도는 함수: host.draw 가 받는다 */
  readonly of = (grid: SrfViz.Grid) => {
    if (!grid.width || !grid.height) return null;
    if (!this.made.has(grid)) this.made.set(grid, this.paint(grid));
    return this.made.get(grid)!;
  };

  private paint(grid: SrfViz.Grid) {
    const image = this.document.createElement('canvas');
    image.width = grid.width;
    image.height = grid.height;
    const context = image.getContext('2d')!, picture = context.createImageData(grid.width, grid.height), pixels = picture.data;
    for (let i = 0; i < grid.width * grid.height; ++i) {
      const value = grid.data[i], at = i * 4;
      if (value < 0) continue;  // 모름: 만들 때부터 투명
      if (value >= 65) { pixels[at] = 28; pixels[at + 1] = 34; pixels[at + 2] = 44; }
      else { pixels[at] = 150; pixels[at + 1] = 160; pixels[at + 2] = 172; }
      pixels[at + 3] = 255;
    }
    context.putImageData(picture, 0, 0);
    return image;
  }
}
