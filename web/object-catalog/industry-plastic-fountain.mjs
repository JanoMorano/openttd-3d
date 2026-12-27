// GPL-2.0-only. Toyland plastic fountains with exact source pixels on spatial spray.
const nozzles=[[2.45,2.45],[13.62,2.45],[2.45,13.62],[13.62,13.62]];
const layouts=[[[0,0],[16,0],[32,0]],[[0,0],[0,16],[0,32]]];
const cap=16.48;
const partsFor=(tiles,active,load)=>{
  const parts=[];
  for(const [x,z,phase] of tiles){
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name,x0:x+x0,x1:x+x1,
      z0:z+z0,z1:z+z1,y0,y1,bottom:true});
    const round=(role,x0,z0,profile)=>parts.push({kind:'loft',name:`${phase}-${role}`,
      rings:profile.map(([y,r])=>Array.from({length:8},(_,i)=>{
        const a=i/8*2*Math.PI;
        return [x+x0+r*Math.cos(a),y,z+z0+r*Math.sin(a)];
      }))});
    box(`${phase}-frame`,0,-1.7,0,16,-.075,16);
    round('centre',8,8,[[0,1.51],[1.41,1.84],[2.72,1.75]]);
    for(const [u,v] of nozzles){
      round('pipe',u,v,[[0,.61],[2.27,.59],[15.65,.42]]);
      round('nozzle',u,v,[[15.58,.44],[cap,.48]]);
    }
    if(!active)continue;
    const sprite=load(4729+phase),[left,top]=sprite.meta.offset;
    for(let sy=0;sy<sprite.height;sy++)for(let sx=0;sx<sprite.width;sx++){
      if(sprite.rgba[(sy*sprite.width+sx)*4+3]!==255)continue;
      const screenX=sx+left+.5,screenY=sy+top+.5;
      const distance=([u,v])=>((screenX-2*(u-v))/5.8)**2+((screenY-u-v+cap+5)/10.5)**2;
      const [u,v]=nozzles.reduce((near,point)=>distance(point)<distance(near)?point:near);
      const spread=(screenX-2*(u-v))/4,skew=(Math.abs(spread)*.16+.1)*Math.sin(sx*3.1+sy*1.6);
      const px=u+spread+skew,pz=v-spread+skew,py=px+pz-screenY;
      box(`spray-${phase}-${sx}-${sy}`,px-.16,py-.38,pz-.16,px+.16,py+.38,pz+.16);
    }
  }
  return parts;
};

const groundMask=(x,y,{width,rgba})=>{
  const [r,g,b]=rgba.subarray((y*width+x)*4,(y*width+x)*4+3);
  return r>g+18&&r>b+28;
};
const pipes=[[62,23],[30,2],[33,2],[62,23],[33,2],[30,2],[62,23],[62,23]];
function frame(tiles,active,label){
  return {label,sources:[...new Set(tiles.flatMap(([,,phase])=>active?[4721+phase,4729+phase]:[4721+phase]))],
    materialGround:tiles.map(([x,z,phase])=>[x,z,4721+phase]),terrainMask:groundMask,
    parts:load=>partsFor(tiles,active,load),
    material:name=>{
      if(name.startsWith('spray-')){
        const [,phase,x,y]=name.split('-').map(Number);
        return {sprite:4729+phase,rect:[x,y,1,1]};
      }
      const [phase,role]=name.split('-');
      const [x,y]={frame:[62,23],centre:[30,22],pipe:pipes[phase],nozzle:[31,0]}[role];
      return {sprite:4721+Number(phase),rect:[x,y,1,1]};
    }};
}

function fountainFrames(layout,i){
  const tiles=step=>layout.map(([x,z],j)=>[x,z,(3*j+step)%8]);
  const phase=step=>frame(tiles(step),true,`Sestava ${i+1} · fáze ${step+1}`);
  return [phase(0),frame(tiles(0),false,`Sestava ${i+1} · podklad bez výtrysku`),
    ...Array.from({length:7},(_,step)=>phase(step+1))];
}

const description='Dvě nativní sestavy po třech dlaždicích. Čtyři trysky a modrý rám mají prostorový tvar. Osm fází přepíná základ 4721–4728 a výtrysk 4729–4736. Každý viditelný pixel výtrysku dostal vlastní objem a výšku. Hloubka jednotlivých kapek byla odvozena podle pozice nejbližší trysky.';
export const PLASTIC_FOUNTAIN_TRACES={
  'industry-32':{category:1,name:'Plastové fontány',description,sourceClimate:3,fixedPreview:true,
    extraSprites:Array.from({length:16},(_,i)=>4721+i),frames:layouts.flatMap(fountainFrames)},
};
for(let phase=0;phase<8;phase++){
  const id=148+phase,tiles=[[0,0,phase]];
  PLASTIC_FOUNTAIN_TRACES[`industry-tile-${id}`]={category:1,name:`Plastová fontána · díl ${id}`,description,
    sourceClimate:3,fixedPreview:true,frames:[frame(tiles,true,`Fáze ${phase+1}`),frame(tiles,false,'Podklad bez výtrysku')]};
}
