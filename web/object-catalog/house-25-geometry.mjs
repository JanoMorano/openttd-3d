// GPL-2.0-only. Cream cottage with an orange-brown gable, OpenGFX 1496.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE25_NATIVE_STAGES=[0,4,4,4];
export const HOUSE25_PHASES=[
  {name:'Holý pozemek',reference:1496,description:'Nativní stav 0 nemá nadzemní dům; původní podklad dodává katalog.',referenceNote:'1496 je dokončená předloha, nikoli stavební sprite pro prázdný stav.'},
  {name:'Navržené základy chalupy',reference:1496,description:'Nízké obvodové základy malého obdélníkového domu.',referenceNote:'Autorský mezikrok; nativní stav 1 již obsahuje hotový dům.'},
  {name:'Navržené otevřené přízemí',reference:1496,description:'Světlé nosné zdivo s otevřenými okenními otvory.',referenceNote:'Autorská pracovní fáze, nikoli samostatný nativní stav.'},
  {name:'Navržené pokládání střechy',reference:1496,description:'Část strmé oranžovohnědé střechy a světlého štítu.',referenceNote:'Autorská pracovní fáze; nativní stavy 1–3 používají hotovou budovu.'},
  {name:'Hotová světlá chalupa',reference:1496,description:'Malá světlá chalupa, vysoká sedlová střecha, podkrovní okno, dřevěné dveře a komín.',referenceNote:'Primární silueta 1496; neviditelné fasády jsou autorská adaptace.'},
];
export function buildHouse25Stages(materials){return HOUSE25_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,.70,1]]);
  if(stage===0)return finish(stage,phase.name);
  const top=block({x0:.18,z0:.23,x1:.82,z1:.77,floors:1,pitch:.22,bays:[2,2,2,2],stage:stage===1?0:stage,kind:'cottage'});
  if(stage>=3){
    box(.162,top,.212,.838,top+.02,.788,'trim','cottage-eaves');
    for(let step=0;step<(stage===4?5:3);step++){
      const inset=step*.05,y=top+.02+step*.045;
      box(.162,y,.212+inset,.838,y+.045,.788-inset,'roof','cottage-roof-step');
      box(.816,y,.23+inset,.834,y+.045,.77-inset,'wall','cottage-gable-step');
    }
  }
  if(stage===4){
    box(.31,top,.43,.37,.60,.49,'brick','cottage-chimney');
    box(.302,.585,.422,.378,.615,.498,'dark','cottage-chimney-cap');
    box(.835,.33,.45,.843,.41,.55,'glass','cottage-attic-window');
    for(const z of [.435,.55])box(.839,.32,z,.856,.425,z+.015,'trim','cottage-attic-jamb');
    box(.839,.41,.435,.856,.43,.565,'trim','cottage-attic-lintel');
    box(.57,.025,.765,.65,.18,.783,'wood','cottage-door');
    box(.555,.18,.76,.665,.20,.80,'trim','cottage-door-lintel');
    box(.555,0,.77,.665,.025,.84,'foundation','cottage-door-step');
  }
  return finish(stage,phase.name);
});}
