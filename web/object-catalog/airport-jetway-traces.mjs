// GPL-2.0-only. Volumes read from the pinned OpenGFX airport passages.
import {atHeight} from './sprite-trace.mjs';

// Drawn roof edges are in sprite pixels. Inverting at the selected roof height
// preserves the oblique axes of the corridors without tilting the walls.
function corridor(name, offset, roof, floorHeight, roofHeight) {
  const top = roof.map(([x, y]) => atHeight(roofHeight, x, y, offset));
  const floor = top.map(([x, , z]) => [x, floorHeight, z]);
  return {kind: 'loft', name, rings: [floor, top]};
}

function support(name, x0, z0, x1, z1, height) {
  return {kind: 'box', name, x0, y0: 0, z0, x1, y1: height, z1, bottom: true};
}

export const JETWAY_COMPONENTS = {
  // station_land.h stores native (x,y). Catalog world coordinates are (y,x).
  25: {
    sprite: 2659, anchor: [11, 7], uvDensity: 8, samplePixelCells: true,
    // The cabin hides its pier in the native view. Reuse its gray lower frame.
    swatches: {'gate-pier': [2659, 15, 16]},
    parts() {
      const offset = [-8, -9];
      return [
        corridor('stand-lounge', offset, [[0, 5], [11.4, 5], [12.1, 7.7], [.15, 7.7]], 7, 13.25),
        corridor('terminal-link', offset, [[10.35, 0], [15.05, 0], [15.05, 7.9], [10.35, 7.9]], 7, 13.25),
        corridor('gate-cabin', offset, [[10.75, 6.95], [14.9, 5.85], [17, 7.45], [16.95, 10.1], [11.35, 8.55]], 6.4, 13.25),
        support('gate-pier', 4.57, 1.22, 5.52, 1.96, 7.1),
      ];
    },
  },
  26: {
    sprite: 2660, anchor: [7, 2], uvDensity: 8, samplePixelCells: true,
    parts() {
      const offset = [-9, -16];
      return [
        corridor('stand-lounge', offset, [[0, 9.05], [14.35, 9.05], [15.85, 11.6], [.15, 11.6]], 7.57, 14),
        corridor('terminal-link', offset, [[12.05, 9.65], [21.65, 0], [26.9, 2], [16.95, 11.6]], 8.15, 14),
        support('junction-pier', 3.7, 1.32, 5.35, 2.22, 9),
      ];
    },
  },
  27: {
    sprite: 2661, anchor: [2, 3], uvDensity: 8, samplePixelCells: true,
    parts() {
      const offset = [-12, -14];
      return [
        corridor('pier-west-link', offset, [[0, 2.45], [4.05, 0], [17.55, 6.6], [14.3, 9.85]], 7.5, 13.6),
        corridor('pier-east-link', offset, [[14.8, 6], [27.9, 6], [27.9, 8.8], [14.8, 8.8]], 7.15, 13.6),
        support('junction-pier', 2.72, 1.52, 4.08, 2.85, 8.55),
      ];
    },
  },
  28: {
    sprite: 2662, anchor: [8, 0], uvDensity: 8, samplePixelCells: true,
    parts() {
      return [
        corridor('ground-passage', [-29, -10], [[0, 16.3], [31.3, 0], [35.9, 2.75], [5.1, 19.8]], 0, 4.8),
      ];
    },
  },
};
