// GPL-2.0-only. Toyland extraction machinery and selected native operating stages.
const toffeeLayout=[[0,0,164],[0,16,165],[0,32,166]];
const sugarLayout=Array.from({length:8},(_,i)=>[16*(i%2),16*Math.floor(i/2),167+i]);
const toffeeSteps=[[0,0],[4,2],[8,10],[12,3]];
const sugarSteps=[
  {step:0,x:8,sieve:4779},
  {step:10,x:4,sieve:4775,cloud:4787},
  {step:26,x:4,sieve:4776,cloud:4785,pile:4781},
  {step:52,x:8,sieve:4778,cloud:4787,pile:4783},
  {step:84,x:8,sieve:4779,pile:4783},
];
const sourceGround={167:4768,168:4769,169:4770,170:4771};
const fixtures={172:4772,173:4774,174:4773};

function primitives(parts,offsetX,offsetZ){
  const point=([x,y,z])=>[x-offsetX,y,z-offsetZ];
  return {
    box:(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name,x0:x0-offsetX,x1:x1-offsetX,
      z0:z0-offsetZ,z1:z1-offsetZ,y0,y1,bottom:true}),
    bar:(name,from,to,width)=>parts.push({kind:'brace',name,from:point(from),to:point(to),width}),
    circle:(name,x,z,profile,count=10)=>parts.push({kind:'loft',name,rings:profile.map(([y,r])=>
      Array.from({length:count},(_,i)=>{
        const a=i/count*2*Math.PI;
        return point([x+r*Math.cos(a),y,z+r*Math.sin(a)]);
      }))}),
    drum:(name,x,y,profile)=>parts.push({kind:'loft',name,rings:profile.map(([z,r])=>
      Array.from({length:14},(_,i)=>{
        const a=i/14*2*Math.PI;
        return point([x+r*Math.cos(a),y+1.6*r*Math.sin(a),z]);
      }))}),
  };
}

function toffeeFrame(tiles,offsetX,offsetZ,[step,travel]){
  const active=new Set(tiles.map(([,,id])=>id)),parts=[];
  const {box,bar,circle,drum}=primitives(parts,offsetX,offsetZ);
  if(active.has(164)){
    box('164-base',3.3,0,2.1,13.2,1.56,14.61);
    box('164-base',4,1.56,2.45,12.88,10.45,3.8);
    box('164-base',4,1.56,13.12,12.88,10.45,14.16);
    drum('164-shell',8.4,10.5,[[3.41,1.58],[4.36,3.43],[6.79,4],[7.3,4]]);
    drum('164-red',8.4,10.5,[[7.3,4],[10.23,4]]);
    drum('164-shell',8.4,10.5,[[10.23,4],[11.28,3.89],[13.2,2.6],[13.78,1.46]]);
  }
  if(active.has(165)){
    box('165-column',7.94,0,20.36,8.94,31.7,21.6);
    const tip=[7.76-.12*travel,9.82-.43*travel,28.28+.34*travel];
    bar('165-arm',[8.29,30.77,20.96],tip,.33);
    bar('165-arm',[8.65,28.51,20.98],[tip[0]+.56,tip[1],tip[2]-.06],.24);
    box('165-joint',7.86,29.3,20.11,9.09,33.48,22.17);
    box('165-shovel',tip[0]-.52,tip[1]-.64,tip[2]-.58,tip[0]+.59,tip[1]+.3,tip[2]+.83);
    circle('165-stone',6.9,29.49,[[0,1.52],[.96,1.68],[2.12,.54]],8);
  }
  if(active.has(166))for(const [x,z,r,h] of [[6.5,39.6,1.55,3.1],[9.56,40.5,1.42,2.58],[7.86,42.85,1.22,2.08]]){
    circle('166-toffee',x,z,[[0,r],[.74,r*1.16],[h,.46*r]],7);
  }
  const sources=[3981,...tiles.map(([,,id])=>4763+id-164),...(active.has(165)?[4766,4767]:[])];
  const samples={
    '164-base':[4763,7,7],'164-shell':[4763,31,5],'164-red':[4763,21,0],
    '165-column':[4764,45,19],'165-joint':[4764,41,6],'165-arm':[4767,20,1],
    '165-shovel':[4767,1,21],'165-stone':[4766,2,42],'166-toffee':[4765,13,11],
  };
  return {label:step?`Rypadlo · krok ${step}`:'Karamelolom v klidu',sources,nativeStep:step,
    materialGround:tiles.map(([x,z])=>[x,z,3981]),parts:()=>parts,
    material:name=>{const [sprite,x,y]=samples[name];return {sprite,rect:[x,y,1,1]};}};
}

