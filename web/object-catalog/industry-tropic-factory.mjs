// GPL-2.0-only. The red-brick factories and their shared native modules.
const layouts=[
  [[0,0,121],[16,0,122],[0,16,123],[16,16,124],[32,0,121],[48,0,122],[32,16,123],[48,16,124]],
  [[0,0,121],[16,0,122],[0,16,123],[16,16,124],[0,32,121],[16,32,122],[0,48,123],[16,48,124]],
];
const temperateLayouts=[
  [...layouts[0],[16,32,121],[32,32,122],[16,48,123],[32,48,124]],
  [...layouts[1],[32,16,121],[48,16,122],[32,32,123],[48,32,124]],
];
const native={
  121:[[2022,2153],[2022,2157],[2146,2150]],
  122:[[2022,2154],[2022,2158],[2147,2151]],
  123:[[2022,2155],[2022,2159],[2148,2152]],
  124:[[2022,2156],[2022,2160],[2149]],
};
const labels=['Základy','Rozestavěno s jeřábem','Hotovo'];

function factoryParts(tiles,stage){
  const parts=[];
  for(const [x,z,id] of tiles){
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
      x0:x+x0,y0,z0:z+z0,x1:x+x1,y1,z1:z+z1,bottom:true});
    const beam=(name,from,to,width)=>{
      const shift=([u,y,v])=>[x+u,y,z+v];
      parts.push({kind:'brace',name:`${id}-${name}`,from:shift(from),to:shift(to),width});
    };
    const roof=(x0,z0,x1,z1,axis,mid)=>parts.push({kind:'gable',name:`${id}-roof`,
      x0:x+x0,x1:x+x1,z0:z+z0,z1:z+z1,axis,m:mid+(axis==='z'?x:z),eaves:21.3,ridge:27.5,bottom:true});
    const shell=(x0,z0,x1,z1,y)=>{
      for(const u of [x0,x1-.56])box('brick',u,0,z0,u+.56,y,z1);
      for(const v of [z0,z1-.52])box('brick',x0+.56,0,v,x1-.56,y,v+.52);
    };
    const windowRow=(x0,z0,x1,z1,y)=>{
      for(const u of [x0,x1])for(let v=z0+1.15;v<z1-1.6;v+=3.21)
        box('window',u-.05,y,v,u+.05,y+2.25,v+1.42);
      for(const v of [z0,z1])for(let u=x0+1.3;u<x1-1.65;u+=3.33)
        box('window',u,y,v-.05,u+1.49,y+2.25,v+.05);
    };
    function hall(x0,z0,x1,z1){
      if(stage===0){shell(x0,z0,x1,z1,3.8);return;}
      box('brick',x0,0,z0,x1,stage===1?15.6:21.3,z1);
      for(const y of [5.1,11.8])windowRow(x0,z0,x1,z1,y);
      if(stage===1){
        for(const u of [x0,x1-.48]){
          box('trim',u,20.7,z0,u+.48,21.3,z1);
          for(let v=z0;v<z1-.18;v+=3.6)box('trim',u,15.55,v,u+.48,21.3,Math.min(v+.45,z1));
        }
      }else{
        windowRow(x0,z0,x1,z1,17.4);
        for(const u of [x0,x1])box('trim',u-.07,15.3,z0,u+.07,15.88,z1);
      }
    }

    if(id===121){
      hall(3.55,4,14.05,16);
      hall(14.05,4,16,14.05);
      if(stage===2){
        roof(3.25,3.58,14.35,16,'z',8.8);
        roof(8.8,3.58,16,14.35,'x',9);
      }
      if(stage>0)for(const [u,v,h] of [[5,3.0,41.5],[8.2,2.4,35],[11.3,2.5,50.4]]){
        const rings=[[0,1.08],[h-.8,1.08],[h,1.15],[h,.81],[h-1.25,.78]].map(([y,r])=>
          Array.from({length:8},(_,i)=>[x+u+r*Math.cos(i*Math.PI/4),y,z+v+r*Math.sin(i*Math.PI/4)]));
        parts.push({kind:'loft',name:'121-stack',rings});
      }
    }else if(id===122){
      hall(0,4,8.9,14.05);
      if(stage===0)shell(8.9,4,14.75,14.05,4.7);
      else{
        box('brick',8.9,0,4,14.75,39.6,14.05);
        for(const y of [5.1,11.8,18.3,25.9,32.4])windowRow(8.9,4,14.75,14.05,y);
        box('window',9.36,39.59,4.45,14.32,39.63,13.6);
        for(const u of [8.9,14.31])box('trim',u,39.6,4,u+.44,41.1,14.05);
        for(const v of [4,13.61])box('trim',9.34,39.6,v,14.31,41.1,v+.44);
        if(stage===2){
          roof(0,3.58,8.9,14.35,'x',9);
          for(const u of [3.65,7,10.3])box('cargo',u,.06,14.35,u+2.2,2,15.91);
        }
      }
    }else if(id===123){
      hall(3.55,0,14.05,13.6);
      if(stage===2)roof(3.25,0,14.35,13.85,'z',8.8);
    }else if(stage===1){
      box('gear',5,0,6,9.3,2,10.6);
      box('crane',6,2,6.65,8.6,4.1,9.35);
      for(const v of [7.4,8.6])beam('crane',[7.28,3.01,v],[10.45,65,v],.28);
      for(let y=8;y<65;y+=5){
        const u=7.28+(y-3.01)*3.17/61.99;
        beam('crane',[u,y,7.4],[u+.25,y+4.9,8.6],.14);
      }
      beam('gear',[10.45,65,8],[13.2,65,11.55],.15);
      beam('gear',[13.2,65,11.55],[13.2,41,11.55],.09);
      for(const v of [11.05,12.05])beam('crane',[13.2,41,v],[13.2,29,v],.21);
    }else if(stage===2){
      box('gear',5.1,0,5.55,11.35,1.2,7.25);
      box('gear',5.55,1.2,5.83,10.45,1.75,7.03);
      for(const u of [6.5,9.65,12.4])box('cargo',u,0,8.5,u+1.73,2.25,10.24);
    }
  }
  return parts;
}

