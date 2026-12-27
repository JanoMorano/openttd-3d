// GPL-2.0-only. The native 4-by-4 Gold Mine and its excavated terrain.
const layout=Array.from({length:16},(_,i)=>[16*(i%4),16*Math.floor(i/4),72+i]);
const overlayOnDirt=new Set([72,74,75]);
const stageSources=[2215,2231,2247];
const labels=['Odkrytá jáma','Střechy a podpěry','Kolejiště a těžní stroj'];

function grade(x,z){
  const edge=Math.min(x,z,64-x,64-z);
  return Math.max(0,Math.min(12,(20-edge)*.9));
}

function gradeAt(x,z){
  const a=Math.floor(x/4)*4,b=Math.floor(z/4)*4,u=(x-a)/4,v=(z-b)/4;
  const first=grade(a+4,b),second=grade(a,b+4);
  return u+v<=1?(1-u-v)*grade(a,b)+u*first+v*second:
    (u+v-1)*grade(a+4,b+4)+(1-v)*first+(1-u)*second;
}

function terrainMask(x,y,{width,rgba}){
  const [r,g,b]=rgba.subarray((y*width+x)*4,(y*width+x)*4+3);
  // Pale posts and rails belong to separate geometry. Preserve sandy rock.
  return !(r>156&&Math.max(r,g,b)-Math.min(r,g,b)<19);
}

function mineParts(tiles,stage,offsetX,offsetZ,drumAngle){
  const parts=[];
  const at=(x,z)=>gradeAt(x+offsetX,z+offsetZ);
  const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name,x0,y0,z0,x1,y1,z1,bottom:true});
  const beam=(name,from,to,width)=>parts.push({kind:'brace',name,from,to,width});
  function fence(x,z,side){
    for(let i=0;i<8;i++){
      const t=1.42+1.85*i,px=x+(side==='x'?1.25:t),pz=z+(side==='z'?1.25:t);
      const y=at(px,pz);
      box('fence',px-.11,y,pz-.11,px+.11,y+2.35,pz+.11);
    }
  }
  function road(from,to){
    const [x0,z0]=from,[x1,z1]=to,dx=x1-x0,dz=z1-z0;
    const length=Math.hypot(dx,dz),steps=Math.ceil(length/2.1);
    const point=(t,side)=>{
      const x=x0+t*dx-side*dz/length,z=z0+t*dz+side*dx/length;
      return [x,at(x,z)+.25,z];
    };
    for(let i=0;i<steps;i++){
      for(const side of [-.51,.51])beam('rail',point(i/steps,side),point((i+1)/steps,side),.085);
      beam('sleeper',point((i+.5)/steps,-.84),point((i+.5)/steps,.84),.105);
    }
  }
  function cabin(tile,x,z){
    const high=tile===78,small=tile===75;
    const [cx,cz,w,d,h]=high?[7.2,7.15,7.45,7.65,7.6]:small?[11.7,6.09,4,4.35,4.55]:[6.35,6.6,5.75,4.65,5.15];
    const x0=x+cx-w/2,x1=x+cx+w/2,z0=z+cz-d/2,z1=z+cz+d/2,base=at(x+cx,z+cz);
    if(stage===0){
      for(const edge of [x0,x1-.48])box(`${tile}-brick`,edge,base-.6,z0,edge+.48,base+h,z1);
      for(const edge of [z0,z1-.52])box(`${tile}-brick`,x0+.48,base-.6,edge,x1-.48,base+h,edge+.52);
    }else{
      box(`${tile}-brick`,x0,base-1,z0,x1,base+h,z1);
      parts.push({kind:'gable',name:`${tile}-roof`,axis:'z',m:(x0+x1)/2,
        x0:x0-.12,x1:x1+.12,z0:z0-.13,z1:z1+.13,eaves:base+h,ridge:base+h+1.73,bottom:true});
    }
    if(high)box(`${tile}-brick`,x0-.57,base-.45,z1-.9,x0+.67,base+11.85,z1+.38);
  }

  for(const [x,z,id] of tiles){
    const nativeX=x+offsetX,nativeZ=z+offsetZ;
    if(nativeX===0)fence(x,z,'x');
    if(nativeZ===0&&nativeX>=32)fence(x,z,'z');
    if([75,77,78,86,87].includes(id))cabin(id,x,z);
    if(stage!==2)continue;
    if(id===72||id===73)road([x,z+4.4],[x+16,z+4.4]);
    if(id===74){road([x,z+4.4],[x+8.8,z+4.4]);road([x+8.8,z+4.4],[x+13.3,z+16]);}
    if(id===78){road([x+13.3,z],[x+13.3,z+7.8]);road([x+13.3,z+7.8],[x+16,z+7.8]);}
    if(id===81||id===82||id===85||id===86){
      const start=z+8,landmark=z+(id===81||id===86?6.6:10.1);
      road([x,start],[x+2.25,start]);road([x+2.25,start],[x+8,landmark]);
      road([x+8,landmark],[x+13.75,start]);road([x+13.75,start],[x+16,start]);
    }
    if(id===79){
      const cx=x+6.3,cz=z+7.8,base=at(cx,cz);
      box('79-machine',cx-2.25,base-.25,cz-1.6,cx+2.25,base+.9,cz+1.6);
      for(const dx of [-1.62,1.62])for(const dz of [-1.1,1.1])
        beam('79-machine',[cx+dx,base+.6,cz+dz],[cx+dx*.42,base+17.6,cz+dz*.55],.35);
      box('79-machine',cx-1.43,base+16.9,cz-1.06,cx+1.43,base+19.2,cz+1.06);
      parts.push({kind:'loft',name:'79-drum',rings:[cz-1.2,cz+1.2].map(depth=>
        Array.from({length:8},(_,i)=>{
          const a=drumAngle+i*Math.PI/4;
          return [cx+1.42*Math.cos(a),base+20.1+2.2*Math.sin(a),depth];
        }))});
      for(const dz of [-.59,.59])beam('79-belt',[cx,base+17.62,cz+dz],[x+15.2,at(x+15.2,z+12.6)+1.4,z+12.6+dz],.26);
      road([x,cz],[cx-2,cz]);
    }
  }
  return parts;
}

