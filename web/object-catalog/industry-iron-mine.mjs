// GPL-2.0-only. The iron ore mine's grounded buildings and excavated terrain.
const layout=Array.from({length:16},(_,i)=>[16*(i%4),16*Math.floor(i/4),100+i]);
const labels=['Odkrytá jáma','Stěny a podpěry','Hotový železnorudný důl'];
const buildings=[
  {bounds:[32.8,34.2,42.6,46.6],height:8.35,roof:2.1},
  {bounds:[34.1,50.4,44.9,60.9],height:7.8,roof:3.3},
  {bounds:[51.05,29.3,61.35,53.35],height:8.4,roof:3.3},
];
const samples=[
  {fence:[2293,22,9],floor:[2299,28,12]},
  {fence:[2293,22,9],floor:[2299,28,12],wall:[2315,37,15],window:[2315,51,14],steel:[2318,37,5]},
  {fence:[2293,22,9],floor:[2299,28,12],wall:[2336,35,6],window:[2336,32,2],steel:[2338,37,3],roof:[2331,36,9]},
];

function grade(x,z){
  const edge=Math.min(x,z,64-x,64-z);
  const exit=Math.max(0,1-Math.abs(x-48)/9)*Math.max(0,(z-46)/18)*Math.min(1,edge/6);
  return Math.max(0,Math.min(10.5,(16-edge)*.91)*(1-.8*exit));
}

function terrainMask(x,y,{width,rgba}){
  const [r,g,b]=rgba.subarray((y*width+x)*4,(y*width+x)*4+3);
  const range=Math.max(r,g,b)-Math.min(r,g,b);
  return !(r>152&&range<12);
}

function mineParts(stage,offsetX,offsetZ,size){
  const parts=[];
  const endX=offsetX+size,endZ=offsetZ+size;
  const box=(name,x0,y0,z0,x1,y1,z1)=>{
    const x=Math.max(x0,offsetX),z=Math.max(z0,offsetZ);
    const right=Math.min(x1,endX),back=Math.min(z1,endZ);
    if(right>x&&back>z)parts.push({kind:'box',name,x0:x-offsetX,y0,z0:z-offsetZ,
      x1:right-offsetX,y1,z1:back-offsetZ,bottom:true});
  };
  for(let t=5.2;t<60;t+=1.38){
    for(const [x,z] of [[5.2,t],[t,5.2],[t,58.8],[58.8,t]]){
      if((x===58.8&&z>42.5)||(z===58.8&&x>40.5&&x<55.5))continue;
      const base=grade(x,z);
      box('fence',x-.09,base-.17,z-.09,x+.09,base+2.55,z+.09);
    }
  }
  if(!stage)return parts;
  for(const {bounds:[x0,z0,x1,z1],height,roof} of buildings){
    const platform=Math.max(...[x0,x1].flatMap(x=>[z0,z1].map(z=>grade(x,z))))+2.35;
    const top=platform+height+1.4;
    box('floor',x0-.12,platform-.58,z0-.12,x1+.12,platform,z1+.12);
    for(const x of [x0+.62,x1-.62])for(let z=z0+.78;z<z1-.38;z+=3.8){
      const y=grade(x,z)-.35;
      box('steel',x-.22,y,z-.22,x+.22,platform,z+.22);
    }
    if(stage===1){
      for(const x of [x0,x1-.52])box('wall',x,platform,z0,x+.52,top-.9,z1);
      for(const z of [z0,z1-.52])box('wall',x0+.52,platform,z,x1-.52,top-.9,z+.52);
    }else{
      box('wall',x0,platform,z0,x1,top,z1);
      const front=Math.max(offsetZ,z0-.29),back=Math.min(endZ,z1+.29);
      if(back>front&&x0-.23>=offsetX&&x1+.23<=endX){
        parts.push({kind:'gable',name:'roof',axis:'z',m:(x0+x1)/2-offsetX,
          x0:x0-.23-offsetX,x1:x1+.23-offsetX,z0:front-offsetZ,z1:back-offsetZ,
          eaves:top,ridge:top+roof,bottom:true});
      }
    }
    for(const y of [platform+1.35,platform+4.42]){
      for(const x of [x0,x1])for(let z=z0+1.23;z<z1-1.6;z+=2.95)
        box('window',x-.055,y,z,x+.055,y+1.34,z+1.17);
      for(const z of [z0,z1])for(let x=x0+1.18;x<x1-1.43;x+=3.05)
        box('window',x,y,z-.055,x+1.16,y+1.34,z+.055);
    }
  }
  return parts;
}

function frame(tiles,stage,x=0,z=0,size=64){
  const materialGround=tiles.map(([x,z,id])=>[x,z,2293+id-100]);
  const sources=new Set(tiles.map(([,,id])=>2293+16*stage+id-100));
  for(const [,,id] of materialGround)sources.add(id);
  const parts=mineParts(stage,x,z,size);
  for(const {name} of parts)sources.add(samples[stage][name][0]);
  return {label:labels[stage],sources:[...sources],materialGround,
    terrainHeight:(u,v)=>grade(u+x,v+z),terrainMask,parts:()=>parts,
    material:name=>{
      const [sprite,x,y]=samples[stage][name];
      const [width,height]=name==='roof'?[8,5]:name==='fence'?[1,1]:[2,2];
      return {sprite,rect:[x,y,width,height]};
    }};
}

const stages=[2,0,1];
const description='Železnorudný důl má 16 nativních dílů. Podklad otevřené jámy používá sprity 2293–2308, aby se při otáčení nezobrazily stěny a střechy podruhé na zemi. Z budov na předloze 2309–2340 vznikly samostatné objemy na podpěrách s tmavými okny a sedlovými střechami. Výška jámy i odvrácené strany budov jsou odvozené z předlohy.';
export const IRON_MINE_TRACES={
  'industry-18':{category:1,name:'Železnorudný důl',description,fixedPreview:true,frames:stages.map(stage=>frame(layout,stage))},
};
for(const [x,z,id] of layout){
  const frames=stages.map(stage=>frame([[0,0,id]],stage,x,z,16));
  IRON_MINE_TRACES[`industry-tile-${id}`]={category:1,name:`Železnorudný důl · díl ${id}`,description,fixedPreview:true,
    extraSprites:[...new Set(frames.flatMap(f=>f.sources))],frames};
}