const brick={121:[[33,9],[31,30],[25,18]],122:[[36,3],[26,7],[19,13]],123:[[18,9],[43,8],[43,20]]};
const glass={121:[[10,51],[24,22]],122:[[4,37],[17,13]],123:[[38,27],[3,32]]};
const blue={121:[16,24],122:[0,12],123:[44,0]};
function material(stage,name){
  const [tile,part]=name.split('-'),sprite=native[tile][stage].at(-1);
  let point;
  if(part==='cargo')point=tile==='122'?[7,46]:[35,7];
  else if(part==='crane')point=[54,40];
  else if(part==='gear')point=stage===1?[41,67]:[27,5];
  else if(part==='roof')point=blue[tile];
  else if(part==='window')point=glass[tile][stage-1];
  else if(part==='stack')point=[25,4];
  else point=brick[tile][stage];
  return {sprite,rect:[...point,2,2]};
}

function frame(tiles,stage,prefix=''){
  const ground=stage===1?2022:2156;
  return {label:prefix+labels[stage],sources:[ground,...new Set(tiles.flatMap(([,,id])=>native[id][stage]).filter(id=>id!==ground))],
    materialGround:tiles.map(([x,z])=>[x,z,ground]),parts:()=>factoryParts(tiles,stage),
    material:name=>material(stage,name)};
}

const stages=[2,0,1];
const description='Tropická továrna má dvě nativní sestavy po osmi dlaždicích. Propojené cihlové haly mají modré střechy do L, tři komíny a otevřenou horní hranu věže. Jeřáb se zobrazí ve stavebním stavu. Čistou dlažbu pod modely dává 2156, barvy staveb sprity 2149–2160 a hlínu 2022.';
const temperate='Továrna má dvě nativní sestavy po dvanácti dlaždicích. Se svou tropickou verzí sdílí stejné čtyři stavební moduly a původní sprity 2146–2160. Modré střechy do L, věž a jeřáb ve stavebním stavu používají stejný 3D tvar.';
export const TROPIC_FACTORY_TRACES={
  'industry-6':{category:1,name:'Továrna',description:temperate,fixedPreview:true,
    frames:temperateLayouts.flatMap((tiles,i)=>stages.map(stage=>frame(tiles,stage,`Sestava ${i+1} · `)))},
  'industry-23':{category:1,name:'Tropická továrna',description,fixedPreview:true,
    frames:layouts.flatMap((tiles,i)=>stages.map(stage=>frame(tiles,stage,`Sestava ${i+1} · `)))},
};
for(const id of [121,122,123,124]){
  TROPIC_FACTORY_TRACES[`industry-tile-${id}`]={category:1,name:`Tropická továrna · díl ${id}`,description,
    fixedPreview:true,extraSprites:[2156],frames:stages.map(stage=>frame([[0,0,id]],stage))};
  TROPIC_FACTORY_TRACES[`industry-tile-${id-82}`]={...TROPIC_FACTORY_TRACES[`industry-tile-${id}`],
    name:`Továrna · díl ${id-82}`,description:temperate};
}
