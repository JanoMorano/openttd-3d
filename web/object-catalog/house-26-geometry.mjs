// GPL-2.0-only. Primary low courtyard complex from OpenGFX 1500.
// 1571/1573/1575 and 1508–1518 are appearance references, not automatic rotations.
import {authoredMesh} from './authored-mesh.mjs';
import {resizeAuthored} from './authored-proportions.mjs';
export const HOUSE26_NATIVE_STAGES=[0,0,4,4];
export const HOUSE26_PHASES=[
  {name:'Holý pozemek',reference:1500,description:'Nativní stavy 0 a 1 nemají nadzemní komplex; podklad dodává katalog.',referenceNote:'Dokončený sprite 1500 není stavební předlohou pro tyto prázdné stavy.'},
  {name:'Navržené základy dvora',reference:1500,description:'Uspořádání do U a nízké základy dvou předních křídel.',referenceNote:'Autorský mezikrok; nativní stavy 0 a 1 zůstávají prázdné.'},
  {name:'Navržená otevřená konstrukce',reference:1500,description:'Zadní zdivo a dvě nízká křídla kolem úzkého otevřeného dvora.',referenceNote:'Autorská pracovní fáze; nativní stavy 2 a 3 již obsahují hotový komplex.'},
  {name:'Navržené dokončování střech',reference:1500,description:'Ploché střechy předních křídel a část strmé zadní střechy.',referenceNote:'Autorská pracovní fáze, nikoli samostatný herní stav.'},
  {name:'Hotový dvorní komplex',reference:1500,description:'Nízký cihlový komplex do U, úzký dvůr, plochá přední křídla, světlé pásové pilíře a zlatohnědá zadní střecha.',referenceNote:'Primární vzhled 1500; alternativy 1571/1573/1575 a 1508–1518 se nevykládají jako přesná otočení.'},
];
export function buildHouse26Stages(materials){return HOUSE26_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,.60,1]]);
  if(stage===0)return finish(stage,phase.name);
  const construction=stage===1?0:stage;
  const rear=block({x0:.12,z0:.12,x1:.88,z1:.40,floors:1,pitch:.22,bays:[3,1,3,1],stage:construction,kind:'court-rear'});
  const left=block({x0:.12,z0:.40,x1:.36,z1:.88,floors:1,pitch:.15,bays:[1,3,1,3],paint:'brick',stage:construction,kind:'left-wing'});
  const right=block({x0:.64,z0:.40,x1:.88,z1:.88,floors:1,pitch:.15,bays:[1,3,1,3],paint:'brick',stage:construction,kind:'right-wing'});
  box(.36,0,.40,.64,.015,.90,'slab','court-paving');
  if(stage>=2)for(const x of [.335,.635])box(x,.025,.855,x+.03,.195,.895,'trim','cream-strip-column');
  if(stage>=3){
    box(.102,rear,.102,.898,rear+.02,.418,'trim','court-rear-eaves');
    for(let step=0;step<(stage===4?5:3);step++){
      const inset=step*.028,y=rear+.02+step*.04;
      box(.102,y,.102+inset,.898,y+.04,.418-inset,'roof','court-rear-roof-step');
    }
    box(.10,left,.385,.38,left+.03,.90,'roof','left-wing-roof');
    box(.62,right,.385,.90,right+.03,.90,'roof','right-wing-roof');
    for(const [x0,x1,top] of [[.10,.38,left],[.62,.90,right]])box(x0,top+.015,.882,x1,top+.04,.91,'trim','wing-roof-cornice');
  }
  if(stage===4){
    for(const [x0,x1] of [[.19,.27],[.73,.81]]){
      box(x0,.025,.874,x1,.14,.894,'wood','court-wing-door');
      box(x0-.012,.14,.87,x1+.012,.16,.905,'trim','court-wing-door-lintel');
    }
  }
  return resizeAuthored(finish(stage,phase.name),[.75,1.15,.75]);
});}
