// GPL-2.0-only. Toyland toy factory and sampled poses of the original press cycle.
const layout=[[0,0,147],[16,0,142],[0,16,147],[16,16,143],[0,32,147],[16,32,144],[0,48,146],[16,48,145]];
const stages=[2,0,1],labels=['Holý podklad','Obě věže','Hotovo · lis v klidu'];
const native={142:[4708,4712],143:[4709,4713],144:[4710,4714],145:[4711,4715],146:[0,4716],147:[0,0]};
const cycle=[
  {step:10,clay:9,stamp:0,label:'Příjezd hmoty'},
  {step:23,clay:18,stamp:6,label:'Lis klesá'},
  {step:30,robot:0,stamp:29,label:'Lis dole'},
  {step:47,robot:7,stamp:0,label:'Hotová hračka odjíždí'},
  {step:49,stamp:0,label:'Návrat lisu'},
];
const idle={stamp:0};

function factoryParts(active,stage,offsetX,offsetZ,pose){
  const parts=[];
  if(stage===0)return parts;
  const point=([x,y,z])=>[x-offsetX,y,z-offsetZ];
  const box=(id,name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
    x0:x0-offsetX,x1:x1-offsetX,z0:z0-offsetZ,z1:z1-offsetZ,y0,y1,bottom:true});
  const beam=(id,name,from,to,width)=>parts.push({kind:'brace',name:`${id}-${name}`,
    from:point(from),to:point(to),width});
  function pillar(id,name,x,z,r,bottom,top){
    parts.push({kind:'loft',name:`${id}-${name}`,rings:[bottom,top].map(y=>
      Array.from({length:10},(_,i)=>point([x+r*Math.cos(i*Math.PI/5),y,z+r*Math.sin(i*Math.PI/5)])))});
  }
  function tower(id,x0,z0,x1,z1,top,eaves,rim,occupied){
    if(occupied)box(id,'wall',x0,0,z0,x1,top,z1);
    else{
      box(id,'wall',x0,0,z0,x0+2.35,top,z1);
      box(id,'wall',x1-2.35,0,z0,x1,top,z1);
      box(id,'wall',x0+2.35,10.6,z0,x1-2.35,top,z1);
    }
    for(let y=5.1;y<top-4;y+=6.15){
      for(const x of [x0,x1])for(let z=z0+2.1;z<z1-1.6;z+=3.8)
        if((Math.floor(y/6)+Math.floor(z/3.8))%2===1)box(id,'window',x-.053,y,z,x+.053,y+2.74,z+1.16);
      for(const z of [z0,z1])for(let x=x0+2.6;x<x1-1.58;x+=4.42)
        if(y>11||occupied)box(id,'window',x,y,z-.053,x+1.25,y+2.7,z+.053);
    }
    parts.push({kind:'frustum',name:`${id}-roof`,x0:x0-.57-offsetX,x1:x1+.57-offsetX,
      z0:z0-.51-offsetZ,z1:z1+.51-offsetZ,y0:top,X0:x0+1.27-offsetX,X1:x1-1.27-offsetX,
      Z0:z0+1.31-offsetZ,Z1:z1-1.31-offsetZ,y1:eaves,bottom:true});
    if(occupied){
      box(id,'plate',x0+2.4,eaves,z0+2.24,x1-2.35,rim,z1-2.14);
    }else if(stage===2){
      for(const x of [x0+2.2,x1-2.3])for(let z=z0+2.3;z<z1-1.65;z+=3.05)
        pillar(id,'feed',x,z,.88,eaves-.38,rim);
    }
  }

  if(active.has(142))tower(142,17.4,8.85,30.75,22.95,39.65,52.85,54.15,false);
  if(active.has(145))tower(145,17.16,46.6,30.48,60.9,37.05,49.45,50.35,true);
  if(stage!==2)return parts;
  for(const [id,z] of [[143,23.5],[144,32],[145,41.25]]){
    if(!active.has(id))continue;
    for(let a=z;a<z+8.8;a+=1.36)box(id,'belt',21.72,4.19,a,26.29,4.55,a+1.22);
    for(const x of [22.05,25.9])box(id,'belt',x-.17,0,z+2,x+.17,4.2,z+2.45);
  }
  if(active.has(143)){
    for(const x of [18.5,29.8]){
      pillar(143,'support',x,27.85,1.3,0,2.52);
      pillar(143,'support',x,27.85,.36,2.52,66.1);
      pillar(143,'metal',x,27.85,.65,61.1,69.8);
    }
    beam(143,'metal',[18.5,63.4,27.85],[29.8,63.4,27.85],.28);
    const level=17.7-.41*pose.stamp;
    box(143,'stamp',22.92,level,26.81,25.02,level+2.54,28.91);
    pillar(143,'stamp',23.97,27.86,.22,level+2.54,63.31);
    if(pose.clay!==undefined){
      const z=24+pose.clay*.2144;
      pillar(143,'clay',23.97,z,.9,4.56,6.12);
    }
    if(pose.robot!==undefined){
      const z=27.87+pose.robot*.455;
      box(143,'robot',23.36,4.55,z-.93,24.58,5.82,z+.93);
      box(143,'robot',23.42,5.82,z-.43,24.52,6.6,z+.48);
    }
  }
  if(active.has(146)){
    const centre=[16.05,28.65,54.1],radius=6.9;
    const ring=Array.from({length:17},(_,i)=>{
      const a=i/16*2*Math.PI;
      return [centre[0],centre[1]+13.0*Math.sin(a),centre[2]+radius*Math.cos(a)];
    });
    for(let i=1;i<ring.length;i++)beam(146,'loop',ring[i-1],ring[i],.67);
  }
  return parts;
}

