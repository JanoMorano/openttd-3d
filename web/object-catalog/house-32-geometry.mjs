// GPL-2.0-only. OpenGFX stadium 2 quadrants 1558–1561 form one manually authored 2×2 stadium.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE32_NATIVE_STAGES=[0,4,4,4];
const interpretation='Celý stadion 2 přes čtyři políčka; skryté stěny, hloubka tribun a zastřešení jsou autorský prostorový výklad. Diváci jsou statické barevné bloky, bez animace palety.';
export const HOUSE32_PHASES=[
  {name:'Samotné hřiště',reference:1558,description:'Nativní stav 0 nemá nadzemní tribuny; zachováno pouze hřiště a jeho ploché bílé značení.',referenceNote:'1558 je reference dokončené tribuny; hřiště pochází ze čtyř podkladových spritů 1554–1557.'},
  {name:'Spodní konstrukce tribun',reference:1558,description:'Patky, sloupy a první betonové stupně obou podélných tribun.',referenceNote:'Autorský mezikrok bez samostatného nativního stavebního spritu. '+interpretation},
  {name:'Nosná konstrukce tribun',reference:1558,description:'Plná výška cihelných stěn a stupňovité betonové desky obou tribun.',referenceNote:'Autorský mezikrok bez samostatného nativního stavebního spritu. '+interpretation},
  {name:'Sedadla a střechy',reference:1558,description:'Osazené lavice, světlá hrana markýzy a protější tašková střecha s otevřenou arkádou.',referenceNote:'Autorský mezikrok bez samostatného nativního stavebního spritu. '+interpretation},
  {name:'Celý stadion 2',reference:1558,description:'Ragbyové hřiště se dvěma brankami ve tvaru H a otevřenými konci. Tribuna 1558/1559 s diváky a protější krytá tribuna 1560/1561 tvoří dvě podélné strany.',referenceNote:interpretation},
];

export function buildHouse32Stages(materials){return HOUSE32_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[2,.80,2]]);
  // The field crosses both tile seams. All native-state-0 modules use the field- prefix.
  box(.15,0,.43,1.85,.012,1.57,'grass','field-pitch');
  const line=(x0,z0,x1,z1,kind)=>box(x0,.013,z0,x1,.019,z1,'white',kind);
  const goalLines=[.22,1.78];
  for(const z of [.48,1.52])line(.15,z-.009,1.85,z+.009,'field-touchline');
  for(const x of goalLines)line(x-.009,.48,x+.009,1.52,'field-goalline');
  for(const x of [.15,.56,1,1.44,1.85])line(x-.009,.48,x+.009,1.52,'field-transverse-line');
  if(stage===0)return finish(stage,phase.name);

  // Long stands along the z edges: the open one (1558) keeps the crowd under a white canopy,
  // the covered one (1560) hides its seating under a stepped red tiled roof with dark arcade openings.
  function stand(opposite,covered){
    const b=(x0,y0,z0,x1,y1,z1,material,kind)=>box(x0,y0*1.65,opposite?2-z1:z0,x1,y1*1.65,opposite?2-z0:z1,material,kind);
    const height=stage===1?.18:.36,rows=stage===1?3:6;
    b(.05,0,.04,1.95,.025,.40,'foundation','stadium-stand-foundation');
    for(const x of [.08,.50,1,1.50,1.88])b(x,.025,.045,x+.035,height,.08,'brick','stadium-back-pier');
    for(const [x0,x1] of [[.08,.47],[.55,.97],[1.035,1.455],[1.535,1.92]]){
      b(x0,.025,.045,x1,covered?height*.45:height-.025,.07,'brick','stadium-back-wall');
      if(covered)b(x0,height-.06,.045,x1,height,.08,'brick','stadium-arcade-lintel');
    }
    for(const x of [.05,1.925])b(x,.025,.07,x+.025,height,.39,'brick','stadium-end-wall');
    for(let row=0;row<rows;row++){
      const z1=.395-row*.055,z0=z1-.055,y=.075+row*.05;
      b(.09,y-.027,z0,1.91,y,z1,'slab','stadium-tier');
      for(const x of [.12,.98,1.84])b(x,.025,z0+.012,x+.03,y-.027,z0+.04,'slab','stadium-tier-support');
      if(stage>=3)for(let section=0;section<4;section++){
        const x=.21+section*.41;
        b(x,y,z0+.012,x+.32,y+.014,z1-.008,'wood','stadium-seat-row');
        if(stage===4&&!covered)b(x+.012,y+.014,z0+.014,x+.308,y+.047,z1-.012,'crowd','stadium-crowd');
      }
    }
    if(stage>=3&&!covered){
      for(const x of [.12,.55,.98,1.41,1.84])b(x,.36,.052,x+.022,.435,.074,'trim','stadium-canopy-post');
      b(.075,.424,.035,1.925,.442,.175,'brick','stadium-canopy');
      b(.065,.442,.030,1.935,.454,.055,'trim','stadium-canopy-edge');
      b(.065,.425,.165,1.935,.437,.185,'trim','stadium-canopy-edge');
      b(.085,.36,.080,1.915,.375,.094,'trim','stadium-back-parapet');
    }
    if(stage>=3&&covered){
      for(let step=0;step<4;step++)b(.06,.40-step*.04,.035+step*.095,1.94,.418-step*.04,.045+(step+1)*.095,'redroof','stadium-tiled-roof-step');
      b(.06,.418,.03,1.94,.43,.14,'redroof','stadium-tiled-ridge');
      for(const x of [.12,.55,.98,1.41,1.84])b(x,.25,.395,x+.022,.29,.415,'dark','stadium-roof-post');
    }
  }
  // Each pair of sprites continues along x across the seam, with open ends behind the goals.
  stand(false,false);
  stand(true,true);
  if(stage===4)for(const x of goalLines){
    const z0=.82,z1=1.18;
    for(const z of [z0,z1])box(x-.009,.019,z-.009,x+.009,.56,z+.009,'goal-white','stadium-goal-post');
    box(x-.009,.21,z0,x+.009,.225,z1,'goal-white','stadium-goal-crossbar');
  }
  return finish(stage,phase.name);
});}
