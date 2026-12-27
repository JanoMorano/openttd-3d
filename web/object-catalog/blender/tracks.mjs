// GPL-2.0-only. Plain tracks and roads: flat ground with exactly the sprites the
// game stacks for a set of TrackBits or RoadBits (rail_cmd.cpp DrawTrackBits,
// road_cmd.cpp). Rails stand a little above the ballast, the monorail beam rests
// on its feet; roads and the maglev trough are flat in the drawing and stay flat.

// First sprites per family; electric rails are drawn like plain ones, their wires are a separate layer.
const FAMILIES=[
  {name:'Železnice',y:1011,ns:1035,base:1018,single:{X:1005,Y:1006,N:1007,S:1008,E:1009,W:1010}},
  {name:'Elektrifikovaná železnice',same:0},
  {name:'Jednokolejka',y:1093,ns:1117,base:1100,single:{X:1087,Y:1088,N:1089,S:1090,E:1091,W:1092}},
  {name:'Magnetická dráha',y:1175,ns:1199,base:1182,single:{X:1169,Y:1170,N:1171,S:1172,E:1173,W:1174}},
];
import {tramSwatches,tramWires} from './tram-wires.mjs';
export const family=t=>FAMILIES[FAMILIES[t].same??t];
const BITS=[['X',1],['Y',2],['N',4],['S',8],['W',16],['E',32]];
const PLAIN={2:0,1:1,4:2,8:3,32:4,16:5,3:6};
/** Ground sprites of a track tile, bottom to top. */
export function trackSprites(type,bits){
  const {y,ns,base,single}=family(type);
  if(bits in PLAIN)return [y+PLAIN[bits]];
  if(bits===12||bits===48)return [ns+(bits===48?1:0)];
  const free=[37,25,22,42].findIndex(mask=>!(bits&mask));
  return [base+(free<0?4:free),...BITS.filter(([,b])=>bits&b).map(([k])=>single[k])];
}
export const pieces=bits=>BITS.filter(([,b])=>bits&b).map(([k])=>k);

// Where the drawing has the rails, as the coordinate across the track on the
// ground: x for X, z for Y, x+z for N and S, x-z for E and W; `half` in the same unit.
const RAILS={X:[6.88,9.63],Y:[6.25,9],N:[5.5,8.5],S:[21.5,24.5],E:[7.25,10.25],W:[-8.75,-5.75]};
const BEAM={X:7.5,Y:7.12,N:6.5,S:22.5,E:8.75,W:-7.25};
/** Outline [x,z] of a strip of the tile across from a to b. */
const strip=(dir,a,b)=>dir==='X'?[[a,0],[a,16],[b,16],[b,0]]:dir==='Y'?[[0,a],[0,b],[16,b],[16,a]]:
  dir==='N'?[[a,0],[0,a],[0,b],[b,0]]:dir==='S'?[[16,a-16],[a-16,16],[b-16,16],[16,b-16]]:
  dir==='E'?[[a,0],[16,16-a],[16,16-b],[b,0]]:[[0,-a],[16+a,16],[16+b,16],[0,-b]];
const prism=(ring,low,high)=>[ring.map(([x,z])=>[x,high,z]),
  ...ring.map((p,i)=>{const q=ring[(i+1)%ring.length];return [[p[0],high,p[1]],[p[0],low,p[1]],[q[0],low,q[1]],[q[0],high,q[1]]];})];
// A thing of height h that the drawing shows at v stands h further from the camera's foot point.
const lift=(dir,v,h)=>'XY'.includes(dir)?v+h/2:'NS'.includes(dir)?v+h:v;
const middle=dir=>({X:[8,8],Y:[8,8],N:[4,4],S:[12,12],E:[12,4],W:[4,12]})[dir];

