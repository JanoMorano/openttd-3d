// GPL-2.0-only. Classic steel mill, with its native foundations and furnace blocks.
const layouts=[
  [[1,2,52],[2,2,53],[1,3,54],[2,3,55],[0,0,56],[0,1,57],[1,0,56],[1,1,57],[2,0,56],[2,1,57],[0,2,56],[0,3,57]],
  [[0,0,52],[1,0,53],[0,1,54],[1,1,55],[0,2,52],[1,2,53],[0,3,54],[1,3,55],
    [2,0,56],[2,1,57],[2,2,56],[2,3,57],[3,1,56],[3,2,57]],
].map(tiles=>tiles.map(([x,z,id])=>[16*x,16*z,id]));
const stages=[2,0,1],labels=['Základy','Otevřená stavba','Hotovo'];
const native={
  52:[[2022,2140],[2129,2130],[2118,2119]],53:[[2022,2141],[2131,2132],[2120,2121]],
  54:[[2022,2142],[2133,2134],[2122,2123]],55:[[2022,2143],[2135,0],[2124,0]],
  56:[[2022,2144],[2136,2137],[2125,2126]],57:[[2022,2145],[2138,2139],[2127,2128]],
};
const samples={
  52:[{brick:[34,5]},{brick:[15,12]},{brick:[29,1],roof:[30,2],ridge:[29,1],band:[0,19],door:[31,2]}],
  53:[{brick:[49,12]},{brick:[8,2]},{brick:[32,1],roof:[32,5],ridge:[32,1],door:[34,7]}],
  54:[{brick:[32,6]},{brick:[42,0]},{brick:[28,4],roof:[41,23],ridge:[28,4],band:[28,8],door:[20,28]}],
  55:[{brick:[13,9]},{brick:[14,8]},{track:[16,9],base:[29,4]}],
  56:[{brick:[19,6]},{brick:[32,0]},
    {brick:[33,1],roof:[41,6],ridge:[33,1],grate:[42,7],fire:[18,50],band:[56,44]}],
  57:[{brick:[30,5]},{brick:[30,1]},{brick:[24,3],roof:[27,28],ridge:[24,3],band:[24,8],door:[31,34]}],
};

