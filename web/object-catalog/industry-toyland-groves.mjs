// GPL-2.0-only. Toyland batteries and cola wells reconstructed from native tiles.
const fourByFive=Array.from({length:20},(_,i)=>[16*(i%4),16*Math.floor(i/4)]);
const wellLayouts=[
  [[0,0],[1,0],[2,0],[0,1],[1,1],[2,1],[1,2],[2,2]],
  [[1,0],[2,0],[3,0],[0,1],[1,1],[2,1],[1,2]],
].map(tiles=>tiles.map(([x,z])=>[16*x,16*z]));
const terminals=[[[33,1],[36,6]],[[34,1],[36,5]],[[33,1],[35,5]],[[33,1],[34,6]]];
const heights=[3.15,5.25,8.65,13.3];
const batteryLabels=['První růst','Nízké baterie','Dorůstání','Zralé baterie','Po sklizni'];
const wellLabels=['Prázdná prohlubeň','Zakládání potrubí','Hotová studna'];

function drum(name,x,z,profile,count=12){
  return {kind:'loft',name,rings:profile.map(([y,r])=>Array.from({length:count},(_,i)=>{
    const a=2*Math.PI*i/count;
    return [x+r*Math.cos(a),y,z+r*Math.sin(a)];
  }))};
}

function batteryFrame(tiles,stage){
  const parts=[];
  if(stage!==4)for(const [x,z] of tiles)for(const [u,v] of [[4,4],[12,4],[4,12],[12,12]]){
    const h=heights[stage],cx=x+u,cz=z+v;
    parts.push(drum('cell',cx,cz,[[0,1.98],[.44,2.25],[h-.52,2.25],[h,2.18]],10));
    parts.push(drum('cap',cx,cz,[[h,2.18],[h+.62,2.05]],10));
    parts.push(drum('contact',cx,cz,[[h+.62,.75],[h+1.23,.7]],8));
  }
  const source=4686+stage;
  return {label:batteryLabels[stage],sources:stage===4?[2077,4690]:[2077,4690,source],
    materialGround:tiles.map(([x,z])=>[x,z,4690]),parts:()=>parts,
    material:name=>({sprite:source,rect:[...terminals[stage][name==='cell'?1:0],2,2]})};
}

const soil=[[10,17],[10,24],[10,24]];
const liner=[[39,16],[39,23],[39,23]];
const pool=[[33,9],[33,16],[27,14]];
function colaFrame(tiles,stage,prefix=''){
  const parts=[];
  for(const [x,z] of tiles){
    parts.push({kind:'box',name:'grass',x0:x+.02,y0:0,z0:z+.02,x1:x+15.98,y1:.06,z1:z+15.98});
    const profile=[[.07,6.6],[1.2,6.75],[3.3,6.1],[4.9,5.5],[4.1,4.53],[.68,3.69]];
    const angles=Array.from({length:16},(_,i)=>2*Math.PI*i/16);
    parts.push({kind:'loft',name:'rim',rings:profile.map(([y,r],i)=>angles.map(a=>{
      const shape=1+.1*Math.cos(4*a)+.035*Math.cos(3*a);
      return [x+8+r*.95*shape*Math.cos(a),y+(i===3?.85*Math.cos(4*a):0),z+8+r*shape*Math.sin(a)];
    }))});
    const level=stage===2?2.54:.7;
    parts.push(drum('pool',x+8,z+8,[[level,stage===2?4.05:3.64],[level+.07,stage===2?4.05:3.64]],16));
    if(stage===0)continue;
    const arch=Array.from({length:9},(_,i)=>{
      const a=i/8*Math.PI;
      return [x+12.6,z+8+3.1*Math.cos(a),12.2+3.08*Math.sin(a)];
    }).map(([x,z,y])=>[x,y,z]);
    const points=[[x+12.6,2.6,z+11.1],[x+12.6,5.8,z+11.1],[x+12.6,9,z+11.1],...arch,
      [x+12.6,9,z+4.9],[x+12.6,5.8,z+4.9],[x+12.6,1.14,z+4.9]];
    for(let i=1;i<points.length;i++)
      parts.push({kind:'brace',name:i%2?'pipe-red':'pipe-white',from:points[i-1],to:points[i],width:.26});
  }
  const sprite=4691+stage;
  const paint={grass:soil[stage],rim:liner[stage],pool:pool[stage],'pipe-red':[49,0],'pipe-white':[50,0]};
  return {label:prefix+wellLabels[stage],sources:[2077,sprite],materialGround:tiles.map(([x,z])=>[x,z,2077]),
    parts:()=>parts,material:name=>({sprite,rect:[...paint[name],name.startsWith('pipe')?1:2,name.startsWith('pipe')?1:2]})};
}

const farm='Farma na baterie má nativních 20 polí. Každé má čtyři samostatné válcové články s kovovými kontakty. Fialový podklad 4690 je čistá dlaždice po sklizni. Čtyři výšky a barvy odpovídají vývoji ve spritech 4686–4689.';
const well='Kolové studny mají dva půdorysy s osmi a šesti dlaždicemi. Každá prohlubeň má žlutý okraj, dutinu a po dokončení tmavou hladinu. Pruhovaná trubka je skutečný prostorový oblouk. Barvy dávají sprity 4691–4693.';
const batteryStages=[3,0,1,2],wellStages=[2,0,1];
export const TOYLAND_GROVE_TRACES={
  'industry-28':{category:1,name:'Farma na baterie',description:farm,sourceClimate:3,extraSprites:[4690],
    fixedPreview:true,frames:batteryStages.map(stage=>batteryFrame(fourByFive,stage))},
  'industry-tile-135':{category:1,name:'Baterie · díl 135',description:farm,sourceClimate:3,extraSprites:[4690],
    fixedPreview:true,frames:batteryStages.map(stage=>batteryFrame([[0,0]],stage))},
  'industry-tile-136':{category:1,name:'Baterie po sklizni · díl 136',description:farm,sourceClimate:3,
    frames:[batteryFrame([[0,0]],4)]},
  'industry-29':{category:1,name:'Kolové studny',description:well,sourceClimate:3,fixedPreview:true,
    frames:wellLayouts.flatMap((tiles,i)=>wellStages.map(stage=>colaFrame(tiles,stage,`Sestava ${i+1} · `)))},
  'industry-tile-137':{category:1,name:'Kolová studna · díl 137',description:well,sourceClimate:3,fixedPreview:true,
    frames:wellStages.map(stage=>colaFrame([[0,0]],stage))},
};