// The outermost pixels of a tile are missing in the drawing; they continue the
// picture next to them, so the border is a part of its own.
const quad=(a,b,c,d)=>[[a,0,b],[a,0,d],[c,0,d],[c,0,b]],E=.8;
const ground=[quad(E,E,16-E,16-E)],border=[quad(0,0,16,E),quad(0,16-E,16,16),quad(0,E,E,16-E),quad(16-E,E,16,16-E)];
/** Named faces of the tile: the ground and what stands on it. */
export function trackMeshes(type,bits){
  const out={ground,border},kind=FAMILIES[type].same??type;
  for(const dir of pieces(bits)){
    const half='XY'.includes(dir)?.27:.5;
    if(kind===0)RAILS[dir].forEach((v,i)=>{const c=lift(dir,v,.4);out[`rail-${dir}-${i}`]=prism(strip(dir,c-half,c+half),0,.4);});
    if(kind===2){
      const c=lift(dir,BEAM[dir],1.2),w=half*1.4;out[`beam-${dir}`]=prism(strip(dir,c-w,c+w),.5,1.2);
      // Feet in the same rhythm as the dark spots of the drawing.
      const ring=strip(dir,c-w,c+w),n='XY'.includes(dir)?4:2,at=(a,b,t)=>a.map((v,k)=>v+(b[k]-v)*t);
      for(let i=0;i<n;i++){const t=(i+.5)/n,d=.05*4/n;out[`foot-${dir}-${i}`]=prism([at(ring[0],ring[1],t-d),at(ring[0],ring[1],t+d),at(ring[3],ring[2],t+d),at(ring[3],ring[2],t-d)],0,.5).slice(1);}
    }
  }
  return out;
}

const layered=(sprites,meshes,shape)=>{
  const layers={ground:sprites.map(n=>[n,0,0]),sprite:[],all:sprites.map(n=>[n,0,0])};
  return {components:[{layers:layers.ground,anchor:[0,0],uvDensity:6,samplePixelCells:true,holes:'ground',read:()=>({}),...shape,
    parts:()=>Object.entries(meshes).map(([name,faces])=>({kind:'mesh',name,faces}))}],sources:sprites};
};
const pixel=([x,z])=>[Math.floor(2*(x-z)+31),Math.floor(x+z)];
const patch=p=>Array(16).fill(p); // a patch is 16 pixels
const DIRS={X:'směr X',Y:'směr Y',N:'severní roh',S:'jižní roh',W:'západní roh',E:'východní roh'};

export function trackRecipe(type,bits){
  const sprites=trackSprites(type,bits),meshes=trackMeshes(type,bits),kind=FAMILIES[type].same??type,first=pieces(bits)[0],m=middle(first);
  // Slivers of ballast hidden behind a rail, and the far sides of the rails.
  const bed=pixel(kind===2?[m[0]+1.6,m[1]+1.1]:m),surfaceSwatches={},surfaceFill=kind===3?{}:{'ground-f0':patch(bed)};
  for(const [name,faces] of Object.entries(meshes))if(!['ground','border'].includes(name)){
    const [part,dir]=name.split('-'),v=part==='rail'?RAILS[dir][+name.split('-')[2]]:BEAM[dir],q=middle(dir);
    const p='X'===dir?[v,q[1]]:'Y'===dir?[q[0],v]:'NS'.includes(dir)?[v/2,v/2]:[8+v/2,8-v/2];
    const [px,py]=pixel(p);
    surfaceSwatches[name]={pixels:patch([px,part==='foot'?py+2:py])};
  }
  return layered(sprites,meshes,{surfaceSwatches,surfaceFill});
}
const flat=sprites=>layered(sprites,{ground,border},{surfaceSwatches:{},surfaceFill:{}});

const HEIGHT=['Kolejnice jsou o kousek vyšší než štěrkové lože.','Kolejnice jsou o kousek vyšší než štěrkové lože. Troleje hra kreslí jako samostatnou vrstvu a tady nejsou.',
  'Nosník stojí na nízkých patkách nad pískovým podložím.','Betonový žlab je v originálu plochý, proto je plochý i tady.'];
