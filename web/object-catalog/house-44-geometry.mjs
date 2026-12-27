// GPL-2.0-only. Low L-shaped grey flats with a planted flat roof, OpenGFX 4420/4421/4422.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE44_NATIVE_STAGES=[0,2,4,4];
export const HOUSE44_PHASES=[
  {name:'Nízké obvodové zdi',reference:4420,description:'Základová deska a nízké šedé obvodové zdi obou křídel.',referenceNote:'Odpovídá nativnímu stavu 0 (4420); výška zdí je odečtená z předlohy.'},
  {name:'Navržené první podlaží',reference:4421,description:'Jedno otevřené podlaží obou křídel se stropní deskou.',referenceNote:'Autorský mezikrok mezi nativními 4420 a 4421.'},
  {name:'Otevřená konstrukce obou podlaží',reference:4421,description:'Plná výška dvou podlaží s otevřenými okenními otvory.',referenceNote:'Odpovídá nativnímu stavu 1 (4421) bez zasklení a střechy.'},
  {name:'Navržené dokončování bytů',reference:4422,description:'Plochá střecha, atika a spodní zasklení.',referenceNote:'Autorský mezikrok podle hotové předlohy 4422.'},
  {name:'Hotové byty s ozeleněnou střechou',reference:4422,description:'Dvoupodlažní šedý dům do L, zapuštěná okna, olivově zelená plochá střecha, balkon a vstup v rohu.',referenceNote:'Viditelná silueta 4422; rozdělení do dvou křídel a zadní fasády jsou adaptace.'},
];
export const FLATS_WINGS=[{x0:.12,z0:.12,x1:.88,z1:.46,bays:[5,2,5,2],kind:'flats-long'},{x0:.12,z0:.46,x1:.46,z1:.88,bays:[2,3,2,3],kind:'flats-short'}];
export function buildHouse44Stages(materials,phases=HOUSE44_PHASES,finishedRoof='roof'){return phases.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,.55,1]]);
  let top=0;
  for(const w of FLATS_WINGS)top=block({...w,floors:2,pitch:.17,stage});
  if(stage>=3)for(const w of FLATS_WINGS){
    box(w.x0-.01,top,w.z0-.01,w.x1+.01,top+.025,w.z1+.01,stage===4?finishedRoof:'roof',w.kind+'-roof');
    for(const z of [w.z0-.012,w.z1-.008])box(w.x0-.012,top+.025,z,w.x1+.012,top+.05,z+.02,'wall',w.kind+'-parapet');
    for(const x of [w.x0-.012,w.x1-.008])box(x,top+.025,w.z0+.008,x+.02,top+.05,w.z1-.008,'wall',w.kind+'-parapet');
  }
  if(stage===4){
    box(.60,.025,.455,.68,.15,.47,'dark','flats-door');
    box(.585,.15,.45,.695,.17,.50,'trim','flats-door-lintel');
    box(.585,0,.46,.695,.025,.52,'foundation','flats-door-step');
    box(.52,.195,.46,.86,.21,.53,'slab','flats-balcony');
    box(.52,.21,.52,.86,.26,.53,'trim','flats-balcony-rail');
  }
  return finish(stage,phase.name);
});}
