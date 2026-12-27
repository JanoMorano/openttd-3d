// GPL-2.0-only. Primary townhouse orientation follows OpenGFX 1444–1446.
// Alternative sprites 1502/1504/1506 are references, not an inferred rotation.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE6_PHASES=[
  {name:'Základy řadového domu',reference:1444,description:'Obdélníkové základy a nízké obvodové zdivo.'},
  {name:'Přízemí',reference:1445,description:'První podlaží s otevřenými okenními a dveřními otvory.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Dvě podlaží zdiva',reference:1445,description:'Dvě cihlová podlaží, světlý přední štít a otevřená konstrukce bez střechy.'},
  {name:'Dokončování střechy',reference:1446,description:'Zasklené přízemí, světlý štít a spodní část oranžové sedlové střechy.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Hotový řadový dům',reference:1446,description:'Malý dvoupodlažní cihlový dům, světlé průčelí, strmá oranžová střecha, okna a dveře.',referenceNote:'Primární orientace 1446; alternativy 1502/1504/1506 nejsou přesným otočením této autorské geometrie.'},
];
export function buildHouse6Stages(materials){return HOUSE6_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,-.012,0],[1,.75,1]]);
  const top=block({x0:.14,z0:.21,x1:.86,z1:.79,floors:2,pitch:.16,bays:[3,2,3,2],stage,kind:'townhouse'});
  if(stage>=1){
    // Cream structural framing keeps the original openings physically open.
    for(const z of [.21,.50,.79])box(.856,.025,Math.max(.21,z-.022),.868,top,Math.min(.79,z+.022),'trim','gable-end-column');
    for(let level=0;level<=(stage===1?1:2);level++){
      const y=.025+level*.16;box(.856,Math.max(.025,y-.038),.21,.868,Math.max(.026,y),.79,'trim','gable-end-band');
    }
  }
  if(stage>=3){
    box(.12,top,.19,.88,top+.02,.81,'trim','townhouse-eaves');
    for(let step=0;step<(stage===4?6:3);step++){
      const inset=step*.048,y=top+.02+step*.045;
      box(.115,y,.175+inset,.885,y+.045,.825-inset,'roof','townhouse-roof-step');
      box(.865,y,.195+inset,.89,y+.045,.805-inset,'trim','gable-end-step');
    }
  }
  if(stage===4){
    box(.866,.025,.575,.882,.155,.69,'dark','front-door');
    box(.86,.155,.56,.895,.177,.705,'trim','front-door-lintel');
    box(.866,0,.56,.925,.025,.705,'foundation','front-door-step');
    box(.27,.50,.48,.335,.72,.545,'wall','chimney');
    box(.26,.70,.47,.345,.735,.555,'trim','chimney-cap');
  }
  return finish(stage,phase.name);
});}
