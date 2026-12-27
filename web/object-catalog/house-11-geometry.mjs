// GPL-2.0-only. Individually arranged park with pond, conifer and broad-leaf shrub.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE11_NATIVE_STAGES=[0,4,4,4];
export const HOUSE11_PHASES=[
  {name:'Holý pozemek',reference:1456,description:'Nativní stav0 bez parkových objektů.'},
  {name:'Úprava plochy',reference:1456,description:'Příprava břehu a zelené plochy.',referenceNote:'Navržená fáze; hra používá jediný hotový parkový sprite.'},
  {name:'Výsadba',reference:1456,description:'Jezírko a nízká výsadba.',referenceNote:'Navržená fáze, ne další nativní sprite.'},
  {name:'Dorůstání zeleně',reference:1456,description:'Vzrostlý jehličnan a okolní křoviny.',referenceNote:'Navržená fáze, ne další nativní sprite.'},
  {name:'Park s jezírkem',reference:1456,description:'Modré jezírko, vysoký jehličnan a nižší rozložitá zeleň; zadní části autorované.'},
];
export function buildHouse11Stages(materials){return HOUSE11_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,2.3,1]]);
  if(stage>=1){
    box(.19,0,.20,.87,.018,.83,'grass','pond-bank');
    if(stage>=2){
      box(.32,.018,.29,.76,.025,.72,'water','pond-water');
      box(.25,.018,.40,.82,.025,.61,'water','pond-water');
    }
    const height=stage<2?.13:stage===2?.65:1.67,cx=.19,cz=.19;
    box(cx-.025,.018,cz-.025,cx+.025,.018+height*.94,cz+.025,'wood','conifer-trunk');
    for(let level=0;level<6;level++){
      const size=.175*(1-level*.155),y=.018+height*(.18+level*.125);
      box(cx-size,y,cz-size,cx+size,y+height*.16,cz+size,'leaf','conifer-tier');
    }
    box(cx-.017,.018+height*.91,cz-.017,cx+.017,.018+height,cz+.017,'leaf','conifer-tip');
    if(stage>=2){
      const young=stage===2?.45:1;
      box(.29,.018,.82,.345,1.23*young,.875,'wood','shrub-trunk');
      for(const [x,z,X,Z,y,top] of [[.16,.69,.49,.98,.34,.66],[.13,.71,.46,.97,.59,.91],
        [.22,.73,.46,.95,.84,1.14],[.27,.77,.42,.92,1.07,1.28]])
        box(x,y*young,z,X,top*young,Z,'leaf','broad-leaf-shrub');
    }
    if(stage>=3)for(const [x,z] of [[.82,.58],[.80,.77],[.35,.12]])box(x,.018,z,x+.1,.14,z+.1,'leaf','pond-shrub');
  }
  return finish(stage,phase.name);
});}
