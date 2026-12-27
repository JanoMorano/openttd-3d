// GPL-2.0-only. Volumes traced from the four OpenGFX airfield flag frames.

// Station positions are measured in projected pixels: x, upper edge, lower edge.
// The varying depth along the span gives the cloth its inferred folds in 3D.
const clothProfiles=[
  [[.25,-18.48,-18.32],[2,-19.45,-17.25],[3.6,-21.72,-17.93],
    [6.45,-23.9,-18.18],[8.45,-23.88,-18.92],[9.85,-23.86,-20.3]],
  [[.2,-20.58,-20.37],[2,-21.7,-19.22],[4.4,-21.88,-17.31],
    [6.3,-22.92,-17.28],[7.8,-23.92,-18.1],[9.85,-22.46,-19.33]],
  [[.2,-18.55,-18.31],[2,-20.37,-18.21],[5.55,-23.82,-18.46],
    [7.6,-23.84,-18.13],[8.55,-23.83,-19.03],[9.85,-23.82,-20.22]],
  [[1.23,-19.6,-19.33],[2.5,-20.01,-18.21],[4.15,-22.85,-18.2],
    [6.48,-22.93,-17.28],[7.85,-23.91,-18.21],[9.85,-22.38,-19.29]],
];

function cloth(profile,frame){
  const [tip]=profile[0];
  return {kind:'loft',name:'wind-flag-cloth',rings:profile.map(([x,top,bottom])=>{
    const span=(x-tip)/(9.85-tip);
    const depth=-3.25+2.55*(1-span)+.65*Math.sin(Math.PI*span)*Math.cos(6*span-frame*Math.PI/2);
    const halfThickness=.12+.34*span;
    const vertex=(y,side)=>[(depth+x/2+side*halfThickness)/2,depth-y,(depth-x/2+side*halfThickness)/2];
    return [vertex(top,1),vertex(top,-1),vertex(bottom,-1),vertex(bottom,1)];
  })};
}

// The grey pole lands at the opaque base column, close to the native fence.
const mast={kind:'box',name:'wind-flag-mast',x0:.31,y0:0,z0:-3.94,x1:.69,y1:18.28,z1:-3.56,bottom:true};

export const WINDSOCK_FRAMES=clothProfiles.map((profile,frame)=>({
  sprite:2676+frame,
  anchor:[11,4],
  uvDensity:8,
  samplePixelCells:true,
  parts:()=>[mast,cloth(profile,frame)],
}));
