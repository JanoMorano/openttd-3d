// GPL-2.0-only. The two native Food Processing Plant layouts and four tile families.
const layouts=[
  [[0,0,60],[1,0,60],[2,0,60],[0,1,60],[1,1,60],[2,1,60],
    [0,2,61],[1,2,61],[2,2,63],[0,3,62],[1,3,62],[2,3,63]],
  [[0,0,61],[1,0,60],[2,0,61],[3,0,61],[0,1,62],[1,1,63],[2,1,63],[3,1,63],
    [0,2,60],[1,2,60],[2,2,60],[3,2,60],[0,3,62],[1,3,62]],
];
const source=(tile,stage)=>2188+3*(tile-60)+stage;
const names=['Základy','Nosná konstrukce','Hotovo'];

function tileParts(tile,stage,x,z){
  const parts=[];
  const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${tile}-${name}`,
    x0:x+x0,y0,z0:z+z0,x1:x+x1,y1,z1:z+z1,bottom:true});
  const beam=(name,from,to,width)=>parts.push({kind:'brace',name:`${tile}-${name}`,
    from:[x+from[0],from[1],z+from[2]],to:[x+to[0],to[1],z+to[2]],width});
  const round=(name,cx,cz,bands)=>parts.push({kind:'loft',name:`${tile}-${name}`,
    rings:bands.map(([y,r])=>Array.from({length:12},(_,i)=>{
      const a=i*Math.PI/6;
      return [x+cx+r*Math.cos(a),y,z+cz+r*Math.sin(a)];
    }))});

  if(tile===60){
    if(stage<2)box('paving',0,0,0,16,.09,16);
    if(stage===0){
      box('brick',1,.09,1,2,2.7,13.4);
      box('brick',9.8,.09,14,15,2.45,15);
      box('brick',10.7,.09,8.7,12.5,4.0,10.3);
      for(const depth of [2.4,6.2]){
        for(const column of [1.32,7.65])beam('frame',[column,.1,depth],[column,10.7,depth],.19);
        beam('frame',[1.32,10.7,depth],[7.65,10.7,depth],.2);
        beam('frame',[1.32,2.0,depth],[7.65,10.7,depth],.13);
      }
    }else{
      const roof=stage===2;
      if(roof){
        box('brick',.4,0,.4,15.6,17.1,15.6);
        parts.push({kind:'gable',name:'60-roof',axis:'z',m:x+8,x0:x+.25,x1:x+15.75,
          z0:z+.25,z1:z+15.75,eaves:17.1,ridge:27.5,bottom:true});
        for(const depth of [3.4,6.7,10,13.3]){
          beam('roof',[.3,17.15,depth],[8,27.56,depth],.12);
          beam('roof',[15.7,17.15,depth],[8,27.56,depth],.12);
        }
        for(const side of [.38,15.6])for(const offset of [2.25,5.55,8.85,12.15])
          box('opening',side-.025,6.8,offset,side+.04,12.0,offset+1.9);
        box('opening',5.3,.25,15.59,10.7,8.25,15.66);
      }else{
        for(const side of [.5,14.4]){
          box('brick',side,.09,.5,side+1.1,5.2,15.5);
          box('brick',side,12,.5,side+1.1,17,15.5);
          for(const depth of [1,5,9,13.7])box('brick',side,5.2,depth,side+1.1,12,depth+1);
        }
        for(const depth of [.5,14.4]){
          box('brick',1.6,.09,depth,14.4,5.2,depth+1.1);
          box('brick',1.6,12,depth,14.4,17,depth+1.1);
          beam('frame',[1.4,16.9,depth],[8,25.9,depth],.4);
          beam('frame',[8,25.9,depth],[14.5,16.9,depth],.4);
        }
      }
    }
  }
  if(tile===61){
    box('paving',0,0,0,16,.09,16);
    if(stage===0){
      box('brick',1,.09,1.1,2.1,3.8,14.6);
      box('brick',2.1,.09,1.1,13.9,3.1,2.2);
      box('brick',10.5,.09,11.8,14.5,2.3,14.4);
    }else if(stage===1){
      box('brick',.8,.09,1.15,2,25.4,14.85);
      box('brick',2,.09,1.15,13.8,13.7,2.2);
      box('brick',2,.09,13.8,14.25,14.4,14.85);
      for(const depth of [5.4,10.2]){
        for(const column of [5.45,11.25])beam('frame',[column,.1,depth],[column,13.7,depth],.18);
        beam('frame',[5.45,13.7,depth],[11.25,13.7,depth],.19);
      }
      box('pallet',11.4,.11,11.8,15.45,1.7,15.1);
    }else{
      box('brick',.8,.09,1.05,6.7,25.4,14.95);
      box('brick',6.7,.09,6.45,14.7,14.8,14.95);
      box('roof',.65,25.4,.9,6.85,26.35,15.1);
      box('roof',6.6,14.8,6.29,14.88,15.78,15.1);
      box('chimney',10.8,15.76,8.1,12.15,35.65,9.45);
      box('chimney',10.59,35.05,7.91,12.34,36.03,9.64);
      box('opening',2.5,1.0,14.95,5.34,9.1,15.01);
      for(const depth of [2.45,5.5,8.55,11.6])box('opening',6.69,16.6,depth,6.75,22.0,depth+1.52);
      box('opening',9.15,5.8,14.95,11,10.9,15.01);
    }
  }
  if(tile===62){
    const cx=8,cz=8;
    if(stage===0)round('blue',cx,cz,[[0,3.13],[4.4,3.23],[4.4,2.68],[.34,2.68]]);
    else{
      round('blue',cx,cz,[[0,3.15],[6.75,3.23]]);
      round('silver',cx,cz,[[6.75,3.23],[14.3,3.23]]);
      round('blue',cx,cz,[[14.3,3.23],[20.7,3.23]]);
      round('silver',cx,cz,[[20.7,3.23],[28.8,3.23]]);
      round('blue',cx,cz,[[28.8,3.23],[35.3,3.23],[36.0,2.65]]);
      if(stage===2){
        for(const dz of [7.6,8.4])beam('ladder',[11.25,.25,dz],[11.25,36.0,dz],.12);
        for(let y=2.2;y<35.5;y+=2.55)beam('ladder',[11.25,y,7.6],[11.25,y,8.4],.09);
      }
    }
  }
  if(tile===63){
    box('paving',0,0,0,16,.1,16);
    if(stage>0){
      box('wall',.45,.1,.45,1.27,3,15.32);
      box('wall',1.27,.1,.45,15.31,3,1.3);
      box('wall',1.27,.1,14.53,15.3,3,15.32);
      box('wall',14.52,.1,1.3,15.31,3,5.8);
      box('wall',14.52,.1,10.5,15.31,3,14.53);
    }
    if(stage===2)for(const [sx,sz,h] of [[5,5.85,.58],[7.2,7.1,1.11],[6.1,8.58,.64],[8.95,6.18,.54]])
      box('load',sx,.1,sz,sx+.8,h,sz+.72);
  }
  return parts;
}

const patches={
  2188:{brick:[28,38],paving:[26,21],frame:[29,11]},
  2189:{brick:[57,25],paving:[30,27],frame:[41,4]},
  2190:{brick:[11,29],roof:[20,20],opening:[20,40]},
  2191:{brick:[33,1],paving:[50,22]},
  2192:{brick:[51,18],paving:[14,40],frame:[36,33],pallet:[49,32]},
  2193:{brick:[27,49],paving:[46,40],roof:[30,6],chimney:[36,6],opening:[21,20]},
  2194:{blue:[19,7]},
  2195:{blue:[4,1],silver:[16,15]},
  2196:{blue:[4,1],silver:[14,15],ladder:[11,21]},
  2197:{paving:[32,13]},
  2198:{paving:[23,14],wall:[52,13]},
  2199:{paving:[37,14],wall:[31,27],load:[28,12,1,1]},
};

function frame(layout,stage,label){
  const ids=[...new Set(layout.map(([,,tile])=>tile))].sort();
  return {label:`${label}${names[stage]}`,sources:[2022,...ids.map(tile=>source(tile,stage))],
    materialGround:layout.map(([x,z])=>[16*z,16*x,2022]),
    parts:()=>layout.flatMap(([x,z,tile])=>tileParts(tile,stage,16*z,16*x)),
    material(name){
      const [tile,role]=name.split('-'),sprite=source(Number(tile),stage);
      const [x,y,width=3,height=2]=patches[sprite][role];
      return {sprite,rect:[x,y,width,height]};
    }};
}

const stages=[2,1,0];
const description='Dvě nativní sestavy potravinářského závodu. Prostorové díly zachycují zděnou halu s modrou střechou, provoz s komínem, pásované silo a ohrazený dvůr. Tři stavební stavy používají vlastní podklady 2188–2199. Zakryté stěny přebírají materiál z viditelných ploch.';
export const FOOD_PLANT_TRACES={
  'industry-13':{category:1,name:'Potravinářský závod',description,fixedPreview:true,
    frames:layouts.flatMap((layout,i)=>stages.map(stage=>frame(layout,stage,`Sestava ${i===0?'A':'B'} · `)))},
  ...Object.fromEntries([60,61,62,63].map((id,i)=>[`industry-tile-${id}`,{
    category:1,name:`Potravinářský závod · ${['hala','provoz','silo','dvůr'][i]}`,description,fixedPreview:true,
    frames:stages.map(stage=>frame([[0,0,id]],stage,'')),
  }])),
};
