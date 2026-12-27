// GPL-2.0-only. Authored brick office study from OpenGFX 1458–1460.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE13_PHASES=[
  {name:'Základy kanceláří',reference:1458,description:'Čtvercová základová deska a nízké obvodové zdivo.'},
  {name:'Spodní dvě podlaží',reference:1459,description:'Cihlové pilíře a šedé rohové rámy spodních podlaží.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Třípodlažní konstrukce',reference:1459,description:'Tři otevřená podlaží se stropy, pilíři a okenními parapety.'},
  {name:'Dokončování kanceláří',reference:1460,description:'Zasklená spodní podlaží, plochá tmavá střecha a šedá atika.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Hotové cihlové kanceláře',reference:1460,description:'Třípodlažní cihlový blok, vystouplý šedý rám, zapuštěná okna a tmavá plochá střecha.',referenceNote:'Zadní fasády jsou prostorová autorská adaptace viditelné předlohy.'},
];
export function buildHouse13Stages(materials){return HOUSE13_PHASES.map((phase,stage)=>{
  const {box,block,finish}=authoredMesh(materials,[[0,0,0],[1,.72,1]]),base=.025,pitch=.17;
  const top=block({x0:.12,z0:.12,x1:.88,z1:.88,floors:3,pitch,bays:[2,2,2,2],stage,kind:'office'}),floors=stage===0?0:stage===1?2:3;
  if(stage>0){
    for(const x of [.108,.857])for(const z of [.108,.857])box(x,base,z,x+.035,top+.012,z+.035,'trim','office-corner-pier');
    for(let level=0;level<floors;level++){
      const y=base+level*pitch;
      // Brick sill panels reduce the clear window height without closing the bay.
      for(const z of [.12,.845])box(.12,y+.004,z,.88,y+.055,z+.035,'wall','office-brick-sill');
      for(const x of [.12,.845])box(x,y+.004,.12,x+.035,y+.055,.88,'wall','office-brick-sill');
    }
    for(let level=1;level<=floors;level++){
      const y=base+level*pitch;
      for(const z of [.108,.875])box(.108,y-.016,z,.892,y+.004,z+.017,'trim','office-floor-ledge');
      for(const x of [.108,.875])box(x,y-.016,.125,x+.017,y+.004,.875,'trim','office-floor-ledge');
    }
  }
  if(stage>=3){
    box(.108,top,.108,.892,top+.025,.892,'roof','office-roof');
    for(const z of [.105,.87])box(.105,top+.025,z,.895,top+.075,z+.025,'trim','office-parapet');
    for(const x of [.105,.87])box(x,top+.025,.13,x+.025,top+.075,.87,'trim','office-parapet');
  }
  if(stage===4){
    box(.25,base,.873,.36,.165,.895,'dark','office-door');
    box(.235,.165,.87,.375,.19,.91,'trim','office-door-lintel');
    box(.235,0,.88,.375,base,.94,'foundation','office-door-step');
  }
  return finish(stage,phase.name);
});}
