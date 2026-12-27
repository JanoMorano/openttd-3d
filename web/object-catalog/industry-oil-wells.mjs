// GPL-2.0-only. Catalog oil wells, in native layout and animation order.
const layouts=[[[0,0],[1,0],[2,0],[0,1],[0,2]],[[0,0],[1,0],[1,1],[2,2],[2,3]]];
const poses=[
  [2174,-.26,[10,8],[2,3]],
  [2175,-.12,[16,8],[2,4]],
  [2176,.01,[14,3],[2,7]],
  [2177,.23,[13,5],[2,11]],
  [2178,.49,[15,3],[2,14]],
  [2179,.79,[13,8],[2,23]],
];
const cycle=[0,1,2,3,4,5,5,4,3,2,1,0];
const ink=(sprite,...rect)=>({sprite,rect});

function pump(tileX,tileZ,angle){
  const point=([x,y,z])=>[tileX+x,y,tileZ+z];
  const box=(name,x0,y0,z0,x1,y1,z1)=>({kind:'box',name,x0:tileX+x0,y0,z0:tileZ+z0,
    x1:tileX+x1,y1,z1:tileZ+z1,bottom:true});
  const beam=(name,from,to,width)=>({kind:'brace',name,from:point(from),to:point(to),width});
  const [x,y,z]=[8.3,33.2,8.35];
  const c=Math.cos(angle),s=Math.sin(angle);
  const rocker=(u,h,depth=0)=>[x+u*c-h*s,y+2*(u*s+h*c),z+depth];
  const parts=[
    box('base',2,0,5.25,14.4,1.15,6.45),
    box('base',2,0,10.05,14.4,1.15,11.25),
    box('base',4.2,.35,5.25,5.1,1.45,11.25),
    box('base',12.15,.35,5.25,13.05,1.45,11.25),
    box('motor',9.65,1.15,6.05,14.15,10.2,10.85),
    box('motor-top',10.05,10.2,6.45,13.7,11.45,10.42),
    box('pivot',7.72,31.8,6.5,8.88,34.65,10.2),
    box('wellhead',2.24,0,7.56,3.8,4.0,9.13),
  ];
  for(const z of [6.45,10.25])parts.push(
    beam('support',[5.3,1.2,z],[8.3,32.85,z],.43),
    beam('support',[12.35,1.2,z],[8.3,32.85,z],.43),
    beam('support',[6.5,12.6,z],[10.95,12.6,z],.32),
  );
  const outline=[[-6.9,1.55],[-7.46,.65],[-7.41,-.5],[-6.94,-1.75],[-5.85,-2.16],[-5.2,-1.46],[-5.24,.98]];
  parts.push({kind:'loft',name:'horsehead',rings:[-.8,.8].map(depth=>
    outline.map(([u,h])=>point(rocker(u,h,depth))))});
  for(const depth of [-.57,.57])parts.push(
    beam('rocker',rocker(-5.95,0,depth),rocker(5.33,0,depth),.39),
    beam('linkage',rocker(5.17,-.2,depth),[12.55,9.05,z+depth],.19),
  );
  parts.push(beam('rod',[3.02,4,z],[3.02,16,z],.125),beam('rod',[3.02,16,z],rocker(-6.87,-1.75),.11));
  return parts;
}

function paint([id,,[beamX,beamY],[headX,headY]]){
  return (name,[,up])=>{
    if(name==='horsehead')return up>.45?ink(id,headX+1,headY,3,2):ink(id,headX,headY,3,4);
    if(name==='rocker')return ink(id,beamX,beamY,3,2);
    if(name==='rod'||name==='linkage')return ink(2174,3,21,1,4);
    if(name==='motor'||name==='motor-top')return ink(2174,24,24,5,4);
    if(name==='wellhead'||name==='pivot')return ink(2174,16,24,3,4);
    return ink(2174,10,8,3,2);
  };
}

// Catalog x/z correspond to the native map y/x axes.
const ground=(layout,sprite)=>layout.map(([x,y])=>[y*16,x*16,sprite]);
const moving=(layout,pose,label)=>({label:`${label} · #${pose[0]}`,
  sources:[...new Set([2173,2174,pose[0]])],materialGround:ground(layout,2173),
  parts:()=>layout.flatMap(([x,y])=>pump(y*16,x*16,pose[1])),material:paint(pose)});
const construction=(layout,label)=>({label:`${label} · #2022`,sources:[2022],
  materialGround:ground(layout,2022),parts:()=>[],material:()=>ink(2022,0,0,1,1)});

export const OIL_WELLS_TRACE={
  category:1,name:'Ropné vrty',fixedPreview:true,sourceSprites:[2022,2173,...poses.map(([id])=>id)],
  description:'Dvě nativní sestavy po pěti vrtech. Každá nabízí stavební podklad, klidový stav a 12 kroků čerpání. Pohybuje se rameno, oblouková hlava a jejich táhla. Nosná konstrukce a motor zůstávají na místě. Zakryté plochy jsou prostorovým odhadem s materiály ze zdrojových snímků.',
  frames:layouts.flatMap((layout,i)=>{
    const label=`Sestava ${i===0?'A':'B'}`;
    return [moving(layout,poses[0],`${label} · Klid`),construction(layout,`${label} · Příprava půdy`),
      ...cycle.map((pose,frame)=>moving(layout,poses[pose],`${label} · Čerpání ${frame+1}/12`))];
  }),
};

const tile=[[0,0]];
export const OIL_WELL_TILES=Object.fromEntries([29,30,31,32].map((id,i)=>{
  const start=(i-1)*4;
  const frames=i===0?[moving(tile,poses[0],'Klid'),construction(tile,'Příprava půdy')]:
    cycle.slice(start,start+4).map((pose,step)=>moving(tile,poses[pose],`Čerpání ${start+step+1}/12`));
  return [`industry-tile-${id}`,{category:1,name:`Ropný vrt · díl ${id}`,fixedPreview:true,extraSprites:[2174],frames,
    description:'Samostatná dlaždice vrtu s původním podkladem. Pevné součásti používají odstíny ze spritu 2174 a pohyblivé odpovídající snímek. Tvar odvrácených částí je prostorový odhad.'}];
}));
