// GPL-2.0-only. Classic temperate sawmill and forest.
const millLayouts=[
  [[0,1,14],[1,1,12],[2,1,11],[0,2,14],[1,2,13],[0,0,15],[1,0,15],[2,0,12]],
  [[0,0,15],[1,0,11],[2,0,14],[0,1,15],[1,1,13],[2,1,12],[0,2,11],[1,2,13]],
].map(tiles=>tiles.map(([x,z,id])=>[16*x,16*z,id]));
const forestLayouts=[
  [...Array.from({length:16},(_,i)=>[i%4,Math.floor(i/4)]),[4,1],[4,2]],
  [...Array.from({length:20},(_,i)=>[Math.floor(i/5),i%5]),[4,1],[4,2],[4,3]],
].map(tiles=>tiles.map(([x,z])=>[16*x,16*z]));
const millDraw={11:[2061,2062,2063,2063],12:[2064,2065,2066,2066],13:[2067,2068,2069,2069],
  14:[0,0,0,2070],15:[0,0,0,2071]};
const millInk={
  11:[{wall:[23,0]},{wall:[18,3]},{wall:[38,29],roof:[31,1],door:[13,9]}],
  12:[{wall:[26,8]},{wall:[9,3]},{wall:[42,14],roof:[20,1],beam:[20,23],door:[31,13]}],
  13:[{wall:[20,2]},{wall:[42,18]},{wall:[48,17],roof:[11,0],door:[28,10]}],
  14:[{log:[23,2],cut:[22,20]}],
  15:[{log:[33,12],cut:[31,9]}],
};

function logParts(name,x,y,z,r,length,alongX){
  return [[name+'-log',0,length],[name+'-cut',-.14,0],[name+'-cut',length,length+.14]].map(([role,from,to])=>({
    kind:'loft',name:role,rings:[from,to].map(t=>Array.from({length:8},(_,i)=>{
      const a=i/8*2*Math.PI,u=r*Math.cos(a),v=y+r*Math.sin(a);
      return alongX?[x+t,v,z+u]:[x+u,v,z+t];
    })),
  }));
}

function sawmillFrame(tiles,stage,prefix=''){
  const parts=[];
  for(const [x,z,id] of tiles){
    if(!millDraw[id][stage])continue;
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
      x0:x+x0,x1:x+x1,z0:z+z0,z1:z+z1,y0,y1,bottom:true});
    if(id>=14){
      for(const [y,row] of [[.88,[3.94,5.77,7.60,9.43,11.26]],[2.43,[4.855,6.685,8.515,10.345]],[3.98,[5.77,7.6,9.43]]]){
        for(const v of row){
          const alongX=id===15;
          parts.push(...logParts(String(id),x+(alongX?2.36:v),y,z+(alongX?v:2.39),.84,10.82,alongX));
        }
      }
      continue;
    }

    const [x0,z0,x1,z1,eaves,ridge,axis]={
      11:[1.15,3.54,13.61,14.61,11.1,18.3,'z'],
      12:[2.15,1.08,13.72,10.7,10.4,16.3,'x'],
      13:[1.35,2.1,14.15,13.94,13.33,20.19,'x'],
    }[id];
    if(stage<2){
      const h=stage===0?2.6:eaves;
      for(const u of [x0,x1-.59])box('wall',u,0,z0,u+.59,h,z1);
      for(const v of [z0,z1-.6])box('wall',x0+.59,0,v,x1-.59,h,v+.60);
    }else{
      box('wall',x0,0,z0,x1,eaves,z1);
      parts.push({kind:'gable',name:`${id}-roof`,axis,m:axis==='x'?z+(z0+z1)/2:x+(x0+x1)/2,
        x0:x+x0-.19,x1:x+x1+.19,z0:z+z0-.23,z1:z+z1+.23,eaves,ridge,bottom:true});
      box('door',(x0+x1)/2-1.42,.09,z1-.067,(x0+x1)/2+1.42,5.92,z1+.067);
      if(id===12){
        for(let v=11.2;v<15;v+=.9)box('beam',3.3,0,v,12.41,.63,v+.62);
      }
    }
  }
  const labels=['Základy','Otevřená stavba','Haly','Hotovo · zásoby dřeva'];
  return {label:prefix+labels[stage],sources:[3924,...new Set(tiles.map(([,,id])=>millDraw[id][stage]).filter(Boolean))],
    materialGround:tiles.map(([x,z])=>[x,z,3924]),parts:()=>parts,
    material:name=>{
      const [id,role]=name.split('-');
      const [x,y]=millInk[id][Number(id)>=14?0:Math.min(stage,2)][role];
      return {sprite:millDraw[id][stage],rect:[x,y,3,2]};
    }};
}

