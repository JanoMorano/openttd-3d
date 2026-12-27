// GPL-2.0-only. Classic oil refinery and its six native modules.
const layouts=[
  [[0,0,20],[1,0,21],[2,0,22],[3,0,21],[0,1,20],[1,1,19],[2,1,22],[3,1,20],
    [1,2,18],[2,2,18],[3,2,18],[2,3,18],[3,3,18],[0,2,23],[1,3,23]],
  [[0,0,18],[1,0,18],[2,0,21],[3,0,22],[4,0,20],[0,1,18],[1,1,18],[2,1,19],
    [3,1,20],[0,2,18],[1,2,18],[2,2,19],[3,2,22],[4,1,23],[4,2,23]],
].map(tiles=>tiles.map(([x,z,id])=>[16*x,16*z,id]));
const stages=[3,0,1,2],labels=['Základy','Otevřená stavba','Osazená technologie','Hotovo'];
const native={18:[2078,2079,2080,2080],19:[2081,2082,2083,2083],20:[2084,2085,2085,2086],
  21:[2087,2088,2089,2089],22:[2090,2091,2092,2092],23:[2093,2094,2095,2095]};
const ink={
  18:[{base:[23,3]},{tank:[42,15],shell:[14,0],hatch:[18,8]},
    {tank:[42,27],shell:[21,0],hatch:[3,8],marker:[19,25]}],
  19:[{base:[12,0]},{tank:[8,0],band:[22,11],marker:[10,57]},
    {tank:[8,2],band:[22,12],marker:[21,29],ladder:[17,23]}],
  20:[{tower:[4,0]},{tower:[9,0],stairs:[8,5]},{tower:[9,0],stairs:[8,5]},
    {tower:[6,41],stairs:[3,45],flame:[19,0]}],
  21:[{frame:[24,1]},{frame:[24,1],shell:[5,13],tank:[18,31],pipe:[21,24]},
    {frame:[24,1],shell:[27,13],tank:[18,31],pipe:[5,13],marker:[8,17]}],
  22:[{frame:[14,2]},{frame:[39,19],shell:[38,10],tank:[24,0],pipe:[22,13]},
    {frame:[39,26],shell:[26,1],tank:[21,9],pipe:[29,4],marker:[24,9]}],
  23:[{wall:[12,2]},{wall:[14,4]},{wall:[12,4],roof:[10,2],accent:[16,5]}],
};
const palettes=(id,stage)=>ink[id][Math.min(stage,id==='20'?3:2)];