const ink={
  142:{wall:[4708,20,25],window:[4708,14,34],roof:[4708,13,8],feed:[4712,5,6]},
  143:{belt:[4713,50,107],support:[4713,2,54],metal:[4717,35,8],stamp:[4718,12,1],
    clay:[4719,6,1],robot:[4720,3,0]},
  144:{belt:[4713,50,107]},
  145:{wall:[4711,2,28],window:[4711,18,40],roof:[4711,24,0],plate:[4711,26,1],belt:[4713,50,107]},
  146:{loop:[4716,14,3]},
};
function paint(stage,name){
  const [id,part]=name.split('-');
  const [base,x,y]=ink[id][part];
  return {sprite:stage===2&&[4708,4711].includes(base)?base+4:base,
    rect:[x,y+(stage===2&&base===4711?50:0),1,1]};
}

function frame(tiles,stage,x=0,z=0,pose=idle){
  const active=new Set(tiles.map(([,,id])=>id));
  const parts=factoryParts(active,stage,x,z,pose);
  const sourceIds=stage?tiles.map(([,,id])=>native[id][stage-1]).filter(Boolean):[];
  const sources=[...new Set([4675,...sourceIds,...parts.map(({name})=>paint(stage,name).sprite)])];
  const result={label:pose.label?`Cyklus ${pose.step} · ${pose.label}`:labels[stage],sources,
    materialGround:tiles.map(([x,z])=>[x,z,4675]),parts:()=>parts,material:name=>paint(stage,name)};
  if(pose.step!==undefined)result.nativeStep=pose.step;
  return result;
}

const description='Osm nativních dlaždic továrny na hračky. Červená a modrá věž používají materiály ze spritů 4708–4716. Uprostřed jsou pás, pevný rám a svislý lis. Pět vybraných kroků původního cyklu sleduje světle hnědou hmotu, stisk lisu a odjezd hračky ze spritů 4717–4720.';
export const TOY_FACTORY_TRACES={
  'industry-31':{category:1,name:'Továrna na hračky',description,sourceClimate:3,fixedPreview:true,
    extraSprites:[4717,4718,4719,4720],frames:[...stages.map(stage=>frame(layout,stage)),...cycle.map(pose=>frame(layout,2,0,0,pose))]},
};
for(const [x,z,id] of layout.filter((p,i,all)=>all.findIndex(q=>q[2]===p[2])===i)){
  const tile=[[0,0,id]],frames=(id===147?[0]:stages).map(stage=>frame(tile,stage,x,z));
  if(id===143)for(const pose of cycle)frames.push(frame(tile,2,x,z,pose));
  TOY_FACTORY_TRACES[`industry-tile-${id}`]={category:1,name:`Továrna na hračky · díl ${id}`,description,sourceClimate:3,
    fixedPreview:true,extraSprites:[...new Set(frames.flatMap(f=>f.sources))],frames};
}
