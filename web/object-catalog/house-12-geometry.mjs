// GPL-2.0-only. Second park is a separate planted composition, not recoloured park11.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE12_NATIVE_STAGES=[0,4,4,4];
export const HOUSE12_PHASES=[
  {name:'Holý pozemek',reference:1457,description:'Nativní stav0 bez parkových objektů.'},
  {name:'Úprava trávníku',reference:1457,description:'Členění trávníku a cestičky.',referenceNote:'Autorská fáze; původní park má jediný hotový sprite.'},
  {name:'Nízká výsadba',reference:1457,description:'Keře, mladé stromy a střední živý plot.',referenceNote:'Autorská fáze, ne další nativní sprite.'},
  {name:'Vzrostlé stromy',reference:1457,description:'Vysoký jehličnan a menší podzimně zbarvený strom.',referenceNote:'Autorská fáze, ne další nativní sprite.'},
  {name:'Park se dvěma stromy',reference:1457,description:'Vysoký zadní jehličnan, menší červenohnědý strom a zelená výsadba s cestičkou.'},
];
export function buildHouse12Stages(materials){return HOUSE12_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,1.8,1]]);
  if(stage>=1){
    box(.737,0,.17,.81,.016,.95,'trim','park-path');
    box(.81,0,.17,.98,.016,.24,'trim','park-path');
    if(stage>=2){
      for(const [x,z,h] of [[.32,.42,.37],[.43,.46,.53],[.54,.49,.62],[.59,.58,.43],[.44,.62,.32]])
        box(x,.016,z,x+.13,h*(stage===2?.45:1),z+.19,'leaf','hedge');
      const h=stage===2?.60:1.44,cx=.64,cz=.16;
      box(cx-.025,.016,cz-.025,cx+.025,h*.94,cz+.025,'wood','conifer-trunk');
      for(let level=0;level<7;level++){
        const s=.155-level*.018,y=.045+h*(.14+level*.109);
        box(cx-s,y,cz-s,cx+s,y+h*.145,cz+s,'leaf','conifer-tier');
      }
      box(cx-.021,h*.92,cz-.021,cx+.021,h+.012,cz+.021,'leaf','conifer-tip');
      const y=stage===2?.22:.43,ax=.20,az=.80;
      box(ax-.024,.016,az-.024,ax+.024,y+.02,az+.024,'wood','autumn-trunk');
      for(const [s,dy] of [[.092,-.07],[.11,0],[.086,.075],[.057,.135]])
        box(ax-s,y+dy,az-s,ax+s,y+dy+.09,az+s,'redleaf','autumn-crown');
    }
    if(stage===4){box(.59,.02,.84,.85,.07,.90,'wood','bench-seat');for(const x of [.61,.80])box(x,.016,.85,x+.025,.15,.875,'wood','bench-leg');box(.59,.10,.875,.85,.16,.90,'wood','bench-back');}
  }
  return finish(stage,phase.name);
});}
