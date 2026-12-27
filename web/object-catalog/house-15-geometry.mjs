// GPL-2.0-only. Tall cream block and brick front wing, OpenGFX 1464–1466.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE15_PHASES=[
  {name:'Základy spojených domů',reference:1464,description:'Společný základ vysokého zadního bloku a nízkého předního křídla.'},
  {name:'Spodní polovina stavby',reference:1465,description:'Tři podlaží světlého bloku a přízemí cihlového křídla.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Vysoká a nízká konstrukce',reference:1465,description:'Šest světlých podlaží vzadu a dvě cihlová podlaží vpředu, otevřená okna bez střech.'},
  {name:'Dokončování obou křídel',reference:1466,description:'Částečné zasklení, tmavá plochá střecha vysokého bloku a rozestavěná červená sedlová střecha.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Hotový spojený dům',reference:1466,description:'Světlý šestipodlažní zadní blok a dvoupodlažní cihlové průčelí se strmou červenou střechou.',referenceNote:'Původní orientace 1466; zakryté fasády a střešní profily jsou autorská adaptace.'},
];
export function buildHouse15Stages(materials){return HOUSE15_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,1.6,1]]),base=.025,pitch=.208;
  const high=block({x0:.10,z0:.02,x1:.98,z1:.52,floors:6,pitch,bays:[5,3,5,3],paint:'wall',stage,kind:'high'});
  const wing=block({x0:.09,z0:.52,x1:.96,z1:.93,floors:2,pitch:.38,bays:[4,2,4,2],paint:'brick',stage,kind:'wing'});
  if(stage>0){
    const floors=stage===1?3:6;
    for(let level=1;level<=floors;level++){
      const y=base+level*pitch;
      for(const z of [.009,.509])box(.09,y-.015,z,.99,y+.003,z+.022,'trim','high-floor-ledge');
      for(const x of [.089,.969])box(x,y-.015,.031,x+.022,y+.003,.509,'trim','high-floor-ledge');
    }
    for(const x of [.085,.935])box(x,base,.918,x+.03,wing,.948,'brick','wing-front-pier');
  }
  if(stage>=3){
    box(.085,high,.009,.99,high+.025,.535,'roof','high-roof');
    for(const z of [.009,.51])box(.085,high+.025,z,.99,high+.08,z+.025,'trim','high-parapet');
    for(const x of [.085,.965])box(x,high+.025,.034,x+.025,high+.08,.51,'trim','high-parapet');
    box(.075,wing,.502,.975,wing+.022,.95,'brick','wing-eaves');
    for(let step=0;step<(stage===4?6:3);step++){
      const inset=step*.038,y=wing+.022+step*.06;
      box(.085,y,.502+inset,.975,y+.06,.95-inset,'redroof','wing-roof-step');
      box(.961,y,.52+inset,.982,y+.06,.932-inset,'brick','wing-gable-step');
    }
  }
  if(stage===4){
    box(.23,base,.917,.35,.175,.937,'dark','wing-door');
    box(.215,.175,.912,.365,.20,.957,'trim','wing-door-lintel');
    box(.215,0,.93,.365,base,.985,'foundation','wing-door-step');
  }
  return finish(stage,phase.name);
});}
