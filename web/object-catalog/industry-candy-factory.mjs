// GPL-2.0-only. The 2 × 2 peppermint-shaped factory in Toyland.
const plants=[[[0,0],[32,0],[16,32]],[[0,0],[0,32],[32,16]]];
const quadrants=[[0,0],[16,0],[0,16],[16,16]];
const buildSprites=[0,4677,4679,4678],doneSprites=[0,4683,4685,4684],midSprites=[0,4680,4682,4681];
const stageSources=[[],midSprites,doneSprites];
const labels=['Holá zem','Rozestavěno · obal','Hotovo'];
const swatches=[null,
  {portal:[4681,6,14],pole:[4681,50,37],wrapper:[4680,20,20],peppermint:[4681,35,7]},
  {portal:[4684,6,7],pole:[4684,50,30],peppermint:[4684,35,0]}];

function factoryParts(x,z,stage,quarter){
  if(stage===0)return [];
  const parts=[];
  const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name,x0:x+x0,x1:x+x1,
    y0,y1,z0:z+z0,z1:z+z1,bottom:true});
  const profile=[[0,15.2],[15.2,15.5],[24.4,15.45],[31,14.4],[36.2,12.25],[39.8,8.35],[41.4,3.8],[41.7,.45]];
  const rings=profile.map(([y,r])=>{
    const start=quarter===undefined?0:[Math.PI,-Math.PI/2,Math.PI/2,0][quarter];
    const n=quarter===undefined?24:7;
    const ring=Array.from({length:n},(_,i)=>{
      const a=start+i*Math.PI/12;
      return [x+16+r*Math.cos(a),y,z+16+r*Math.sin(a)];
    });
    if(quarter!==undefined)ring.push([x+16,y,z+16]);
    return ring;
  });
  parts.push({kind:'loft',name:'peppermint',rings});
  const corners=[[4.1,4.1],[27.9,4.1],[4.1,27.9],[27.9,27.9]];
  for(const [i,[u,v]] of corners.entries()){
    if(quarter!==undefined&&i!==quarter)continue;
    box('pole',u-.31,0,v-.31,u+.31,35.8,v+.31);
  }
  if(quarter===undefined||quarter===3)
    box('portal',18.5,0,27.1,25.9,12.2,30.05);
  if(stage===1){
    if(quarter===undefined||quarter===1)box('wrapper',29.9,0,1.15,31.75,17.55,16);
    if(quarter===undefined||quarter===3){
      box('wrapper',29.9,0,16,31.75,17.55,30.95);
      box('wrapper',16,0,29.9,29.9,17.55,31.71);
    }
    if(quarter===undefined||quarter===2)box('wrapper',.35,0,29.9,16,17.55,31.71);
  }
  return parts;
}

function frame(positions,stage,prefix=''){
  const label=prefix+labels[stage];
  if(!stage)return {label,sources:[2022],materialGround:positions.flatMap(([x,z])=>
    quadrants.map(([a,b])=>[x+a,z+b,2022])),parts:()=>[],
    material:()=>({sprite:2022,rect:[30,10,1,1]})};
  const ids=stageSources[stage];
  return {label,sources:[2022,...ids.filter(Boolean),...(stage===1?buildSprites.filter(Boolean):[])],
    tiles:positions.flatMap(([x,z])=>quadrants.map(([a,b],i)=>({x:x+a,z:z+b,ground:2022,sprite:ids[i]}))),
    parts:()=>positions.flatMap(([x,z])=>factoryParts(x,z,stage)),
    samplePixelCells:true,uvDensity:3,swatches:swatches[stage],
    groundMask:(x,y,composite)=>composite.owner(x,y)?.sprite.id===2022};
}

const stages=[2,0,1];
const description='Tři cukrové budovy v každé ze dvou nativních sestav. Bílomodrá spirála je promítnutá z původního spritu na zaoblený objem. Červenobílé tyčky jsou prostorové. Při stavbě je část budovy v modrožlutém obalu, po dokončení se obal odstraní. Zadní plochy jsou odvozené z viditelných částí.';
export const CANDY_FACTORY_TRACES={
  'industry-27':{category:1,name:'Továrna na sladkosti',description,sourceClimate:3,fixedPreview:true,
    frames:plants.flatMap((layout,i)=>stages.map(stage=>frame(layout,stage,`Sestava ${i+1} · `)))},
};
for(let i=0;i<quadrants.length;i++){
  const [x,z]=quadrants[i],id=131+i;
  const bare={label:labels[0],ground:2022};
  const frames=i===0?[bare]:stages.map(stage=>{
    if(!stage)return bare;
    const layers=quadrants.flatMap(([a,b],j)=>stageSources[stage][j]?[[stageSources[stage][j],a-x,b-z]]:[]);
    return {label:labels[stage],ground:2022,components:[{layers,parts:()=>factoryParts(-x,-z,stage,i),
      samplePixelCells:true,uvDensity:3,swatches:swatches[stage]}]};
  });
  CANDY_FACTORY_TRACES[`industry-tile-${id}`]={category:1,name:`Továrna na sladkosti · díl ${id}`,description,
    sourceClimate:3,fixedPreview:true,extraSprites:i?[...midSprites,...doneSprites].filter(Boolean):[],frames};
}
