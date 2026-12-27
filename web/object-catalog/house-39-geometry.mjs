// GPL-2.0-only. White cinema with a tall glazed foyer block and a low dark hall, OpenGFX 4405.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE39_NATIVE_STAGES=[0,4,4,4];
export const HOUSE39_PHASES=[
  {name:'Holý pozemek kina',reference:4405,description:'Nativní stav 0 nemá kino; betonový podklad 4404 dodává katalog.',referenceNote:'4405 je hotová předloha, nikoli sprite rozestavěného kina.'},
  {name:'Navržené základy sálu a foyer',reference:4405,description:'Základy nízkého zadního sálu a vyššího předního foyer.',referenceNote:'Autorský mezikrok; nativní stav 1 již obsahuje celé kino.'},
  {name:'Navržená otevřená konstrukce',reference:4405,description:'Otevřené nosné rámy obou hmot bez zasklení a střech.',referenceNote:'Autorská pracovní fáze, nikoli samostatný nativní stav.'},
  {name:'Navržené dokončování kina',reference:4405,description:'Střechy, stupňovitý štít nad vstupem a spodní zasklení foyer.',referenceNote:'Autorská pracovní fáze; nativní stavy 1–3 používají hotový sprite.'},
  {name:'Hotové kino',reference:4405,description:'Světlý přední blok s vysokými svislými okny a stupňovitou atikou, tmavá plochá střecha zadního sálu, markýza a tři vstupy.',referenceNote:'Viditelná silueta 4405; zaoblená atika je nahrazena stupni a zadní fasády jsou adaptace.'},
];
export function buildHouse39Stages(materials){return HOUSE39_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,.95,1]]);
  if(stage===0)return finish(stage,phase.name);
  const construction=stage===1?0:stage;
  const hall=block({x0:.14,z0:.10,x1:.86,z1:.60,floors:2,pitch:.20,bays:[3,2,3,2],stage:construction,kind:'cinema-hall'});
  const front=block({x0:.10,z0:.60,x1:.90,z1:.92,floors:3,pitch:.21,bays:[5,1,5,1],stage:construction,kind:'cinema-front'});
  if(stage>=3){
    box(.12,hall,.08,.88,hall+.025,.62,'roof','cinema-hall-roof');
    box(.08,front,.58,.92,front+.025,.94,'roof','cinema-front-roof');
    for(let step=0;step<3;step++)box(.08+step*.12,front+.025+step*.03,.58,.92-step*.12,front+.055+step*.03,.94,'wall','cinema-parapet-step');
    box(.06,.24,.90,.94,.27,.97,'trim','cinema-marquee');
  }
  if(stage===4){
    for(const x of [.22,.42,.62])box(x,.025,.905,x+.14,.21,.925,'dark','cinema-entry-door');
    box(.30,front-.10,.925,.70,front-.03,.935,'dark','cinema-sign');
    box(.15,0,.92,.85,.025,.97,'foundation','cinema-entry-step');
  }
  return finish(stage,phase.name);
});}
