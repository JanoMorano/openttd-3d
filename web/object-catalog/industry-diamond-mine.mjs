// GPL-2.0-only. The nine native pieces of the Diamond Mine.
const layout=Array.from({length:9},(_,i)=>[16*(i%3),16*Math.floor(i/3),91+i]);
const overlayOnDirt=new Set([91,92,93,94,97]);
const stageSources=[2266,2275,2284];
const labels=['Odkrytá jáma','Rozestavěné zázemí','Hotový důl s dopravníkem'];

function grade(x,z){
  const edge=Math.min(x,z,48-x,48-z);
  const rim=Math.max(0,Math.min(11.25,(15-edge)*.89));
  const rocks=[[10,25,9,7],[20,12,8,7.5],[32,35,7,9],[39,13,6,6],[9,38,7,5.5]];
  return Math.max(rim,...rocks.map(([cx,cz,r,h])=>h*Math.max(0,1-Math.hypot(x-cx,z-cz)/r)));
}

function floorAt(x,z){
  // Use the same diagonals and four-unit grid as the exported terrain.
  const a=Math.floor(x/4)*4,b=Math.floor(z/4)*4,u=(x-a)/4,v=(z-b)/4;
  const first=grade(a+4,b),second=grade(a,b+4);
  return u+v<=1?(1-u-v)*grade(a,b)+u*first+v*second:
    (u+v-1)*grade(a+4,b+4)+(1-v)*first+(1-u)*second;
}

function terrainMask(x,y,{width,rgba}){
  const [r,g,b]=rgba.subarray((y*width+x)*4,(y*width+x)*4+3);
  return !(r>156&&Math.max(r,g,b)-Math.min(r,g,b)<19);
}

const start=[20.4,floorAt(20.4,7)+1.4,7],northJoint=[20.4,13.3,16];
const head=[20.4,23.5,23],eastJoint=[32,15.2,27],end=[43,floorAt(43,29.8)+2,29.8];
const corridor={92:[[start,northJoint]],95:[[northJoint,head],[head,eastJoint]],96:[[eastJoint,end]]};
function mineParts(tiles,stage,offsetX,offsetZ){
  const parts=[];
  const local=([x,y,z])=>[x-offsetX,y,z-offsetZ];
  const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({
    kind:'box',name,x0:x0-offsetX,y0,z0:z0-offsetZ,x1:x1-offsetX,y1,z1:z1-offsetZ,bottom:true,
  });
  const beam=(name,from,to,width)=>parts.push({kind:'brace',name,from:local(from),to:local(to),width});
  function fence(x,z,alongX){
    const points=Array.from({length:7},(_,i)=>{
      const t=1+2.35*i,px=x+(alongX?t:1),pz=z+(alongX?1:t),y=floorAt(px,pz);
      box('fence',px-.11,y,pz-.11,px+.11,y+2.1,pz+.11);
      return [px,y,pz];
    });
    for(let i=1;i<points.length;i++){
      for(const h of [.73,1.63]){
        const [ax,ay,az]=points[i-1],[bx,by,bz]=points[i];
        beam('fence',[ax,ay+h,az],[bx,by+h,bz],.09);
      }
    }
  }
  function building(id){
    const cottage=id===93;
    const [x0,z0,x1,z1,height]=cottage?[35.1,4.2,44.6,12.95,6.6]:[39.1,23.1,45.55,28.75,4.25];
    const base=floorAt((x0+x1)/2,(z0+z1)/2)-.7,top=base+height;
    const name=cottage?'hut-cottage':'hut-portal';
    for(const x of [x0,x1-.61])box(name,x,base,z0,x+.61,top,z1);
    box(name,x0+.61,base,z0,x1-.61,top,z0+.65);
    for(const [a,b] of [[x0+.61,(x0+x1)/2-1.08],[(x0+x1)/2+1.08,x1-.61]])
      box(name,a,base,z1-.65,b,top,z1);
    if(stage===2){
      box(name,x0+.61,top-1.08,z1-.65,x1-.61,top,z1);
      if(cottage)box('roof',x0-.24,top,z0-.24,x1+.24,top+.58,z1+.24);
    }
  }
  for(const [localX,localZ,id] of tiles){
    const x=localX+offsetX,z=localZ+offsetZ;
    if(x===0)fence(x,z,false);
    if(z===0&&id!==92)fence(x,z,true);
    if(stage>0&&(id===93||id===96))building(id);
    if(stage!==2||!corridor[id])continue;
    for(const [from,to] of corridor[id]){
      for(const dz of [-.54,.54]){
        const shift=([x,y,z])=>[x,y,z+dz];
        beam('belt',shift(from),shift(to),.25);
      }
      beam('belt-deck',from,to,.62);
    }
    if(id===95){
      for(const dx of [-1.6,1.6])for(const dz of [-1.45,1.45]){
        const x=head[0]+dx,z=head[2]+dz;
        beam('steel',[x,floorAt(x,z),z],[head[0]+dx*.5,head[1],head[2]+dz*.63],.28);
      }
      parts.push({kind:'loft',name:'drum',rings:[head[2]-.87,head[2]+.87].map(z=>
        Array.from({length:8},(_,i)=>{
          const a=i*Math.PI/4;
          return local([head[0]+1.12*Math.cos(a),head[1]+.5+1.12*Math.sin(a),z]);
        }))});
    }
  }
  return parts;
}

function paint(stage,name){
  switch(name){
    case 'fence':return {sprite:2266,rect:[21,7,1,1]};
    case 'hut-cottage':return stage===1?{sprite:2277,rect:[38,5,2,2]}:{sprite:2286,rect:[29,16,2,2]};
    case 'hut-portal':return stage===1?{sprite:2280,rect:[23,14,2,2]}:{sprite:2289,rect:[55,12,2,2]};
    case 'roof':return {sprite:2286,rect:[29,7,2,2]};
    case 'belt':return {sprite:2285,rect:[23,14,2,2]};
    case 'belt-deck':return {sprite:2289,rect:[34,4,2,2]};
    default:return {sprite:2288,rect:[40,5,2,2]};
  }
}

function frame(tiles,stage,x=0,z=0){
  const materialGround=tiles.map(([x,z,id])=>[x,z,stageSources[stage]+id-91]);
  const sources=new Set(materialGround.map(([,,id])=>id));
  if(stage>0&&tiles.some(([,,id])=>overlayOnDirt.has(id)))sources.add(2022);
  const parts=mineParts(tiles,stage,x,z);
  for(const {name} of parts)sources.add(paint(stage,name).sprite);
  return {label:labels[stage],sources:[...sources],materialGround,
    terrainHeight:(u,v)=>grade(u+x,v+z),terrainMask,parts:()=>parts,material:name=>paint(stage,name)};
}

const stages=[2,0,1];
const description='Devět nativních dílů diamantového dolu používá původní sprity 2266–2292 ve třech stavech. Jáma se skalními výstupy má společný výškový profil. Zábradlí, důlní zázemí a pás se skutečným bubnem mají prostorovou geometrii. Hloubka a skryté části jsou odvozené z předlohy.';
export const DIAMOND_MINE_TRACES={
  'industry-17':{category:1,name:'Diamantový důl',description,fixedPreview:true,frames:stages.map(stage=>frame(layout,stage))},
};
for(const [x,z,id] of layout){
  const frames=stages.map(stage=>frame([[0,0,id]],stage,x,z));
  DIAMOND_MINE_TRACES[`industry-tile-${id}`]={category:1,name:`Diamantový důl · díl ${id}`,description,fixedPreview:true,
    extraSprites:[...new Set(frames.flatMap(f=>f.sources))],frames};
}
