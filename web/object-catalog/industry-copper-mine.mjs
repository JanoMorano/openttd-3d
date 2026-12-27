// GPL-2.0-only. The copper mine's brick halls, lifts and working wheels.
const layouts=[
  [[0,0,47],[1,0,49],[2,0,51],[0,1,47],[1,1,49],[2,1,50],[0,2,51],[1,2,51]],
  [[0,0,50],[1,0,47],[2,0,49],[0,1,47],[1,1,49],[2,1,51],[0,2,51],[1,2,47],[2,2,49]],
].map(tiles=>tiles.map(([x,z,id])=>[16*x,16*z,id]));
const labels=['Základy','Otevřená stavba','Osazená kola','Hotovo'];
const native={
  47:[[3924,2026],[3924,2027],[3924,2028],[2022,2028]],48:[[2022,2028],[2022,2029],[2022,2030],[2022,2030]],
  49:[[3924,2031],[3924,2032],[3924,2033],[2022,2033]],50:[[3924,2034],[3924,2035],[3924,2036],[2022,2036]],
  51:[[3924,2037],[3924,2038],[3924,2039],[2022,2039]],
};
const samples={
  47:[{brick:[13,0]},{brick:[7,23],steel:[20,0]},{brick:[22,36],steel:[20,2],belt:[20,2],spoke:[15,1]}],
  48:[{brick:[22,36],steel:[20,2],belt:[20,2],spoke:[15,1]}],
  49:[{brick:[7,3]},{brick:[22,0]},{brick:[18,0],roof:[28,15],window:[28,23]}],
  50:[{brick:[9,1]},{brick:[12,3]},{brick:[24,15],roof:[14,1]}],
  51:[{brick:[21,0]},{brick:[19,0]},{brick:[42,15],roof:[20,3]}],
};

function copperParts(tiles,stage,turn){
  const parts=[];
  for(const [x,z,id] of tiles){
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
      x0:x+x0,x1:x+x1,z0:z+z0,z1:z+z1,y0,y1,bottom:true});
    const brace=(name,[u,y,v],[a,b,c],width)=>parts.push({kind:'brace',
      name:`${id}-${name}`,from:[x+u,y,z+v],to:[x+a,b,z+c],width});
    const lift=id===47||id===48,bodyStage=id===48?3:stage;
    function hall(x0,z0,x1,z1,height,ridge){
      if(bodyStage<2){
        const h=bodyStage===0?2.45:height;
        for(const u of [x0,x1-.54])box('brick',u,0,z0,u+.54,h,z1);
        for(const v of [z0,z1-.54])box('brick',x0+.54,0,v,x1-.54,h,v+.54);
      }else{
        box('brick',x0,0,z0,x1,height,z1);
        if(!lift)parts.push({kind:'gable',name:`${id}-roof`,axis:'x',m:z+(z0+z1)/2,
          x0:x+x0-.19,x1:x+x1+.19,z0:z+z0-.18,z1:z+z1+.18,eaves:height,ridge,bottom:true});
      }
    }

    if(lift){
      hall(4.21,3.55,13.59,12.55,12.87,14.4);
      if(bodyStage>0){
        for(const v of [5.47,9.23])for(const u of [6.68,10.48])
          brace('steel',[u,12.2,v],[8.58,37.73,v],.33);
        for(const v of [5.47,9.23])brace('steel',[6.68,13.9,v],[10.49,28.5,v],.19);
      }
      if(bodyStage>=2)for(const v of [5.47,9.23]){
        const section=(a,r)=>[8.58+r*Math.cos(a),37.73+1.6*r*Math.sin(a),v];
        for(let i=0;i<12;i++){
          const a=i/12*Math.PI*2,b=(i+1)/12*Math.PI*2;
          brace('steel',section(a,3.05),section(b,3.05),.28);
        }
        for(let i=0;i<5;i++){
          const a=(i/5+.042*turn)*Math.PI*2;
          brace('spoke',section(a,.38),section(a,2.95),.12);
        }
        brace('belt',[10.3,40.31,v],[22.87,22.43,v],.195);
      }
    }else if(id===49){
      hall(.97,2.14,13.93,13.71,18.19,24.27);
      if(stage>0)for(const u of [7.71,10.15,12.52]){
        const h=stage===1?25.9:32.25;
        box('brick',u-.41,stage===1?0:16.55,2.56,u+.41,h,3.4);
        if(stage>=2)box('brick',u-.55,h-.37,2.42,u+.55,h+.51,3.54);
      }
      if(stage>=2)for(const depth of [2.14,13.71])for(let u=2.3;u<12.5;u+=2.9)
        for(const y of [5.1,11.55])box('window',u,y,depth-.069,u+1.2,y+2.42,depth+.069);
    }else if(id===50)hall(4.02,3.32,12.32,11.96,12.1,17.4);
    else {
      hall(1.37,2.26,14.06,6.81,6.49,9.37);
      hall(1.37,8.85,14.06,13.48,6.53,9.43);
    }
  }
  return parts;
}

function frame(tiles,stage,prefix='',turn=0){
  const sprites=new Map(tiles.map(([,,id])=>[id,native[id][id===48?turn:stage]]));
  const sources=[...new Set(tiles.flatMap(([,,id])=>sprites.get(id)))];
  return {label:prefix+labels[stage],sources,materialGround:tiles.map(([x,z,id])=>[x,z,sprites.get(id)[0]]),
    parts:()=>copperParts(tiles,stage,turn),
    material:name=>{
      const [id,part]=name.split('-'),[x,y]=samples[id][id==='48'?0:Math.min(stage,2)][part];
      return {sprite:sprites.get(Number(id))[1],rect:[x,y,2,2]};
    }};
}

const description='Měděný důl má obě nativní sestavy a čtyři stavy. Každá cihlová hlavní věž nese dvě otevřená kola a pásy k vedlejší hale. Samostatný provozní díl má tři nativní polohy kol s pevnou konstrukcí. Textury čerpají ze spritů 2026–2039 a polohy budov z původních nativních tabulek.';
const stages=[3,0,1,2];
export const COPPER_MINE_TRACES={
  'industry-10':{category:1,name:'Měděný důl',description,sourceClimate:2,fixedPreview:true,
    frames:layouts.flatMap((tiles,i)=>stages.map(stage=>frame(tiles,stage,`Sestava ${i+1} · `)))},
};
for(let id=47;id<=51;id++){
  const tile=[[0,0,id]];
  COPPER_MINE_TRACES[`industry-tile-${id}`]={category:1,name:`Měděný důl · díl ${id}`,description,sourceClimate:2,
    fixedPreview:true,frames:id===48?[0,1,2].map(turn=>frame(tile,3,`Kolo ${turn+1} · `,turn)):
      stages.map(stage=>frame(tile,stage))};
}
