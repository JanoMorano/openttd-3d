// GPL-2.0-only. EffectProcs in effectvehicle.cpp define the frame ranges.
const batches=[
  [0,'Kouř z komína',3701,8],
  [1,'Pára lokomotivy',3079,5],
  [2,'Kouř dieselového motoru',3073,6],
  [3,'Elektrické jiskry',3084,6],
  [4,'Kouř po nehodě',2040,5],
  [5,'Velký výbuch',3709,14,'Poslední dva nativní snímky 3723 a 3724 jsou průhledné.'],
  [6,'Kouř při poruše',3737,4],
  [7,'Malý výbuch',3725,12],
  [10,'Kouř při poruše letadla',2040,5],
  [11,'Kouř z měděného dolu',2040,5],
];

const sequence=(start,count)=>Array.from({length:count},(_,i)=>start+i);
const frame=(particle,label)=>({label:`${label} · #${particle}`,particle,sources:[particle]});

export const PARTICLE_TRACES=Object.fromEntries(batches.map(([id,name,first,count,note])=>{
  const frames=sequence(first,count).map((id,i)=>frame(id,`Snímek ${i+1}`));
  return [`effect-${id}`,{
    name,frames,
    ...(id===10?{sourceSprites:frames.map(f=>f.particle)}:{}),
    description:`${count} viditelných nativních snímků. Každá částice má barvu původního pixelu. Souvislé shluky mají silnější střed a částice jsou rozložené v hloubce při zachování čelního obrazu. Všechny snímky mají stejné měřítko a ukotvení kamery.${note?' '+note:''}`,
  }];
}));

PARTICLE_TRACES['effect-9']={
  name:'Bubliny',
  description:'Vznik, stoupání, prasknutí a pohlcení. Odlesky a kapky mají prostorovou hloubku a původní barvy. Všechny snímky mají stejné měřítko a ukotvení kamery. Sprite 4754 je v nativním kódu mezník přechodu.',
  frames:[[4751,3,'Vznik'],[4748,3,'Stoupání'],[4755,3,'Prasknutí'],[4758,5,'Pohlcení']]
    .flatMap(([start,count,label])=>sequence(start,count).map((id,i)=>frame(id,`${label} ${i+1}`))),
};
