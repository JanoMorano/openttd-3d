// GPL-2.0-only. Volumetric catalog interpretation of statue sprite 1454.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE9_PHASES=[
  {name:'Holý pozemek',reference:1454,description:'Nativní stav 0 nemá sochu; pouze holý podklad.'},
  {name:'Připravená plocha',reference:1454,description:'Nativní stav 1 má dokončenou dlažbu, ale žádný nadzemní objekt.'},
  {name:'Kamenný podstavec',reference:1454,description:'Stupňovaný podstavec jako navržený mezikrok.',referenceNote:'Autorská fáze; původní hra nemá samostatný stavební sprite.'},
  {name:'Osazování sochy',reference:1454,description:'Podstavec a základ figury.',referenceNote:'Autorská fáze; původní hra nemá samostatný stavební sprite.'},
  {name:'Hotová socha',reference:1454,description:'Tmavá blokově zjednodušená postava na světlém kamenném soklu.'},
];
export function buildHouse9Stages(materials){return HOUSE9_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,.9,1]]);
  if(stage>=2){
    box(.25,0,.25,.75,.055,.75,'foundation','plinth-step');
    box(.29,.055,.29,.71,.105,.71,'wall','plinth-step');
    box(.34,.105,.34,.66,.27,.66,'trim','pedestal');
    box(.31,.27,.31,.69,.31,.69,'wall','pedestal-cap');
  }
  if(stage>=3){
    box(.40,.31,.45,.47,.50,.54,'dark','figure-leg');
    box(.52,.31,.45,.59,.50,.54,'dark','figure-leg');
    box(.40,.49,.43,.59,.65,.56,'dark','figure-torso');
  }
  if(stage===4){
    box(.45,.65,.44,.54,.75,.54,'dark','figure-head');
    box(.42,.745,.425,.56,.77,.555,'dark','figure-hat');
    box(.35,.53,.44,.415,.63,.52,'dark','figure-arm');
    box(.58,.57,.44,.66,.64,.52,'dark','figure-arm');
    box(.64,.60,.44,.73,.655,.52,'dark','figure-hand');
  }
  return finish(stage,phase.name);
});}