function sugarFrame(tiles,offsetX,offsetZ,pose){
  const active=new Set(tiles.map(([,,id])=>id)),parts=[];
  const {box,bar,circle}=primitives(parts,offsetX,offsetZ);
  const powder={167:[[7.23,7.28,5.1,4.4]],168:[[19.67,9.22,3.15,3.15]],169:[[10.7,19.5,3.8,2.53]],
    170:[[24.7,19.8,4.7,5.25],[20.26,23.5,2.25,2.6]]};
  for(const [,,id] of tiles)for(const [x,z,r,h] of powder[id]??[]){
    circle(`${id}-sugar`,x,z,[[.07,r],[h*.46,.74*r],[h*.87,.46*r],[h,.17*r]],9);
  }
  function pole(id,x,z,h){
    circle(`${id}-foot`,x,z,[[0,1.6],[.51,1.48],[3.3,.55]]);
    circle(`${id}-support`,x,z,[[3.3,.35],[h-7.5,.36],[h-6.42,.54]]);
    circle(`${id}-foot`,x,z,[[h-6.42,.54],[h,.62],[h+.83,.44]]);
  }
  if(pose){
    if(active.has(172))pole(172,23.55,40.55,68.3);
    if(active.has(173))pole(173,8.16,53.35,68.3);
    if(active.has(174)){
      const z=45.08+(pose.x-4)*.69,x=17.6-(pose.x-4)*.52;
      bar('174-guide',[23.55,61.1,40.55],[8.16,61.1,53.35],.24);
      bar('174-guide',[24.02,62.15,41.08],[8.55,62.15,53.9],.19);
      circle('174-sieve',x,z,[[60.73,3.36],[61.5,4.18],[63.2,4.43],[64.37,4.12],[64.37,3.73],[63.14,3.68]],16);
      if(pose.pile){
        const r=pose.pile===4781?2.54:4.45;
        circle('174-pile',15.17,43.56,[[0,r],[1.77,.82*r],[4.38,.26*r],[4.87,.13*r]]);
      }
      if(pose.cloud)for(let i=0;i<18;i++){
        const y=55-i*1.58,a=i*2.39,u=x+(.32+.057*i)*Math.cos(a),v=z+(.39+.059*i)*Math.sin(a);
        box('174-cloud',u-.13,y-.16,v-.13,u+.13,y+.16,v+.13);
      }
    }
  }
  const materialGround=tiles.map(([x,z,id])=>[x,z,sourceGround[id]??3981]);
  const sources=[...new Set([...materialGround.map(t=>t[2]),
    ...parts.map(({name})=>recipe(name)[0]),...(pose&&active.has(174)?[4773]:[])])];
  function recipe(name){
    const [tile,part]=name.split('-'),id=Number(tile);
    if(part==='sugar')return [sourceGround[id],...{167:[38,7],168:[0,12],169:[30,4],170:[11,0]}[id]];
    if(part==='support')return [fixtures[id],...id===172?[0,10]:[6,10]];
    if(part==='foot')return [fixtures[id],...id===172?[2,1]:[8,1]];
    if(part==='guide')return [4773,0,21];
    if(part==='sieve')return [pose.sieve,10,1];
    if(part==='cloud')return [pose.cloud,6,0];
    return [pose.pile,...pose.pile===4781?[7,0]:[17,0]];
  }
  return {label:pose?`Síto v provozu · krok ${pose.step}`:'Podklad bez zařízení',nativeStep:pose?.step,
    sources,materialGround,parts:()=>parts,material:name=>{const [sprite,x,y]=recipe(name);return {sprite,rect:[x,y,1,1]};},
    terrainMask:(x,y,{id,width,rgba})=>{
      if(id===3981)return true;
      const [r,g,b]=rgba.subarray((y*width+x)*4,(y*width+x)*4+3);
      return b>r+14&&g>r+8;
    }};
}

const toffee='Tři nativní díly karamelolomu tvoří válec, nosník rypadla a hromadu karamelu. Čtyři vybrané kroky původní tabulky posouvají konec ramene. V materiálech jsou původní sprity 4763–4767.';
const sugar='Osm nativních dílů cukerného dolu. Bílý cukr je prostorově nad modrým podkladem. Na dvou pevných sloupech jsou vodítka a pohyblivé síto. Pět vybraných kroků původního cyklu mění polohu síta, prach a hromadu podle spritů 4775–4787.';
const poses=[sugarSteps[0],null,...sugarSteps.slice(1)];
export const SWEET_MINE_TRACES={
  'industry-35':{category:1,name:'Karamelolom',description:toffee,sourceClimate:3,extraSprites:[4766,4767],
    fixedPreview:true,frames:toffeeSteps.map(pose=>toffeeFrame(toffeeLayout,0,0,pose))},
  'industry-36':{category:1,name:'Cukerný důl',description:sugar,sourceClimate:3,
    extraSprites:[4775,4776,4778,4779,4781,4783,4785,4787],fixedPreview:true,frames:poses.map(pose=>sugarFrame(sugarLayout,0,0,pose))},
};
for(const [x,z,id] of toffeeLayout){
  SWEET_MINE_TRACES[`industry-tile-${id}`]={category:1,name:`Karamelolom · díl ${id}`,description:toffee,
    sourceClimate:3,extraSprites:id===165?[4766,4767]:[],fixedPreview:true,
    frames:(id===165?toffeeSteps:[toffeeSteps[0]]).map(pose=>toffeeFrame([[0,0,id]],x,z,pose))};
}
for(const [x,z,id] of sugarLayout){
  const frames=(id===174?poses:id===172||id===173?poses.slice(0,2):[null]).map(pose=>sugarFrame([[0,0,id]],x,z,pose));
  SWEET_MINE_TRACES[`industry-tile-${id}`]={category:1,name:`Cukerný důl · díl ${id}`,description:sugar,
    sourceClimate:3,extraSprites:[...new Set(frames.flatMap(f=>f.sources))],fixedPreview:true,frames};
}
