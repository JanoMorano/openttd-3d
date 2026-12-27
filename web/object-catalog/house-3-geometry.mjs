// GPL-2.0-only. Authored interpretation of OpenGFX church sprites 1434–1436.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE3_PHASES=[
  {name:'Základy kostela',reference:1434,description:'Křížový půdorys, základy lodi, příčné lodi a střední věže.'},
  {name:'Nízké zdivo',reference:1435,description:'Obvodové pilíře ramen kostela a první část střední věže.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Otevřená konstrukce',reference:1435,description:'Plná výška zdiva a otevřená zvonice bez střech a zasklení.'},
  {name:'Zastřešování',reference:1436,description:'Tmavé sedlové střechy obou lodí a rozestavěná špička věže.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Hotový kostel',reference:1436,description:'Oranžové cihlové lodě, kolmé tmavé střechy, střední zvonice a špičatá věž.'},
];
export function buildHouse3Stages(materials){return HOUSE3_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,-.012,0],[1,1.10,1]]);
  // X is the main nave/ridge: rear-left to front-right in the primary sprite.
  const arms=[
    {x0:.06,z0:.35,x1:.50,z1:.65,kind:'west-nave',axis:0},
    {x0:.75,z0:.35,x1:.94,z1:.65,kind:'east-nave',axis:0},
    {x0:.50,z0:.14,x1:.75,z1:.35,kind:'north-transept',axis:2},
    {x0:.50,z0:.65,x1:.75,z1:.86,kind:'south-transept',axis:2},
  ];
  for(const arm of arms){
    const top=block({...arm,floors:1,pitch:.30,bays:arm.axis===0?[2,1,2,1]:[1,2,1,2],stage});
    if(stage>=3){
      box(arm.x0-.018,top,arm.z0-.018,arm.x1+.018,top+.02,arm.z1+.018,'trim','nave-eaves');
      for(let step=0;step<5;step++){
        const inset=step*.028,x=arm.axis===2?inset:0,z=arm.axis===0?inset:0;
        box(arm.x0-.018+x,top+.02+step*.035,arm.z0-.018+z,arm.x1+.018-x,top+.055+step*.035,arm.z1+.018-z,'roof',arm.axis===0?'nave-roof-step':'transept-roof-step');
      }
    }
  }
  const towerTop=block({x0:.50,z0:.35,x1:.75,z1:.65,floors:2,pitch:.26,bays:[1,1,1,1],stage,kind:'tower'});
  if(stage>=2){
    for(const x of [.50,.71])for(const z of [.35,.61])box(x,towerTop,z,x+.04,.70,z+.04,'wall','belfry-column');
    box(.49,.69,.34,.76,.725,.66,'trim','belfry-cornice');
  }
  if(stage>=3){
    for(let step=0;step<(stage===4?6:3);step++){
      const inset=step*.021;
      box(.485+inset,.725+step*.054,.335+inset,.765-inset,.779+step*.054,.665-inset,'roof','tower-spire-step');
    }
  }
  if(stage===4){
    // Recessed dark bell openings on all four sides; no billboard facade.
    for(const z of [.358,.634])box(.545,.565,z,.705,.68,z+.008,'dark','bell-opening');
    for(const x of [.508,.734])box(x,.565,.405,x+.008,.68,.595,'dark','bell-opening');
    box(.048,.025,.455,.067,.205,.545,'dark','church-door');
    box(.04,.205,.44,.075,.23,.56,'trim','church-door-lintel');
    box(.025,0,.435,.06,.025,.565,'foundation','church-door-step');
  }
  return finish(stage,phase.name);
});}
