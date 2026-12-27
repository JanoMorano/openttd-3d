// GPL-2.0-only. Connected shop/office volumes adapted from OpenGFX 1461–1463.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE14_PHASES=[
  {name:'Základy obchodního domu',reference:1461,description:'Obdélníkový základ dvou spojených podélných hmot.'},
  {name:'Spodní konstrukce',reference:1462,description:'První dvě podlaží obou cihlových křídel a otevřené přízemí prodejen.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Čtyřpodlažní skelet',reference:1462,description:'Čtyři podlaží zadního bloku a tři podlaží nižší přední části.'},
  {name:'Dokončování střech',reference:1463,description:'Spodní zasklení, světlé čelo a dvě krátké odstupňované střešní hmoty.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Hotový obchodní dům',reference:1463,description:'Cihlové kanceláře s nižším světlým štítem, dvojicí tmavých střech a přízemními výlohami.',referenceNote:'Střechy a zakryté strany jsou prostorová adaptace siluety 1463.'},
];
export function buildHouse14Stages(materials){return HOUSE14_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,1.65,1]]),pitch=.32,base=.025;
  const rear=block({x0:.10,z0:.10,x1:.90,z1:.52,floors:4,pitch,bays:[4,2,4,2],stage,kind:'rear'});
  const front=block({x0:.10,z0:.52,x1:.90,z1:.90,floors:3,pitch,bays:[4,2,4,2],stage,kind:'front'});
  if(stage>0){
    const floors=stage===1?2:3;
    for(const z of [.52,.71,.90])box(.896,base,Math.max(.52,z-.023),.916,front,Math.min(.90,z+.023),'trim','pale-end-column');
    for(let level=1;level<=floors;level++){
      const y=base+level*pitch;box(.896,y-.038,.52,.916,y,.90,'trim','pale-end-band');
    }
    for(const [z,top] of [[.10,rear],[.90,front]])box(.09,top-.02,z-.012,.91,top+.006,z+.012,'trim','office-cornice');
  }
  if(stage>=3){
    box(.085,rear,.085,.915,rear+.02,.535,'trim','rear-eaves');
    box(.085,front,.505,.915,front+.02,.915,'trim','front-eaves');
    for(let step=0;step<3;step++){
      const inset=step*.055;
      box(.085,rear+.02+step*.027,.085+inset,.915,rear+.047+step*.027,.535-inset,'roof','rear-roof-step');
      box(.085,front+.02+step*.04,.505+inset,.915,front+.06+step*.04,.915-inset,'roof','front-roof-step');
      box(.903,front+.02+step*.04,.52+inset,.925,front+.06+step*.04,.90-inset,'trim','pale-gable-step');
    }
  }
  if(stage===4){
    for(const [x0,x1] of [[.14,.35],[.61,.84]]){
      box(x0,.04,.888,x1,.15,.902,'glass','shop-window');
      box(x0-.012,.15,.884,x1+.012,.175,.915,'trim','shop-window-lintel');
    }
    box(.43,base,.888,.56,.18,.908,'dark','shop-door');
    box(.415,.18,.88,.575,.205,.925,'trim','shop-door-lintel');
    box(.415,0,.90,.575,base,.95,'foundation','shop-door-step');
  }
  return finish(stage,phase.name);
});}
