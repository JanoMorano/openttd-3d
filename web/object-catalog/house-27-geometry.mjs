// GPL-2.0-only. Authored recessed brick flats from OpenGFX 1521/1523.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE27_NATIVE_STAGES=[0,2,4,4];
export const HOUSE27_PHASES=[
  {reference:0,name:'Prázdný pozemek',description:'Nativní počáteční stav nemá nadzemní geometrii.',referenceNote:'Zachována nativní absence objektu; podklad přidává společný compiler.'},
  {reference:1521,name:'Spodní podlaží cihlového domu',description:'Tři otevřená podlaží dvou bočních křídel a zadního propojení.',referenceNote:'Autorovaný mezikrok; nativní 1521 již ukazuje vyšší rozestavěný dům.'},
  {reference:1521,name:'Plná výška cihelné konstrukce',description:'Šest podlaží červeného cihelného rámu s prázdnými okenními otvory a stropy.',referenceNote:'Prostorová interpretace nativního 1521, nikoli nízký univerzální skelet.'},
  {reference:1523,name:'Dokončování bytového domu',description:'Spodní okna jsou osazená, horní otvory zůstávají otevřené a ploché střechy jsou položené.',referenceNote:'Autorovaný mezikrok podle hotové předlohy 1523.'},
  {reference:1523,name:'Hotové byty s vpadlým průčelím',description:'Šestipodlažní cihelný dům s modrými zapuštěnými okny, plochými šedými střechami a hlubokým středním zářezem průčelí.',referenceNote:'Viditelné hmoty podle 1523; zadní fasády a hloubka zářezu jsou autorovaná adaptace.'},
];
export function buildHouse27Stages(materials){return HOUSE27_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,-.012,0],[1,1.03,1]]);
  if(stage===0)return finish(stage,phase.name);
  const volumes=[{x0:.10,x1:.44,z0:.10,z1:.90,kind:'left',bays:[2,4,2,4]},{x0:.56,x1:.90,z0:.10,z1:.90,kind:'right',bays:[2,4,2,4]},{x0:.44,x1:.56,z0:.10,z1:.68,kind:'recess',bays:[1,3,1,3]}];
  for(const v of volumes){
    const top=block({...v,floors:6,pitch:.14,paint:'brick',stage});
    if(stage>=3){
      box(v.x0-.008,top,v.z0-.008,v.x1+.008,top+.025,v.z1+.008,'roof',v.kind+'-roof');
      for(const z of [v.z0-.012,v.z1-.008])box(v.x0-.012,top+.025,z,v.x1+.012,top+.06,z+.02,'brick',v.kind+'-parapet');
      for(const x of [v.x0-.012,v.x1-.008])box(x,top+.025,v.z0+.008,x+.02,top+.06,v.z1-.008,'brick',v.kind+'-parapet');
    }
  }
  if(stage===4){
    box(.46,.025,.64,.54,.16,.652,'dark','recess-entrance');
    box(.45,.16,.655,.55,.182,.76,'trim','recess-entrance-canopy');
    box(.45,0,.66,.55,.025,.79,'slab','recess-entrance-step');
  }
  return finish(stage,phase.name);
});}