const trees=[[3.06,5.65,1],[8.46,3.62,.76],[12.68,6.36,.91],[4.32,11.63,.88],[10.23,11.45,.99],[13.17,13.08,.72]];
const growth=[8.15,13.3,18.45,25.4],counts=[4,5,5,6];
const forestInk=[
  {canopy:[15,6],trunk:[3,23]},{canopy:[16,12],trunk:[6,35]},
  {canopy:[42,7],trunk:[10,38]},{canopy:[42,8],trunk:[52,49]},
  {log:[18,0],cut:[25,9]},
];
function forestFrame(tiles,stage,prefix=''){
  const parts=[];
  for(const [x,z] of tiles){
    if(stage===4){
      for(const [u,v] of [[3.74,4.19],[8.69,7.8],[5.16,10.95]])
        parts.push(...logParts('stack',x+u,.66,z+v,.62,5.15,true));
      continue;
    }
    for(const [i,[u,v,scale]] of trees.slice(0,counts[stage]).entries()){
      const cx=x+u,cz=z+v,h=growth[stage]*scale,r=(1.03+.29*stage)*scale;
      parts.push({kind:'box',name:'trunk',x0:cx-.22,x1:cx+.22,z0:cz-.22,z1:cz+.22,y0:0,y1:h*.39});
      parts.push({kind:'frustum',name:`canopy-${i%2}`,x0:cx-r,x1:cx+r,z0:cz-r,z1:cz+r,y0:h*.34,
        X0:cx-.29*r,X1:cx+.29*r,Z0:cz-.29*r,Z1:cz+.29*r,y1:h,bottom:true});
    }
  }
  const labels=['Sazenice','Mladý porost','Vyšší porost','Vzrostlý les','Po těžbě'];
  return {label:prefix+labels[stage],sources:[2077,2072+stage],materialGround:tiles.map(([x,z])=>[x,z,2077]),
    parts:()=>parts,material:name=>{
      const [role,shade]=name.split('-');
      const [x,y]=forestInk[stage][role==='stack'?shade:role];
      return {sprite:2072+stage,rect:[x,y,role==='canopy'&&shade==='1'?2:1,2]};
    }};
}

const mill='Pila má dva nativní půdorysy po osmi dlaždicích a čtyři stavební stavy. Tvary tří dřevěných hal vycházejí ze spritů 2061–2069. Skladované klády mají samostatný bok i řez podle 2070–2071. Materiály se otáčejí s modelem.';
const forest='Dvě nativní sestavy lesa mají čtyři stupně růstu. Strom tvoří jednoduchý kmen a nízkopolygonální koruna v odstínech z původních spritů 2072–2075. Podklad 2077 se opakuje po dlaždicích. Díl po těžbě má klády podle 2076.';
const stages=[3,0,1,2];
export const TIMBER_TRACES={
  'industry-2':{category:1,name:'Pila',description:mill,fixedPreview:true,
    frames:millLayouts.flatMap((tiles,i)=>stages.map(stage=>sawmillFrame(tiles,stage,`Sestava ${i+1} · `)))},
  'industry-3':{category:1,name:'Les',description:forest,fixedPreview:true,
    frames:forestLayouts.flatMap((tiles,i)=>stages.map(stage=>forestFrame(tiles,stage,`Sestava ${i+1} · `)))},
  'industry-tile-16':{category:1,name:'Les · růst',description:forest,fixedPreview:true,
    frames:stages.map(stage=>forestFrame([[0,0]],stage))},
  'industry-tile-17':{category:1,name:'Les · po těžbě',description:forest,
    frames:[forestFrame([[0,0]],4)]},
};
for(let id=11;id<=15;id++){
  TIMBER_TRACES[`industry-tile-${id}`]={category:1,name:`Pila · díl ${id}`,description:mill,
    fixedPreview:true,frames:(id>=14?[3,0]:[2,0,1]).map(stage=>sawmillFrame([[0,0,id]],stage))};
}
