// GPL-2.0-only. The four-colour toy castle and its staged native pieces.
const layout=[[0,0,138],[16,0,139],[0,16,140],[16,16,141]];
const stages=[2,0,1],labels=['Dvě krajní věže','Otevřené nádvoří','Hrad s vlajkami'];
const donor={139:[4699,4702,4705],140:[4700,4703,4706],141:[4701,4704,4707]};
const blue=[[13,0],[13,0],[11,23]],red=[[13,3],[13,3],[13,24]];
const castlePaint=[
  {},
  {green:[23,4],wall:[20,30],rim:[23,31]},
  {green:[23,25],yellow:[32,92],wall:[20,51],rim:[20,51],gate:[20,51],pole:[31,1],
    'red-flag':[37,0],'blue-flag':[37,46]},
];

function shopParts(active,stage,offsetX,offsetZ){
  const parts=[];
  function box(id,name,x0,y0,z0,x1,y1,z1){
    parts.push({kind:'box',name:`${id}-${name}`,x0:x0-offsetX,x1:x1-offsetX,z0:z0-offsetZ,z1:z1-offsetZ,y0,y1,bottom:true});
  }
  function tower(id,colour,x,z,h,flag){
    const side=2.86;
    box(id,colour==='green'||colour==='yellow'?`${colour}-tower`:'tower',x-side,0,z-side,x+side,h,z+side);
    for(let i=0;i<6;i++){
      const y=2.1+i*(h-5)/6,stagger=i%2?.94:-.94;
      for(const d of [-side,side]){
        box(id,colour||'stud',x+d-.31,y,z+stagger-1,x+d+.31,y+5.33,z+stagger+1);
        box(id,colour||'stud',x+stagger-1,y,z+d-.31,x+stagger+1,y+5.33,z+d+.31);
      }
    }
    for(const dx of [-1.47,1.47])for(const dz of [-1.47,1.47])
      box(id,colour||'stud',x+dx-.69,h,z+dz-.69,x+dx+.69,h+.69,z+dz+.69);
    if(stage===2){
      box(id,'pole',x-.15,h,z-.17,x+.15,h+22.9,z+.17);
      box(id,`${flag}-flag`,x+.16,h+15.2,z-.18,x+3.49,h+22.1,z+.18);
      box(id,`${flag}-flag`,x+3.49,h+14.2,z-.09,x+5.92,h+21.1,z+.28);
    }
  }
  if(active.has(139))tower(139,null,27.5,4.75,61,'own');
  if(active.has(140))tower(140,null,4.6,27.45,61,'own');
  if(stage===0||!active.has(141))return parts;
  tower(141,'green',4.6,4.75,64,'red');
  function wall(axis,at,start,end,gate=false){
    const shape=(name,a,b,c,d)=>{
      if(axis==='x')box(141,name,a,b,at-.75,c,d,at+.75);
      else box(141,name,at-.75,b,a,at+.75,d,c);
    };
    if(gate){
      shape('gate',start,0,8.35,29.3);
      shape('gate',17.15,0,end,29.3);
      shape('gate',8.35,14.4,17.15,29.3);
      for(const [a,b] of [[8.35,9.3],[16.18,17.15]])shape('gate',a,10.05,b,14.4);
      for(const [a,b] of [[9.3,10.52],[14.98,16.18]])shape('gate',a,12.65,b,14.4);
    }else shape('wall',start,0,end,29.3);
    for(let u=start+.32;u<end-.3;u+=4.13)
      shape('rim',u,29.3,Math.min(u+2.25,end),34.55);
  }
  wall('x',4.75,6.65,26.01);wall('z',4.6,6.8,25.9);
  if(stage===2){
    tower(141,'yellow',27.5,27.45,62,'blue');
    wall('x',27.45,6.65,26.01,true);wall('z',27.5,6.8,25.9);
  }
  return parts;
}

function frame(tiles,stage,x=0,z=0){
  const pool=tiles.some(([,,id])=>id===141);
  const active=new Set(tiles.map(([,,id])=>id));
  const sources=[2022,...(pool?[4701]:[]),...new Set(tiles.map(([,,id])=>donor[id]?.[stage]).filter(id=>id&&id!==4701))];
  return {label:labels[stage],sources,materialGround:tiles.map(([x,z,id])=>[x,z,id===141?4701:2022]),
    parts:()=>shopParts(active,stage,x,z),
    material:name=>{
      const [id,...rest]=name.split('-'),role=rest.join('-').replace(/^(green|yellow)-tower$/,'$1');
      const [x,y]=id==='141'?castlePaint[stage][role]:
        role==='pole'?(id==='139'?[13,1]:[17,1]):
        role==='own-flag'?(id==='139'?[18,0]:[21,0]):(id==='139'?blue:red)[stage];
      return {sprite:donor[id][stage],rect:[x,y,role==='pole'?1:2,2]};
    }};
}

const description='Hračkářství má modrou, červenou, zelenou a žlutou věž s výstupky stavebnice. V hotovém stavu tvoří hradbu skutečné cimbuří a průchozí vstup. První stav má dvě věže a prostřední přidává otevřené nádvoří. Materiály podle spritů 4699–4707 berou barvy přímo ze země hraček.';
export const TOY_SHOP_TRACES={
  'industry-30':{category:1,name:'Hračkářství',description,sourceClimate:3,fixedPreview:true,
    frames:stages.map(stage=>frame(layout,stage))},
};
for(const [x,z,id] of layout){
  TOY_SHOP_TRACES[`industry-tile-${id}`]={category:1,name:`Hračkářství · díl ${id}`,description,sourceClimate:3,
    fixedPreview:true,frames:(id===138?[0]:stages).map(stage=>frame([[0,0,id]],stage,x,z))};
}
