// GPL-2.0-only. The ordinary and tropical farm's six shared native modules.
const layouts=[
  [[0,1,33],[1,1,34],[2,1,36],[0,0,37],[1,0,37],[2,0,36],[0,2,35],[1,2,38],[2,2,38]],
  [[1,1,33],[2,1,34],[0,0,35],[1,0,36],[2,0,36],[3,0,35],[0,1,37],[3,1,38],[0,2,37],[1,2,37],[2,2,38],[3,2,38]],
  [[0,2,33],[1,2,34],[0,0,36],[1,0,36],[2,0,37],[3,0,37],[0,1,35],[1,1,38],[2,1,38],[3,1,37],[2,2,37],[3,2,35]],
].map(tiles=>tiles.map(([x,z,id])=>[16*x,16*z,id]));
const ground={33:2106,34:2107,35:2110,36:2112,37:2114,38:2116};
const samples={
  33:{wall:[29,41],roof:[18,29],window:[13,34],trunk:[13,34],tree:[12,8]},
  34:{wall:[5,12],roof:[8,4],window:[7,12],yellow:[14,25],wheel:[10,31]},
  35:{wall:[5,13],roof:[24,1],post:[4,15]},
  36:{wall:[1,12],roof:[11,0],door:[23,19]},
  37:{silo:[6,1],cap:[3,3]},
  38:{yard:[26,1],barrier:[48,7],feed:[30,5]},
};
const terrainMask=(x,y,{width,rgba})=>{
  const [r,g,b]=rgba.subarray((y*width+x)*4,(y*width+x)*4+3);
  return Math.max(r,g,b)>21;
};

function farmParts(tiles){
  const parts=[];
  for(const [x,z,id] of tiles){
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
      x0:x+x0,y0,z0:z+z0,x1:x+x1,y1,z1:z+z1,bottom:true});
    const roof=(x0,z0,x1,z1,eaves,ridge,axis,mid)=>parts.push({kind:'gable',name:`${id}-roof`,
      x0:x+x0,x1:x+x1,z0:z+z0,z1:z+z1,axis,m:mid+(axis==='z'?x:z),eaves,ridge,bottom:true});
    const ring=(name,cx,cz,profile,count)=>parts.push({kind:'loft',name:`${id}-${name}`,
      rings:profile.map(([y,r])=>Array.from({length:count},(_,i)=>{
        const a=i/count*2*Math.PI;
        return [x+cx+r*Math.cos(a),y,z+cz+r*Math.sin(a)];
      }))});
    if(id===33||id===34){
      const [x0,x1]=id===33?[5.05,16]:[0,9.3];
      box('wall',x0,0,5,x1,10.8,13.3);
      roof(x0-.05,4.76,x1+.05,13.54,10.8,15.64,'x',9.15);
      for(const depth of [5,13.3])for(let u=x0+1.05;u<x1-1.6;u+=2.95)
        box('window',u,4.45,depth-.06,u+1.3,7.15,depth+.06);
      if(id===33){
        box('trunk',2.4,0,3.8,3.15,16.9,4.55);
        const crown=[[14.6,2.38],[23.25,2.38],[29.8,1.52]];
        ring('tree',2.81,4.22,crown,4);
      }else{
        box('yellow',8.4,1.05,2.4,12.25,3,4.65);
        box('yellow',8.9,3,2.95,10.65,4.6,4.22);
        for(const depth of [2.4,4.65])for(const u of [8.8,11.86]){
          const r=u<10?1.02:.67;
          parts.push({kind:'loft',name:'34-wheel',rings:[depth-.29,depth+.29].map(v=>
            Array.from({length:8},(_,i)=>[x+u+r*Math.cos(i*Math.PI/4),r+r*Math.sin(i*Math.PI/4),z+v]))});
        }
      }
    }else if(id===35){
      for(const [x0,z0,x1,z1,axis] of [[1.03,1.7,7.8,14.7,'z'],[7.8,8.35,15.0,14.7,'x']]){
        box('wall',x0,0,z0,x0+.47,6.6,z1);
        box('wall',x0+.48,0,z1-.53,x1,6.6,z1);
        for(const u of [x0+.62,x1-.43])box('post',u,0,z0,u+.37,6.6,z0+.38);
        roof(x0-.19,z0-.13,x1+.18,z1+.18,6.6,10.42,axis,axis==='z'?(x0+x1)/2:(z0+z1)/2);
      }
    }else if(id===36){
      box('wall',3.3,0,2.25,12.2,8.8,12.12);
      roof(3,2.0,12.55,12.35,8.8,13.06,'z',7.75);
      box('door',5.04,.2,12.1,10.55,5.75,12.18);
    }else if(id===37){
      for(const [u,v,h] of [[6.2,5.2,35.9],[10.55,9.55,31.2]]){
        ring('silo',u,v,[[0,1.96],[.51,2.12],[h-.52,2.12],[h,1.89]],12);
        ring('cap',u,v,[[h,1.89],[h+1.42,.51],[h+1.84,.47]],12);
      }
    }else if(id===38){
      box('yard',1.25,0,1.54,14.7,.29,14.6);
      for(const u of [1.32,14.16])box('barrier',u,.29,1.6,u+.44,1.86,14.6);
      for(const v of [1.6,14.15])box('barrier',1.76,.29,v,14.15,1.86,v+.45);
      for(const v of [4.1,6.24,8.38])box('feed',3.25,.29,v,8.95,1.02,v+.58);
    }
  }
  return parts;
}

function frame(tiles,finished,label=''){
  const ready=tiles.filter(([,,id])=>finished||id<35);
  const materialGround=tiles.map(([x,z,id])=>[x,z,finished||id<35?ground[id]:2022]);
  return {label:label+(finished?'Hotovo':'Stavba'),sources:[...new Set([
    ...materialGround.map(([,,sprite])=>sprite),...ready.map(([,,id])=>ground[id]+(id<35?2:1)),
  ])],materialGround,terrainMask,parts:()=>farmParts(ready),
  material:name=>{
    const [id,part]=name.split('-');
    return {sprite:ground[id]+(Number(id)<35?2:1),rect:[...samples[id][part],2,2]};
  }};
}

const description='Tři nativní půdorysy používají stejné díly v mírném, arktickém a tropickém podnebí. Dům se stromem a traktorem stojí už při založení. Přístřešky, sila a dvůr přibudou s dokončením. Barevné podklady jsou z exportu daného podnebí a materiály budov ze spritů 2108–2117. Výška a neviditelné stěny jsou odvozené z předlohy.';
const frames=layouts.flatMap((tiles,i)=>[true,false].map(done=>frame(tiles,done,`Sestava ${i+1} · `)));
export const FARM_TRACES={
  'industry-9':{category:1,name:'Farma',description,fixedPreview:true,frames},
  'industry-24':{category:1,name:'Tropická farma',description,fixedPreview:true,frames},
};
for(let id=33;id<=38;id++){
  FARM_TRACES[`industry-tile-${id}`]={category:1,name:`Farma · díl ${id}`,description,fixedPreview:true,
    frames:(id<35?[true]:[true,false]).map(done=>frame([[0,0,id]],done))};
}
