// GPL-2.0-only. OpenGFX aqueduct middle and four heads. The game X axis
// is catalog z. Coordinates use the native 16-unit tile and 8-unit height step.
import {turn} from './iso-render.mjs';

const box = (name, x0, y0, z0, x1, y1, z1) => ({
  kind:'box',name,x0,y0,z0,x1,y1,z1,bottom:true,
});

const water = {sprite:5397,rect:[25,15,12,13]};
const curbX = {sprite:5397,rect:[39,28,5,4]};
const curbY = {sprite:5398,rect:[10,24,5,4]};
const darkStone = {sprite:5397,rect:[29,7,5,4]};
const nearPillar = {sprite:5399,rect:[29,1,2,7]};
const sidePillar = {sprite:5400,rect:[1,1,2,7]};
const brass = {sprite:5397,rect:[32,0,1,5]};
const brightRail = {sprite:5397,rect:[29,2,2,1]};
const sideRail = {sprite:5398,rect:[35,4,2,1]};

export const AQUEDUCT_TRACE = {
  sources:[5397,5398,5399,5400],
  nativeSprites:{5393:'ramp-sw',5394:'ramp-se',5395:'ramp-ne',5396:'ramp-nw',
    5397:'middle-x',5398:'middle-y',5399:'pillar-x',5400:'pillar-y'},
  description:'Střední díl akvaduktu a čtyři nativní zakončení. Otevřené koryto a zábradlí plynule navazují na sousední díl.',
  parts() {
    // The preview uses a three-step drop under the channel. The native pillar
    // sprite is a repeated pair, with a second pair behind it on tall bridges.
    const parts = [
      box('deck',.5,24.8,0,15.5,27.85,16),
      box('water',3.3,27.85,0,12.7,28.28,16),
      box('curb-far',.5,27.85,0,3.3,29.45,16),
      box('curb-near',12.7,27.85,0,15.5,29.45,16),
    ];
    for (const [side, x, pier] of [['far',.85,5.15],['near',15.15,14.15]]) {
      for (const [end, z] of [['start',.15],['end',13.45]])
        parts.push(box(`pillar-${side}-${end}`,pier-.75,0,z,pier+.75,24.8,z+1.3));
      for (const [row, y] of [30.5,32,33.5].entries())
        parts.push(box(`rail-${side}-${row}`,x-.13,y,0,x+.13,y+.44,16));
      for (const [post, z] of [.21,4,8,12,15.79].entries())
        parts.push(box(`post-${side}-${post}`,x-.21,29.45,z-.21,x+.21,34.05,z+.21));
    }
    return parts;
  },
  // Each rectangle is opaque and covers the whole face with standard UVs.
  // The end grain and hidden faces reuse suitable native material samples.
  material(name, normal) {
    const [nx,ny,nz] = normal;
    if (name==='water') return water;
    if (name.startsWith('pillar-')) return nx>0||ny>0 ? nearPillar : sidePillar;
    if (name.startsWith('post-')) return brass;
    if (name.startsWith('rail-')) return nx>0||ny>0 ? brightRail : sideRail;
    if (ny<0||nx<0) return darkStone;
    return nz ? curbY : curbX;
  },
};

function head(sprite,direction,rotation){
  const across=rotation%2===1;
  const orient=([x,y,z])=>turn([x/16,y,z/16],rotation).map((value,axis)=>axis===1?value:value*16);
  return {
    label:`Zakončení ${direction} · #${sprite}`,
    sources:[sprite],
    description:`Zakončení ${direction} podle spritu ${sprite}. Voda je ve výšce středního dílu, kamenná opěra pod korytem navazuje na jeden stupeň svahu.`,
    parts(){
      const channel=AQUEDUCT_TRACE.parts().filter(part=>!part.name.startsWith('pillar-'));
      const parts=channel.map(({name,x0,y0,z0,x1,y1,z1})=>{
        const [a,,b]=orient([x0,y0,z0]),[c,,d]=orient([x1,y1,z1]);
        return box(name,Math.min(a,c),y0,Math.min(b,d),Math.max(a,c),y1,Math.max(b,d));
      });
      const rings=[[0,23.8],[16,15.8]].map(([z,bottom])=>[
        [.5,bottom,z],[.5,24.8,z],[15.5,24.8,z],[15.5,bottom,z],
      ].map(orient));
      return [...parts,{kind:'loft',name:'abutment',rings}];
    },
    material(name,normal){
      const [nx,ny]=normal;
      let rect=across?curbY.rect:curbX.rect;
      if(name==='water')rect=water.rect;
      else if(name.startsWith('post-'))rect=across?[29,0,1,6]:brass.rect;
      else if(name.startsWith('rail-'))rect=across?sideRail.rect:brightRail.rect;
      else if(name==='abutment'||ny<0||nx<0)rect=across?[46,16,4,3]:[14,15,4,3];
      return {sprite,rect};
    },
  };
}

// Match GetBridgeRampDirectionBaseOffset and the OpenGFX head table.
AQUEDUCT_TRACE.frames=[
  {label:'Střední díl · #5397–5400',description:'Střední díl s průchozím korytem, dvěma zábradlími a čtyřmi pilíři.'},
  ...['JZ','JV','SV','SZ'].map((direction,rotation)=>head(5393+rotation,direction,rotation)),
];
