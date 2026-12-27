// GPL-2.0-only. Individually authored small flats, OpenGFX 1430–1432.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE2_PHASES=[
  {name:'Základy',reference:1430,description:'Členitý základ malého činžovního domu a nízké obvodové zdivo.'},
  {name:'Spodní podlaží',reference:1431,description:'Spodní konstrukce a otevřené okenní otvory.',referenceNote:'Autorský mezikrok, nemá vlastní herní sprite.'},
  {name:'Nosná konstrukce',reference:1431,description:'Třípodlažní otevřený skelet, výrazné nárožní pilíře, bez střechy.'},
  {name:'Dokončování',reference:1432,description:'Vyplněná spodní patra, stavba členité valbové střechy.',referenceNote:'Autorský mezikrok, nemá vlastní herní sprite.'},
  {name:'Hotový činžák',reference:1432,description:'Tři podlaží, cihlové pásy, světlá nároží, modrá zapuštěná okna a oranžová valbová střecha.'},
];
export function buildHouse2Stages(materials){return HOUSE2_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,-.012,0],[1,.9,1]]);
  const top=block({x0:.1,z0:.1,x1:.9,z1:.9,floors:3,pitch:.16,bays:[4,4,4,4],stage,kind:'flats'});
  // Four broad shallow corner projections give the stock sprite its articulated silhouette.
  for(const x of [.085,.82])for(const z of [.085,.82])box(x,.025,z,x+.095,Math.max(.09,top),z+.095,'trim','corner-pier');
  if(stage>=3){
    box(.075,top,.075,.925,top+.025,.925,'trim','eaves');
    for(let step=0;step<5;step++){
      const inset=step*.068;
      box(.075+inset,top+.025+step*.037,.075+inset,.925-inset,top+.062+step*.037,.925-inset,'roof','hip-roof-step');
    }
    box(.43,top+.21,.43,.57,top+.235,.57,'roof','roof-ridge');
    box(.64,top+.13,.30,.71,top+.27,.37,'wall','chimney');
  }
  if(stage===4){box(.435,.025,.898,.565,.19,.914,'dark','entrance');box(.42,.19,.89,.58,.215,.93,'trim','entrance-lintel');}
  return finish(stage,phase.name);
});}
