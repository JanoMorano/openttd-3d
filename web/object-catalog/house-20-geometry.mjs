// GPL-2.0-only. OpenGFX stadium quadrants form one manually authored 2×2 stadium.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE20_NATIVE_STAGES=[0,4,4,4];
const interpretation='Celý stadion 2×2. Hloubka tribun a skryté strany jsou autorský prostorový výklad. Statická textura diváků pochází ze severního spritu stadionu.';
export const HOUSE20_PHASES=[
  {name:'Samotné hřiště',reference:1483,description:'Nativní stav 0 nemá nadzemní tribuny; zachováno pouze hřiště a jeho ploché bílé značení.',referenceNote:'1483 je reference dokončené tribuny; hřiště pochází ze čtyř podkladových spritů 1479–1482.'},
  {name:'Spodní konstrukce tribun',reference:1483,description:'Patky, sloupy a první betonové stupně dvou tribun.',referenceNote:'Autorský mezikrok; původní hra má pouze nepřítomnou nebo dokončenou tribunu. '+interpretation},
  {name:'Nosná konstrukce tribun',reference:1483,description:'Cihelné stěny, čtyři přístupy a stupňovité betonové nosné desky.',referenceNote:'Autorský mezikrok bez samostatného nativního stavebního spritu. '+interpretation},
  {name:'Sedadla a římsy',reference:1483,description:'Osazené řady lavic, cihelné římsy a světlé lemy tribun.',referenceNote:'Autorský mezikrok bez samostatného nativního stavebního spritu. '+interpretation},
  {name:'Celý stadion',reference:1483,description:'Fotbalové hřiště se dvěma brankami, dvě vysoké tribuny s diváky a dvě nízké cihelné strany.',referenceNote:interpretation},
];

export function buildHouse20Stages(materials){return HOUSE20_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[2,.60,2]]);
  // The field crosses both tile seams. All native-state-0 modules use the field- prefix.
  box(.36,0,.50,1.60,.012,1.35,'grass','field-pitch');
  const line=(x0,z0,x1,z1,kind)=>box(x0,.013,z0,x1,.019,z1,'white',kind);
  const goals=[.41,1.55];
  for(const z of [.55,1.30])line(.41,z-.009,1.55,z+.009,'field-touchline');
  for(const x of goals)line(x-.009,.55,x+.009,1.30,'field-goalline');
  line(.976,.55,.994,1.30,'field-halfway-line');
  line(.974,.909,.996,.931,'field-centre-spot');
  for(let x=-6;x<=6;x++)for(let z=-6;z<=6;z++)if(x*x+z*z<=36&&x*x+z*z>=23)line(.985+(x-.5)*.024,.92+(z-.5)*.024,.985+(x+.5)*.024,.92+(z+.5)*.024,'field-centre-circle');
  for(const [goal,edge] of [[.41,.61],[1.55,1.36]]){
    for(const z of [.735,1.05])line(Math.min(goal,edge),z-.009,Math.max(goal,edge),z+.009,'field-penalty-area');
    line(edge-.009,.735,edge+.009,1.05,'field-penalty-area');
  }
  if(stage===0)return finish(stage,phase.name);

  // The two high stands follow the far x and z edges, with a break at the far corner.
  function stand(alongZ){
    function b(x0,y0,z0,x1,y1,z1,material,kind){
      const a=.56+.66*x0,b=.56+.66*x1;
      if(alongZ)box(.11+.73*z0,y0,a,.11+.73*z1,y1,b,material,kind);
      else box(a,y0,.13+.98*z0,b,y1,.13+.98*z1,material,kind);
    }
    const height=stage===1?.18:.36,rows=stage===1?3:6;
    b(.05,0,.04,1.95,.025,.40,'foundation','stadium-stand-foundation');
    for(const x of [.08,.50,1,1.50,1.88])b(x,.025,.045,x+.035,height,.08,'brick','stadium-back-pier');
    for(const [x0,x1] of [[.08,.47],[.55,.97],[1.035,1.455],[1.535,1.92]])b(x0,.025,.045,x1,height-.025,.07,'brick','stadium-back-wall');
    for(const x of [.05,1.925])b(x,.025,.07,x+.025,height,.39,'brick','stadium-end-wall');
    for(let row=0;row<rows;row++){
      const z1=.395-row*.055,z0=z1-.055,y=.075+row*.05;
      b(.09,y-.027,z0,1.91,y,z1,stage>=3&&row===0?'trim':'slab','stadium-tier');
      for(const x of [.12,.98,1.84])b(x,.025,z0+.012,x+.03,y-.027,z0+.04,'slab','stadium-tier-support');
      if(stage>=3){
        b(.09,y,z0,.17,y+.014,z1,'trim','stadium-tier-edge');
        for(let section=0;section<4;section++){
          const x=.21+section*.41;
          b(x,y,z0+.012,x+.32,y+.014,z1-.008,'wood','stadium-seat-row');
          if(stage===4)b(x+.012,y+.014,z0+.014,x+.308,y+.047,z1-.012,'crowd','stadium-crowd');
        }
      }
    }
    if(stage>=3){
      b(.075,.335,.045,1.925,.402,.08,'dark','stadium-ridge-fascia');
      b(.065,.402,.035,1.935,.419,.105,'redroof','stadium-canopy');
      b(.085,.388,.088,1.915,.402,.11,'trim','stadium-back-parapet');
    }
  }
  stand(false);
  stand(true);

  // The two near walls are lower. Openings interrupt the outer brick face.
  for(const alongZ of [false,true]){
    const wall=(a,y0,d0,b,y1,d1,material,kind)=>alongZ?box(d0,y0,a,d1,y1,b,material,kind):box(a,y0,d0,b,y1,d1,material,kind);
    const start=alongZ?.24:.30,top=stage===1?.09:.20,lintel=stage===1?.056:.122;
    const [doorA,doorB]=alongZ?[.35,.47]:[.44,.56];
    for(const [a,b] of [[start,doorA],[doorB,1.36],[1.49,1.83]])wall(a,0,1.866,b,top,1.93,'brick','stadium-front-wall');
    wall(start,lintel,1.79,1.83,top,1.93,'brick','stadium-gate-lintel');
    for(const [a,b] of [[doorA,doorB],[1.36,1.49]]){
      wall(a,0,1.865,b,lintel,1.882,'dark','stadium-gate-recess');
    }
    if(stage>=3)wall(start,top,1.786,1.80,top+.018,1.813,'trim','stadium-front-lip');
  }
  if(stage===4)for(const [i,front] of goals.entries()){
    const back=front+(i===0?-.066:.066),x0=Math.min(front,back),x1=Math.max(front,back);
    for(const z of [.80,1.04]){
      box(front-.006,.019,z,front+.006,.145,z+.01,'goal-white','stadium-goal-post');
      box(x0,.135,z,x1,.145,z+.01,'goal-white','stadium-goal-top-support');
    }
    box(front-.006,.135,.80,front+.006,.147,1.05,'goal-white','stadium-goal-crossbar');
  }
  return finish(stage,phase.name);
});}
