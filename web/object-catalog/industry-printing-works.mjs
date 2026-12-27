// GPL-2.0-only. The Arctic printing works and its four native building modules.
const plants=[[[0,0],[32,0],[16,32]],[[0,0],[0,32],[32,16]]];
const quadrants=[[0,0],[16,0],[0,16],[16,16]];
const stages=[2,0,1],drawing=[2161,2165,2169],labels=['Základy','Otevřená stavba','Hotovo'];
const materialSamples={
  43:[{brick:[43,20]},{brick:[7,10]},{brick:[18,4],roof:[15,22],chimney:[18,4],trim:[54,39],window:[48,41]}],
  44:[{brick:[18,8]},{brick:[39,20],roof:[51,0],post:[59,12]},
    {brick:[48,17],roof:[50,0],post:[14,35],trim:[62,25],window:[39,14]}],
  45:[{brick:[20,22]},{brick:[20,7]},{brick:[5,25],roof:[31,6],window:[3,20],trim:[11,15]}],
  46:[{brick:[33,2]},{brick:[35,1]},{brick:[22,7],paper:[44,8]}],
};

function printParts(tiles,stage){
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
    function shell(x0,z0,x1,z1,h,open){
      for(const u of [x0,x1-.52])box('brick',u,0,z0,u+.52,h,z1);
      for(const v of open?[z0]:[z0,z1-.52])box('brick',x0+.52,0,v,x1-.52,h,v+.52);
    }
    function hall(x0,z0,x1,z1,h,ridge,axis){
      if(stage<2){
        shell(x0,z0,x1,z1,stage===0?2.45:h,stage===1);
        return;
      }
      box('brick',x0,0,z0,x1,h,z1);
      const m=axis==='x'?(z0+z1)/2:(x0+x1)/2;
      parts.push({kind:'gable',name:`${id}-roof`,axis,m:m+(axis==='z'?x:z),
        x0:x+x0-.15,x1:x+x1+.15,z0:z+z0-.15,z1:z+z1+.15,eaves:h,ridge,bottom:true});
      for(const v of [z0,z1])for(let u=x0+1.26;u<x1-1.6;u+=2.72)
        for(const y of [5.02,h-5.0])box('window',u,y,v-.069,u+1.15,y+2.55,v+.069);
      for(const u of [x0,x1]){
        if(axis==='x'){
          beam('trim',[u,h,z0],[u,ridge,m],.19);beam('trim',[u,ridge,m],[u,h,z1],.19);
        }else box('trim',u-.07,h-.12,z0,u+.07,h+.45,z1);
      }
      for(const v of [z0,z1]){
        if(axis==='z'){
          beam('trim',[x0,h,v],[m,ridge,v],.19);beam('trim',[m,ridge,v],[x1,h,v],.19);
        }else box('trim',x0,h-.12,v-.07,x1,h+.45,v+.07);
      }
    }
    if(id===43){
      hall(1.46,4.08,13.55,16,15.2,21.7,'z');
      hall(11.45,3.8,16,13.96,15.07,19.5,'x');
      if(stage===2)for(const [u,v,h] of [[4.13,5.64,41.05],[10.23,7.53,39.6]])
        round('chimney',u,v,[[0,.96],[h-.66,.85],[h,.91],[h,.66],[h-1.43,.64]]);
    }else if(id===44){
      if(stage<2) shell(.25,4.34,8.35,12.95,stage===0?2.4:17.2,false);
      else hall(.25,4.34,8.35,12.95,17.2,22.07,'x');
      if(stage>0){
        for(const v of [5.13,12.65])box('post',14.31,0,v-.16,14.61,12.42,v+.16);
        parts.push({kind:'gable',name:'44-roof',axis:'z',m:x+11.02,x0:x+8.13,x1:x+14.73,
          z0:z+4.82,z1:z+13.14,eaves:12.39,ridge:15.5,bottom:true});
      }
    }else if(id===45){
      hall(1.46,0,13.55,13.7,15.2,21.7,'z');
    }else if(stage===2){
      box('brick',.44,0,3.91,.96,2.6,13.17);
      for(const [u,v,r,h] of [[4.91,7.4,1.51,2.65],[8.46,7.5,1.42,2.15],[6.68,10.6,1.5,2.35],[10.21,10.61,1.3,1.9]])
        round('paper',u,v,[[0,r],[h-.12,r],[h,.93*r]]);
    }else box('brick',.44,0,3.91,.96,1.39,13.17);
  }
  return parts;
}

function phase(tiles,stage,prefix=''){
  return {label:prefix+labels[stage],sources:[3924,2164,...new Set(tiles.map(([,,id])=>drawing[stage]+id-43).filter(id=>id!==2164))],
    materialGround:tiles.map(([x,z])=>[x,z,2164]),parts:()=>printParts(tiles,stage),
    material:name=>{
      const [id,part]=name.split('-'),[x,y]=materialSamples[id][stage][part];
      return {sprite:drawing[stage]+Number(id)-43,rect:[x,y,2,2]};
    },
    terrainMask:(x,y,{width,rgba})=>{
      const rgb=rgba.subarray((y*width+x)*4,(y*width+x)*4+3);
      return Math.max(...rgb)-Math.min(...rgb)<16;
    }};
}

const description='Tiskárna má dvě nativní sestavy po dvanácti dlaždicích. Cihlové haly mají tmavé sedlové střechy s modrou hranou, vysoké komíny a otevřený kryt nakládky. Na dvoře jsou skutečné válcové role papíru z materiálů spritu 2172. Podklad přebírá jen původní šedé pixely spritu 2164.';
export const PRINTING_WORKS_TRACES={
  'industry-7':{category:1,name:'Tiskárna',description,fixedPreview:true,
    frames:plants.flatMap((plant,i)=>stages.map(stage=>phase(plant.flatMap(([x,z])=>
      quadrants.map(([a,b],j)=>[x+a,z+b,43+j])),stage,`Sestava ${i+1} · `)))},
};
for(let id=43;id<=46;id++){
  PRINTING_WORKS_TRACES[`industry-tile-${id}`]={category:1,name:`Tiskárna · díl ${id}`,description,
    sourceClimate:1,fixedPreview:true,extraSprites:[2164],frames:stages.map(stage=>phase([[0,0,id]],stage))};
}