const brick={75:[[42,15],[45,18],[42,15]],77:[[44,22],[44,19],[44,19]],
  78:[[12,12],[12,12],[12,16]],86:[[45,15],[38,23],[36,22]],87:[[15,12],[15,14],[13,11]]};
const roofs={75:[45,4],77:[32,20],78:[21,10],86:[43,20],87:[26,13]};
function paint(stage,name,liftSprite){
  if(name==='fence')return {sprite:2215,rect:[13,11,1,1]};
  if(name==='rail')return {sprite:2261,rect:[27,2,3,2]};
  if(name==='sleeper')return {sprite:2261,rect:[44,19,3,2]};
  if(name==='79-machine')return {sprite:2263,rect:[16,5,3,2]};
  if(name==='79-belt')return {sprite:2263,rect:[16,15,3,2]};
  if(name==='79-drum')return {sprite:liftSprite,rect:[9,7,3,2]};
  const [tile,role]=name.split('-'),sprite=stageSources[stage]+Number(tile)-72;
  const [x,y]=role==='brick'?brick[tile][stage]:roofs[tile];
  return {sprite,rect:[x,y,3,2]};
}

function frame(tiles,stage,offsetX=0,offsetZ=0,liftSprite=2263){
  const surface=tiles.map(([x,z,id])=>[x,z,stageSources[stage]+id-72]);
  const sources=new Set(surface.map(([,,id])=>id));
  if(stage>0&&tiles.some(([,,id])=>overlayOnDirt.has(id)))sources.add(2022);
  const parts=mineParts(tiles,stage,offsetX,offsetZ,(liftSprite-2263)*Math.PI/12);
  for(const {name} of parts)sources.add(paint(stage,name,liftSprite).sprite);
  return {label:labels[stage],sources:[...sources],materialGround:surface,
    terrainHeight:(x,z)=>grade(x+offsetX,z+offsetZ),terrainMask,parts:()=>parts,material:name=>paint(stage,name,liftSprite)};
}

const stages=[2,0,1];
const description='Zlatý důl má společnou jámu se spojitým terénem v půdorysu 4 × 4. Výška dna a svahů je odvozená z předlohy. Zábradlí, budovy, kolejnice a těžní stroj mají skutečnou prostorovou geometrii. Tři odlišné nativní stavy používají zdrojové sprity 2215–2263.';
export const GOLD_MINE_TRACES={
  'industry-15':{category:1,name:'Zlatý důl',description,fixedPreview:true,frames:stages.map(stage=>frame(layout,stage))},
};
for(const [x,z,id] of layout){
  const frames=stages.map(stage=>frame([[0,0,id]],stage,x,z));
  GOLD_MINE_TRACES[`industry-tile-${id}`]={category:1,name:`Zlatý důl · díl ${id}`,description,fixedPreview:true,
    extraSprites:[...new Set(frames.flatMap(f=>f.sources))],frames};
}
const [machineX,machineZ]=layout.find(([,,id])=>id===79);
const machineFrames=[2263,2264,2265].map((sprite,i)=>({
  ...frame([[0,0,79]],2,machineX,machineZ,sprite),label:`Těžní stroj · poloha ${i+1} · #${sprite}`,
}));
GOLD_MINE_TRACES['industry-tile-88']={category:1,name:'Zlatý důl · těžní stroj',fixedPreview:true,frames:machineFrames,
  extraSprites:[2261],description:'Tři nativní snímky těžního stroje. Otáčí se ocelový buben a ocelová podpěra s pásem stojí na stejném místě ve všech polohách.'};
