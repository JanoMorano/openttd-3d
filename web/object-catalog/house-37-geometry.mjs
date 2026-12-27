// GPL-2.0-only. Small grey cottage with a red tiled roof in a garden, OpenGFX 1567.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE37_NATIVE_STAGES=[0,4,4,4];
export const HOUSE37_PHASES=[
  {name:'Holá zahrada',reference:1567,description:'Nativní stav 0 nemá dům; zahradní podklad 1566 dodává katalog.',referenceNote:'1567 je hotová předloha, nikoli sprite prázdného pozemku.'},
  {name:'Navržené základy domku',reference:1567,description:'Nízké obvodové základy malého obdélníkového domku uprostřed zahrady.',referenceNote:'Autorský mezikrok; nativní stav 1 již obsahuje hotový dům.'},
  {name:'Navržené otevřené zdivo',reference:1567,description:'Šedé nosné zdivo s otevřenými okenními otvory a stropem.',referenceNote:'Autorská pracovní fáze, nikoli samostatný nativní stav.'},
  {name:'Navržené pokládání střechy',reference:1567,description:'Spodní dvě řady červenohnědé sedlové střechy a šedé štíty.',referenceNote:'Autorská pracovní fáze; nativní stavy 1–3 používají hotový dům.'},
  {name:'Hotový domek v zahradě',reference:1567,description:'Malý šedý domek, sedlová červenohnědá střecha, komín, dřevěné dveře a okna po obvodu.',referenceNote:'Primární silueta 1567; zadní fasáda a zahrada kolem domu jsou autorská adaptace.'},
];
export function buildHouse37Stages(materials,phases=HOUSE37_PHASES){return phases.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,.62,1]]);
  if(stage===0)return finish(stage,phase.name);
  const top=block({x0:.24,z0:.30,x1:.76,z1:.70,floors:1,pitch:.19,bays:[3,2,3,2],stage:stage===1?0:stage,kind:'garden-cottage'});
  if(stage>=3){
    box(.22,top,.28,.78,top+.02,.72,'trim','garden-cottage-eaves');
    for(let step=0;step<(stage===4?4:2);step++){
      const inset=step*.05,y=top+.02+step*.05;
      box(.22,y,.28+inset,.78,y+.05,.72-inset,'roof','garden-cottage-roof-step');
      for(const x of [.236,.746])box(x,y,.30+inset,x+.018,y+.05,.70-inset,'wall','garden-cottage-gable-step');
    }
  }
  if(stage===4){
    box(.60,top,.44,.66,.56,.50,'wall','garden-cottage-chimney');
    box(.592,.545,.432,.668,.575,.508,'dark','garden-cottage-chimney-cap');
    box(.44,.025,.69,.52,.16,.708,'wood','garden-cottage-door');
    box(.425,.16,.685,.535,.18,.725,'trim','garden-cottage-door-lintel');
    box(.425,0,.70,.535,.025,.76,'foundation','garden-cottage-door-step');
  }
  return finish(stage,phase.name);
});}
