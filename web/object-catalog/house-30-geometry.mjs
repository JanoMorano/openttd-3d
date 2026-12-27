// GPL-2.0-only. Individually authored ribbed offices, OpenGFX 1541/1543/1545.
import {authoredMesh} from './authored-mesh.mjs';
import {resizeAuthored} from './authored-proportions.mjs';
export const HOUSE30_NATIVE_STAGES=[0,2,4,4];
export const HOUSE30_PHASES=[
  {name:'Rozestavěný sokl a vyčnívající žebra',reference:1541,description:'Vysoký otevřený základ, tmavá deska a samostatné svislé pruty podle první předlohy.'},
  {name:'Spodní část otevřené konstrukce',reference:1543,description:'Postupně rostoucí žebra a podlaží rozšířené střední části.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Plná výška otevřeného rámu',reference:1543,description:'Rozšířený střed, pět otevřených okenních pásů a užší horní věnec bez střechy a zasklení.'},
  {name:'Dokončování kanceláří',reference:1545,description:'Částečně osazené zapuštěné zasklení, plný sokl, horní věnec a tmavá střecha.',referenceNote:'Autorský mezikrok; nemá vlastní nativní sprite.'},
  {name:'Žebrované kanceláře s rozšířeným středem',reference:1545,description:'Pět pásů modrých oken mezi plastickými žebry; užší sokl a koruna, šikmé přechody a zapuštěná tmavá střecha.',referenceNote:'Profil a rytmus vycházejí z 1545; přesné hloubky a odvrácené fasády jsou autorský výklad.'},
];
export function buildHouse30Stages(materials){return HOUSE30_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,1.48,1]]),model=finish(stage,phase.name),mesh=model.parts[0];
  const top=stage===0?.55:stage===1?.85:1.44;
  const profile=[[0,.42],[.27,.42],[.37,.48],[1.16,.48],[1.28,.42],[1.48,.42]];
  function half(y){for(let i=1;i<profile.length;i++)if(y<=profile[i][0]){const [a,x]=profile[i-1],[b,z]=profile[i];return x+(z-x)*(y-a)/(b-a);}return .42;}
  // Closed, piecewise tapered panels retain the compiler's 24 vertices per module.
  // Every side follows the same authored profile, including the unseen facades.
  function panel(side,u0,u1,y0,y1,inset,depth,material,kind,level){
    y1=Math.min(y1,top);if(y1<=y0)return;
    const cuts=[y0,...profile.map(p=>p[0]).filter(y=>y>y0&&y<y1),y1];
    for(let cut=1;cut<cuts.length;cut++){
      const start=mesh.positions.length;
      box(0,cuts[cut-1],0,1,cuts[cut],depth,material,kind);
      for(let i=start;i<start+24;i++){
        const [u,y,v]=mesh.positions[i],h=half(y);let x=(u0+(u1-u0)*u-.5)*2*h,z=h-inset-depth+v;
        for(let turn=0;turn<side;turn++)[x,z]=[z,-x];mesh.positions[i]=[.5+x,y,.5+z];
      }
      for(let face=0;face<6;face++){
        const at=start+face*4,[a,b,c]=mesh.positions.slice(at,at+3),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]);
        const n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]],length=Math.hypot(...n);
        for(let j=0;j<4;j++)mesh.normals[at+j]=n.map(v=>v/length);
      }
      const vertices=mesh.positions.slice(start),module=model.modules.at(-1);
      module.bounds=[0,1].map(end=>[0,1,2].map(k=>Math[end?'max':'min'](...vertices.map(v=>v[k]))));
      module.surface_thickness=depth;if(level!==undefined)module.level=level;
    }
  }
  box(.08,0,.08,.92,.025,.92,'foundation','office30-foundation');
  box(.11,.245,.11,.89,.265,.89,'slab','office30-base-slab');
  for(let side=0;side<4;side++){
    const wall=side%2?'wall-lit':'wall',glass=side%2?'glass-lit':'glass';
    // The first sprite already contains tall open ribs above its lower enclosure.
    panel(side,0,1,.025,stage===0?.22:.27,.022,.025,wall,'office30-plinth');
    for(let bay=0;bay<=6;bay++){
      const u=bay/6;
      panel(side,Math.max(0,u-.014),Math.min(1,u+.014),.025,top,0,.032,'trim',stage===0?'office30-footing':'office30-rib');
    }
    if(stage===0)continue;
    for(let level=0;level<=5;level++){
      const y=.30+level*.196;
      panel(side,0,1,y-.022,y,.024,.025,'trim','office30-spandrel');
      if(level===5)continue;
      for(let bay=0;bay<6;bay++)if(stage===4||(stage===3&&level<3)){
        panel(side,bay/6+.014,(bay+1)/6-.014,y,y+.174,.028,.008,glass,'office30-glass',level);
      }
    }
    panel(side,0,1,1.28,1.40,.014,.035,wall,'office30-crown');
    if(stage>=3)panel(side,0,1,1.40,1.44,0,.025,'trim','office30-parapet');
  }
  if(stage>0)for(let level=1;level<5;level++){
    const y=.30+level*.196;if(y>=top)break;const h=half(y)-.055;
    box(.5-h,y-.018,.5-h,.5+h,y,.5+h,'slab','office30-floor-slab');
  }
  if(stage>=3)box(.105,1.405,.105,.895,1.42,.895,'roof','office30-roof');
  // The far roof corner of 1545 is about 57 native pixels above its foot.
  return resizeAuthored(model,[1,1.25,1]);
});}
