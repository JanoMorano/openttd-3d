// GPL-2.0-only. The OpenGFX transmitter sprite is placed at tile (7, 7).
const offset = [-26, -71];
const point = (column, row, depth) => {
  const across = (column + offset[0]) / 2;
  return [(depth + across) / 2, depth - row - offset[1], (depth - across) / 2];
};
const beam = (name, from, to, width, pixel) => ({kind:'brace', name, from, to, width, pixel});

function mast() {
  // The farther upright projects behind the central front upright.
  const uprights = [
    {column:21.5, depth:2.55, top:18.2, width:.13, pixel:[21,37]},
    {column:23.5, depth:4.7, top:18.8, width:.13, pixel:[23,37]},
    {column:27, depth:5.7, top:17.2, width:.25, pixel:[26,37]},
    {column:30.5, depth:4.7, top:17.2, width:.13, pixel:[30,38]},
    {column:32.5, depth:2.55, top:17.2, width:.13, pixel:[32,37]},
    {column:27, depth:.55, top:17.2, width:.19, pixel:[27,37]},
  ];
  const parts = uprights.map(({column, depth, top, width, pixel}, i) => {
    const [x,y,z] = point(column,top,depth);
    if (i===5) return beam('upright-5',[x,width,z],[x,y-width,z],width,pixel);
    return {kind:'box',name:'upright-'+i,x0:x-width,y0:0,z0:z-width,x1:x+width,y1:y,z1:z+width,bottom:true};
  });
  for (const [i,a] of uprights.entries()) {
    const b = uprights[(i+1)%uprights.length];
    const rowAt = (column, row, rise) => row-rise*(1-Math.abs(column-27)/5.5);
    for (let stage=0;stage<8;stage++) {
      const row = 23.75+7*stage;
      const name = 'lattice-'+i+'-'+stage;
      parts.push(beam(name+'-up',point(a.column,rowAt(a.column,row,2.2),a.depth),
        point(b.column,rowAt(b.column,row,2.2),b.depth),.14,a.pixel));
      if (stage<7) parts.push(beam(name+'-down',point(a.column,rowAt(a.column,row+1.4,-3.3),a.depth),
        point(b.column,rowAt(b.column,row+1.4,-3.3),b.depth),.14,b.pixel));
    }
  }
  parts.push(
    beam('guy-left',point(.5,73.575,2.746),point(22.8125,18.75,2.25),.145,[15,38]),
    beam('guy-right',point(54.5,73.45,2.66),point(33.25,18.75,2.25),.15,[43,43]),
  );
  return parts;
}

function dish(name, column, row, depth, major, minor, angle, front) {
  // Construct a bowl in camera space. The screen-space ellipse
  // gives the rim's tilt, while the rings give its back and concave face.
  const right = [Math.SQRT1_2,0,-Math.SQRT1_2];
  const down = [1/Math.sqrt(6),-2/Math.sqrt(6),1/Math.sqrt(6)];
  const toward = [1/Math.sqrt(3),1/Math.sqrt(3),1/Math.sqrt(3)];
  const center = point(column,row,depth);
  const dx = Math.cos(angle), dy = Math.sin(angle);
  const a = right.map((v,k) => v*dx*major/Math.sqrt(8)+down[k]*dy*major/Math.sqrt(6));
  const b = right.map((v,k) => v*(-dy)*minor/Math.sqrt(8)+down[k]*dx*minor/Math.sqrt(6));
  const thickness = Math.sqrt(Math.max(0,Math.hypot(...a)**2-Math.hypot(...b)**2));
  for (const k of [0,1,2]) b[k] += toward[k]*thickness*front;
  const normal = [
    b[1]*a[2]-b[2]*a[1],
    b[2]*a[0]-b[0]*a[2],
    b[0]*a[1]-b[1]*a[0],
  ];
  const radius = Math.hypot(...normal);
  return {kind:'loft',name,rings:[[-1.95,.19],[-1.35,.67],[-.65,.91],[0,1],[.22,.96],[-.43,.68],[-.95,.17]].map(([axial,scale]) =>
    Array.from({length:12},(_,i) => {
      const turn = i*Math.PI/6;
      return center.map((v,k) => {
        const displacement = normal[k]*axial/radius+scale*(a[k]*Math.cos(turn)+b[k]*Math.sin(turn));
        return v+(k===1 ? 2 : 1)*displacement;
      });
    }))};
}

function mounts() {
  const head = point(27.5,19,3.8);
  return [
    beam('upper-mast',head,point(29.5,1.4,3.8),.13,[29,9]),
    beam('upper-light-bracket',point(26.55,5.55,3.8),point(29.5,6.8,3.8),.11,[29,6]),
    beam('left-dish-mount',head,point(23.5,12.5,1.85),.48,[25,15]),
    beam('right-dish-mount',head,point(36,13.2,1.95),.46,[33,16]),
    beam('upper-dish-mount',point(29.5,5.5,3.8),point(32.4,4.7,2.9),.43,[31,5]),
  ];
}

export const TRANSMITTER_TRACE = {
  sprite:2601, ground:3962, anchor:[7,7], uvDensity:6, samplePixelCells:true, holes:'ground',
  description:'Příhradový stožár se šesti stojinami, šikmými vzpěrami, dvěma kotevními lany a třemi prohnutými anténami. Textura vychází z původního spritu OpenGFX.',
  read:()=>({}),
  parts:()=>[
    ...mast(),
    ...mounts(),
    dish('left-dish',22.9,11.4,2.9,10.55,4.85,.9,1),
    dish('right-dish',39.2,14.95,2.8,9.3,5.55,-.915,-1),
    dish('upper-dish',32.2,5.7,3.8,6.95,2.7,-.84,-1),
  ],
};

const metalSwatch=(x,y)=>({pixels:Array.from({length:16},(_,i)=>[x+i%4,y+Math.floor(i/4)])});
export const TRANSMITTER_OBJECT_TRACE = {
  ...TRANSMITTER_TRACE,
  description:TRANSMITTER_TRACE.description+' Odvrácené plochy každé antény používají šedé texely vlastní mísy ze spritu 2601.',
  surfaceSwatches:{'left-dish':metalSwatch(19,11),'right-dish':metalSwatch(39,10),'upper-dish':metalSwatch(33,1)},
};