function refineryParts(tiles,stage){
  const parts=[];
  for(const [x,z,id] of tiles){
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
      x0:x+x0,x1:x+x1,z0:z+z0,z1:z+z1,y0,y1,bottom:true});
    const bar=(name,[u,y,v],[a,b,c],width)=>parts.push({kind:'brace',name:`${id}-${name}`,
      from:[x+u,y,z+v],to:[x+a,b,z+c],width});
    const round=(name,u,v,profile,count=16)=>parts.push({kind:'loft',name:`${id}-${name}`,
      rings:profile.map(([h,r])=>Array.from({length:count},(_,i)=>{
        const a=i/count*2*Math.PI;
        return [x+u+r*Math.cos(a),h,z+v+r*Math.sin(a)];
      }))});
    if(id===18){
      round(stage===0?'base':'tank',8,8,[[0,6.32],[.55,6.52],[stage===0?.8:5.72,6.52]]);
      if(stage>0){
        const top=stage===1?10.83:20.13;
        round('shell',8,8,[[5.72,6.52],[top-1.6,6.55],[top,6.09],[top,5.72],[top-.61,5.7]]);
        box('hatch',6.9,top-.62,7.23,9.3,top+.39,9.15);
        if(stage>=2)box('marker',8.55,11.35,14.55,9.74,13.12,14.68);
      }
    }else if(id===19){
      if(stage===0)round('base',8,8,[[0,3.54],[.75,3.63]]);
      else{
        const bandHeight=6.9;
        for(let i=0;i<8;i++){
          const h=i*bandHeight;
          round(i%2?'band':'tank',8,8,[[h,3.18],[h+bandHeight,3.18]]);
        }
        round('tank',8,8,[[55.2,3.18],[56.16,2.77]]);
        box('marker',8.45,3.28,11.12,9.56,5.07,11.27);
        if(stage>=2){
          for(const u of [7.71,8.52])bar('ladder',[u,0,11.39],[u,56.31,11.39],.083);
          for(let y=2.06;y<56;y+=2.95)bar('ladder',[7.71,y,11.42],[8.52,y,11.42],.077);
        }
      }
    }else if(id===20){
      if(stage===0)round('tower',8,8,[[0,1.8],[.74,1.9],[1.55,1.79]],10);
      else{
        round('tower',8,8,[[0,1.71],[2.5,1.66],[60,1.38],[61.12,1.21]],12);
        for(const y of [10.75,26,40.5])round('stairs',8,8,[[y-.43,2.47],[y,2.45]],12);
        if(stage===3){
          bar('tower',[8,60.9,8],[8,71.5,8],.19);
          const rings=[[71.2,.25,0],[74.1,1.12,.15],[81,.74,.7],[86.6,.18,2.45]].map(([h,r,lean])=>
            Array.from({length:8},(_,i)=>{
              const a=i*Math.PI/4;
              return [x+8+lean+r*Math.cos(a),h,z+8+r*Math.sin(a)];
            }));
          parts.push({kind:'loft',name:'20-flame',rings});
        }
      }
    }else if(id===21||id===22){
      const tall=id===21,high=tall?48.2:28.2;
      const u0=tall?2.33:6.14,u1=tall?13.35:11.82,v0=tall?2.52:4.15,v1=tall?13.72:10.91;
      for(const u of [u0,u1])for(const v of [v0,v1])
        box('frame',u-.22,0,v-.22,u+.22,high,v+.22);
      for(const y of [high*.31,high*.62,high-.35]){
        for(const u of [u0,u1])bar('frame',[u,y,v0],[u,y,v1],.22);
        for(const v of [v0,v1])bar('frame',[u0,y,v],[u1,y,v],.22);
      }
      if(stage>0){
        if(tall){
          for(const v of [5.06,9.4]){
            round('tank',7.29,v,[[15.78,1.76],[28.51,1.76]],10);
            round('shell',7.29,v,[[28.51,1.76],[30.15,1.49]],10);
          }
        }else{
          round('tank',9.27,7.1,[[20.55,2.84],[24.54,2.84],[25.39,2.54]]);
          for(const [u,v] of [[4.8,11.47],[13.2,10.81]])
            round('shell',u,v,[[0,1.42],[9.48,1.42],[10.48,1.29]],10);
        }
        if(stage>=2){
          bar('pipe',[u0,3.42,v1],[u1,3.42,v1],.28);
          for(let i=0;i<6;i++)box('pipe',u1+.17,.52+i*1.14,v1-4.9+i*.64,u1+1.9,.76+i*1.14,v1-4.1+i*.64);
          box('marker',u1-.64,high*.6,v1-.26,u1+.57,high*.6+1.72,v1-.12);
        }
      }
    }else{
      if(stage<2){
        const high=stage===0?1.52:7.39;
        for(const u of [2.91,12.76])box('wall',u,0,3.21,u+.47,high,12.81);
        for(const v of [3.21,12.36])box('wall',3.38,0,v,12.76,high,v+.45);
      }else{
        box('wall',2.91,0,3.21,13.23,8.91,12.81);
        box('roof',2.83,8.91,3.12,13.34,9.46,12.93);
        box('roof',5.49,9.46,5.14,9.83,10.72,9.93);
        for(const v of [5.14,9.93])box('accent',5.55,9.76,v-.069,9.76,10.41,v+.069);
        for(const u of [5.49,9.83])box('accent',u-.069,9.76,5.21,u+.069,10.41,9.85);
      }
    }
  }
  return parts;
}

function frame(tiles,stage,prefix=''){
  const ground=stage===3?1420:3924;
  return {label:prefix+labels[stage],sources:[ground,...new Set(tiles.map(([,,id])=>native[id][stage]))],
    materialGround:tiles.map(([x,z])=>[x,z,ground]),parts:()=>refineryParts(tiles,stage),
    material:name=>{
      const [id,part]=name.split('-'),[x,y]=palettes(id,stage)[part];
      return {sprite:native[id][stage],rect:[x,y,1,2]};
    }};
}

const description='Rafinérie má dvě nativní sestavy po 15 dlaždicích. Cylindrické nádrže mají jednotlivé šedé a modré pásy, konstrukce kolem menších nádrží nesou potrubí a schody. Plamen je prostorový a přibude v hotovém stavu stejně jako zpevněný podklad 1420. Materiály vycházejí ze spritů 2078–2095.';
export const OIL_REFINERY_TRACES={
  'industry-4':{category:1,name:'Rafinérie',description,fixedPreview:true,
    frames:layouts.flatMap((tiles,i)=>stages.map(stage=>frame(tiles,stage,`Sestava ${i+1} · `)))},
};
for(let id=18;id<=23;id++){
  OIL_REFINERY_TRACES[`industry-tile-${id}`]={category:1,name:`Rafinérie · díl ${id}`,description,
    fixedPreview:true,frames:stages.map(stage=>frame([[0,0,id]],stage))};
}