function steelParts(tiles,stage){
  const parts=[];
  for(const [x,z,id] of tiles){
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
      x0:x+x0,x1:x+x1,z0:z+z0,z1:z+z1,y0,y1,bottom:true});
    const beam=(name,[u,y,v],[a,b,c],width)=>parts.push({kind:'brace',
      name:`${id}-${name}`,from:[x+u,y,z+v],to:[x+a,b,z+c],width});
    const round=(name,u,v,profile)=>parts.push({kind:'loft',name:`${id}-${name}`,
      rings:profile.map(([h,r])=>Array.from({length:10},(_,i)=>{
        const a=i/10*2*Math.PI;
        return [x+u+r*Math.cos(a),h,z+v+r*Math.sin(a)];
      }))});
    if(id===55){
      if(stage===2){
        box('base',3.65,0,3.54,12.25,.25,12.75);
        for(const v of [3.65,12.45])box('track',3.65,.25,v,12.25,.43,v+.27);
        for(const u of [3.65,11.98])box('track',u,.25,3.9,u+.27,.43,12.45);
      }
      continue;
    }

    const [x0,z0,x1,z1,h,crest]={
      52:[1.22,2.1,14.57,14.84,10.26,14.4],53:[1.25,2.9,14.78,14.52,13.83,18.75],
      54:[.86,3.4,14.93,14.5,11.1,16.75],56:[1.4,2.03,14.64,14.36,27.15,32.97],
      57:[1.44,2.88,14.9,14.12,12.41,16.84],
    }[id];
    if(stage<2){
      const top=stage===0?2.12:h;
      for(const u of [x0,x1-.54])box('brick',u,0,z0,u+.54,top,z1);
      for(const v of stage===0?[z0,z1-.55]:[z0])box('brick',x0+.54,0,v,x1-.54,top,v+.55);
      if(stage===1){
        for(const u of [x0+.3,x1-.72])box('brick',u,0,z1-.55,u+.42,top,z1);
        box('brick',x0+.51,top-.62,z1-.55,x1-.51,top,z1);
      }
      continue;
    }

    if(id===56){
      const left=5.55,right=10.14;
      box('brick',x0,0,z0,left,h,z1);
      box('brick',right,0,z0,x1,h,z1);
      box('brick',left,0,z0,right,h,z1-2.2);
      box('grate',left,13.05,z1-1.6,right,h,z1);
      box('grate',left,0,z1-2.23,right,13.06,z1-2.12);
      box('fire',6.39,.75,z1-2.08,9.33,7.92,z1-1.96);
      for(const u of [left-.38,right])box('grate',u,0,z1-2.21,u+.38,13.1,z1+.08);
    }else{
      box('brick',x0,0,z0,x1,h,z1);
      box('door',x0+2.35,.17,z1-.067,x0+4.26,6.91,z1+.067);
    }
    if(id===56||id===52){
      for(const u of [x0,x1])box('band',u-.047,1.25,z0,u+.047,3.11,z1);
    }
    const roof=(a,b,m)=>parts.push({kind:'gable',name:`${id}-roof`,axis:'x',m:z+m,
      x0:x+x0-.19,x1:x+x1+.19,z0:z+a,z1:z+b,eaves:h,ridge:crest,bottom:true});
    for(const [a,b] of [[z0-.15,(z0+z1)/2],[(z0+z1)/2,z1+.15]]){
      const m=(a+b)/2;
      roof(a,b,m);
      for(let u=x0+.77;u<x1;u+=2.35){
        beam('ridge',[u,h+.087,a],[u,crest+.087,m],.1);
        beam('ridge',[u,crest+.087,m],[u,h+.087,b],.1);
      }
    }
    if(id===54||id===57){
      const u=id===54?8.21:6.25,v=id===54?5.83:5.35,top=id===54?36.15:55.3;
      round('brick',u,v,[[0,.96],[top-18,.78]]);
      for(let i=0;i<6;i++)round(i%2?'band':'brick',u,v,[[top-18+3*i,.78],[top-15+3*i,.8]]);
    }
  }
  return parts;
}

function frame(tiles,stage,prefix=''){
  const base=stage===0?2022:2143;
  return {label:prefix+labels[stage],sources:[...new Set([base,...tiles.flatMap(([,,id])=>native[id][stage]).filter(Boolean)])],
    materialGround:tiles.map(([x,z])=>[x,z,base]),parts:()=>steelParts(tiles,stage),
    material:name=>{
      const [id,part]=name.split('-'),[x,y]=samples[id][stage][part];
      return {sprite:native[id][stage].findLast(Boolean),rect:[x,y,1,2]};
    },
    terrainMask:stage===0?undefined:(x,y,{width,rgba})=>{
      const [r,g,b]=rgba.subarray((y*width+x)*4,(y*width+x)*4+3);
      return Math.max(r,g,b)-Math.min(r,g,b)<19;
    }};
}

const description='Ocelárna má dvě nativní sestavy po dvanácti a čtrnácti dlaždicích. Červené haly mají dvojité střechy s žebrováním, pásované komíny a otevřený prostor před výhní. Pro hotový vzhled používá modré pásy a žluté značení původních spritů 2118–2128. Zadní a skryté plochy jsou odvozené z viditelných materiálů.';
export const STEEL_MILL_TRACES={
  'industry-8':{category:1,name:'Ocelárna',description,fixedPreview:true,
    frames:layouts.flatMap((tiles,i)=>stages.map(stage=>frame(tiles,stage,`Sestava ${i+1} · `)))},
};
for(let id=52;id<=57;id++){
  STEEL_MILL_TRACES[`industry-tile-${id}`]={category:1,name:`Ocelárna · díl ${id}`,description,
    fixedPreview:true,extraSprites:[2143],frames:stages.map(stage=>frame([[0,0,id]],stage))};
}