const ROADS=[[0,'prázdno'],[1,'konec'],[2,'konec'],[3,'zatáčka'],[4,'konec'],[5,'rovně'],[6,'zatáčka'],[7,'odbočka'],[8,'konec'],[9,'zatáčka'],[10,'rovně'],[11,'odbočka'],[12,'zatáčka'],[13,'odbočka'],[14,'odbočka'],[15,'křižovatka']];
const SIDES=['SZ','JZ','JV','SV']; // RoadBits 1, 2, 4, 8
// Offsets of _road_tile_sprites_1 from SPR_ROAD_Y.
export const roadOffset=bits=>[0,18,17,7,16,0,10,5,15,8,1,4,9,3,6,2][bits];
/** Catalog rows of all plain tracks and roads. */
export function trackTraces(){
  const out={};
  for(let type=0;type<4;type++)for(let bits=1;bits<64;bits++){
    const list=pieces(bits).map(d=>DIRS[d]).join(' + ');
    out[`rail-${type}-${bits}`]={category:2,fixedPreview:true,name:`${FAMILIES[type].name} · ${list}`,sources:trackSprites(type,bits),
      description:`${FAMILIES[type].name}, koleje: ${list}. Povrch je složený ze stejných spritů a ve stejném pořadí jako ve hře. ${HEIGHT[type]}`,
      frames:[{label:'Plochý povrch',...trackRecipe(type,bits)}],extraSprites:trackSprites(type,bits)};
  }
  for(const [bits,kind] of ROADS.slice(1)){
    const n=1332+roadOffset(bits),sprites=[n,n-19,n+19],ends=SIDES.filter((_,i)=>bits>>i&1).join(', ');
    out[`road-0-${bits}`]={category:2,fixedPreview:true,name:`Silnice · ${kind} · ${ends}`,sources:sprites.slice(0,1),extraSprites:sprites,
      nativeSprites:{[n]:'tráva',[n-19]:'chodníky',[n+19]:'sníh nebo poušť'},
      description:`Silnice (${kind}) s napojením na ${ends}. Vozovka je v originálu plochá kresba, proto je plochá i tady; má tři podoby okolí: trávu, městské chodníky a sníh nebo poušť.`,
      frames:sprites.map((s,i)=>({label:['Tráva','Chodníky','Sníh nebo poušť'][i],...flat([s])}))};
  }
  // Tram tracks: own bed on grass or snow, or rails in a street; posts and wires in front and behind.
  const TRAM=5986,BACK=[0,0x54,0x55,0x5B,0x54,0x54,0x5E,0x5A,0x55,0x5C,0x55,0x58,0x5D,0x57,0x59,0x56],FRONT=[0,0x38,0x39,0x40,0x38,0x38,0x43,0x3E,0x39,0x41,0x39,0x3C,0x42,0x3B,0x3D,0x3A];
  for(const [bits,kind] of ROADS.slice(1)){
    const o=roadOffset(bits),wires=[TRAM+BACK[bits],TRAM+FRONT[bits]],ends=SIDES.filter((_,i)=>bits>>i&1).join(', ');
    const component={layers:wires.map(n=>[n,0,0]),anchor:[0,0],uvDensity:6,samplePixelCells:true,holes:'ground',read:()=>({}),surfaceSwatches:{},surfaceFill:{},
      faceSwatch:q=>tramSwatches[q.part.split('-')[0]],parts:()=>Object.entries(tramWires(bits)).map(([name,faces])=>({kind:'mesh',name,faces}))};
    const grounds=[[3981,TRAM+27+o],[4550,TRAM+27+o],[1313+o,TRAM+4+o]],all=[...new Set([...grounds.flat(),...wires,6070])];
    out[`road-1-${bits}`]={category:2,fixedPreview:true,name:`Tramvajová trať · ${kind} · ${ends}`,sources:[...grounds[0],...wires],extraSprites:all,
      description:`Tramvajová trať (${kind}) s napojením na ${ends}. Šedé sloupy s rameny a černými táhly nesou na závěsech dva trolejové dráty ve stejné výšce, takže sousední políčka navazují. Koleje leží na vlastním pásu v trávě či na sněhu, nebo v městské ulici.`,
      frames:grounds.map((g,i)=>{const base=flat(g);return {label:['Vlastní pás v trávě','Vlastní pás ve sněhu nebo poušti','V ulici'][i],components:[...base.components,component],sources:[...new Set([...g,...wires,tramSwatches.post[0]])]};})};
  }
  return out;
}
export {flat,layered,pixel};
