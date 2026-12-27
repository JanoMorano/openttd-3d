// GPL-2.0-only. Primary old-house group adapted from OpenGFX 1492.
// 1488/1490/1494 are appearance references, not inferred rotations.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE24_NATIVE_STAGES=[4,4,4,4];
export const HOUSE24_PHASES=[
  {name:'Navržené základy',reference:1492,description:'Základy dvou spojených domů a nízkého bočního přístavku.',referenceNote:'Autorský návrh; všechny nativní stavy 0–3 již obsahují hotovou budovu 1492.'},
  {name:'Navržené spodní zdivo',reference:1492,description:'Otevřená přízemí starých cihlových domů.',referenceNote:'Autorská pracovní fáze, nikoli nativní stav OpenTTD.'},
  {name:'Navržená otevřená konstrukce',reference:1492,description:'Dvě spojené dvoupodlažní hmoty a jednopodlažní přístavek bez střech.',referenceNote:'Autorská pracovní fáze, nikoli nativní stav OpenTTD.'},
  {name:'Navržené zastřešování',reference:1492,description:'Dokončená hlavní střecha a rozestavěný kolmý štít.',referenceNote:'Autorská pracovní fáze, nikoli nativní stav OpenTTD.'},
  {name:'Hotová skupina starých domů',reference:1492,description:'Dvě spojené cihlové budovy s kolmými červenými štíty, zapuštěným vikýřem a nízkým přístavkem.',referenceNote:'Primární vzhled 1492 ve všech nativních stavech; 1488/1490/1494 jsou pouze alternativní předlohy.'},
];
export function buildHouse24Stages(materials){return HOUSE24_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,.78,1]]);
  const main=block({x0:.10,z0:.12,x1:.65,z1:.60,floors:2,pitch:.18,bays:[3,2,3,2],stage,kind:'old-main'});
  const cross=block({x0:.25,z0:.57,x1:.65,z1:.92,floors:2,pitch:.15,bays:[2,2,2,2],stage,kind:'old-cross'});
  const annex=block({x0:.65,z0:.60,x1:.90,z1:.87,floors:1,pitch:.16,bays:[1,2,1,2],paint:'brick',stage,kind:'annex'});
  if(stage>=3){
    box(.082,main,.102,.668,main+.022,.618,'trim','old-main-eaves');
    box(.232,cross,.552,.668,cross+.022,.938,'trim','old-cross-eaves');
    box(.632,annex,.582,.918,annex+.02,.888,'trim','annex-eaves');
    for(let step=0;step<5;step++){
      const inset=step*.045;box(.082,main+.022+step*.045,.102+inset,.668,main+.067+step*.045,.618-inset,'redroof','old-main-roof-step');
    }
    for(let step=0;step<(stage===4?5:3);step++){
      const inset=step*.035,y=cross+.022+step*.043;
      box(.232+inset,y,.552,.668-inset,y+.043,.938,'redroof','old-cross-roof-step');
      box(.25+inset,y,.918,.65-inset,y+.043,.944,'wall','old-cross-gable-step');
    }
    for(let step=0;step<3;step++)box(.632,annex+.02+step*.032,.582+step*.04,.918,annex+.052+step*.032,.888-step*.04,'roof','annex-roof');
  }
  if(stage===4){
    // The dormer opening is between separate jambs, below a volumetric roof.
    for(const x of [.18,.315])box(x,.43,.48,x+.025,.59,.623,'wall','dormer-jamb');
    box(.205,.43,.48,.315,.46,.623,'wall','dormer-sill');
    box(.205,.565,.48,.315,.59,.623,'trim','dormer-lintel');
    box(.205,.46,.605,.315,.565,.613,'glass','dormer-window');
    for(let step=0;step<2;step++)box(.17+step*.04,.59+step*.02,.465,.35-step*.04,.61+step*.02,.63,'redroof','dormer-roof-step');
    box(.37,.025,.916,.48,.18,.935,'wood','old-house-door');
    box(.355,.18,.91,.495,.205,.95,'trim','old-house-door-lintel');
    box(.355,0,.92,.495,.025,.97,'foundation','old-house-door-step');
  }
  return finish(stage,phase.name);
});}
