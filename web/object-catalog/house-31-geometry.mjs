// GPL-2.0-only. Low brick theater and entrance foyer, OpenGFX 1553.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE31_NATIVE_STAGES=[0,4,4,4];
export const HOUSE31_PHASES=[
  {name:'Holý pozemek divadla',reference:1553,description:'Nativní stav 0 je bez divadla; původní podklad dodává katalog.',referenceNote:'1553 je hotová předloha, nikoli sprite rozestavěného divadla.'},
  {name:'Navržené základy sálu',reference:1553,description:'Základy širokého sálu a nízkého vstupního foyer.',referenceNote:'Autorský mezikrok; nativní stav 1 již obsahuje celé divadlo.'},
  {name:'Navržená otevřená konstrukce',reference:1553,description:'Otevřené nosné konstrukce sálu a předního foyer bez střech.',referenceNote:'Autorská pracovní fáze, nikoli samostatný nativní stav.'},
  {name:'Navržené dokončování divadla',reference:1553,description:'Cihlové uzavření spodní části sálu, střecha a široký světlý pás nad vstupy.',referenceNote:'Autorská pracovní fáze; nativní stavy 1–3 používají hotový sprite.'},
  {name:'Hotové cihlové divadlo',reference:1553,description:'Nízký široký cihlový sál, úzká horní okna, velká plochá tmavá střecha a nižší vstupní foyer se světlým pásem.',referenceNote:'Původní viditelná silueta 1553; zakryté fasády a konstrukční členění jsou adaptace.'},
];
export function buildHouse31Stages(materials){return HOUSE31_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,.55,1]]);
  if(stage===0)return finish(stage,phase.name);
  const construction=stage===1?0:stage;
  const hall=block({x0:.12,z0:.10,x1:.90,z1:.76,floors:2,pitch:.17,bays:[4,3,4,3],stage:construction,kind:'theater-hall'});
  const foyer=block({x0:.12,z0:.76,x1:.90,z1:.92,floors:1,pitch:.15,bays:[4,1,4,1],stage:construction,kind:'theater-foyer'});
  if(stage>=3){
    // Opaque lower hall walls leave true recessed clerestory openings above.
    for(const z of [.10,.725])box(.12,.025,z,.90,.255,z+.035,'wall','theater-brick-infill');
    for(const x of [.12,.865])box(x,.025,.10,x+.035,.255,.76,'wall','theater-brick-infill');
    box(.10,hall,.08,.92,hall+.025,.78,'roof','theater-hall-roof');
    for(const z of [.08,.76])box(.10,hall+.025,z,.92,hall+.06,z+.02,'trim','theater-parapet');
    for(const x of [.10,.90])box(x,hall+.025,.10,x+.02,hall+.06,.76,'trim','theater-parapet');
    box(.095,foyer,.745,.925,foyer+.03,.95,'trim','theater-foyer-canopy');
    for(const x of [.12,.36,.64,.88])box(x,.025,.902,x+.02,foyer,.94,'trim','theater-entry-pier');
  }
  if(stage===4){
    for(const x of [.20,.70]){
      box(x,.025,.908,x+.10,.145,.926,'dark','theater-entry-door');
      box(x-.012,0,.92,x+.112,.025,.975,'foundation','theater-entry-step');
    }
    box(.38,.105,.937,.62,.14,.948,'trim','theater-box-office-band');
  }
  return finish(stage,phase.name);
});}
