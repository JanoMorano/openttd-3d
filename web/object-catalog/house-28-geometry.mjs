// GPL-2.0-only. Authored curtain wall and volumetric fire stairs from OpenGFX 1531/1533/1535.
import {authoredMesh} from './authored-mesh.mjs';
import {resizeAuthored} from './authored-proportions.mjs';
export const HOUSE28_NATIVE_STAGES=[0,2,4,4];
export const HOUSE28_PHASES=[
  {reference:1531,name:'Vyvýšená podnož kanceláří',description:'Zvýšená čtvercová podnož na betonových pilířích s nízkým obvodovým lemem.',referenceNote:'Nativní 1531 má vyvýšenou podnož; nejde o prázdný základový stav.'},
  {reference:1533,name:'Spodní rám a první schody',description:'Pět podlaží tenkého nosného rámu a čtyři střídavá vnější schodišťová ramena.',referenceNote:'Autorovaný mezikrok podle konstrukční předlohy 1533.'},
  {reference:1533,name:'Plný skelet s požárním schodištěm',description:'Devět otevřených podlaží a osm skutečných schodišťových ramen s podestami mimo fasádu.',referenceNote:'Nativní 1533 již obsahuje červené vnější schodiště; není odloženo až do hotového stavu.'},
  {reference:1535,name:'Osazování modré fasády',description:'Spodní pásy modrých oken jsou osazené, horní část lehkého pláště zůstává otevřená.',referenceNote:'Autorovaný mezikrok podle hotového spritu 1535.'},
  {reference:1535,name:'Hotová věž s vnějším schodištěm',description:'Úzká vysoká modrá kancelářská věž s tenkými šedými sloupky, zvýšenou podnoží a červeným prostorovým klikatým schodištěm.',referenceNote:'Viditelný plášť a schodiště podle 1535; zakryté strany a přesné rozměry schodů jsou adaptace.'},
];
export function buildHouse28Stages(materials){return HOUSE28_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,1.78,1]]),x0=.09,x1=.96,z0=.24,z1=.80,base=.28,pitch=.15;
  // Foot centres coincide in the source views of the foundation and the finished tower.
  const feet=[[.285,.887],[.660,.824],[.914,.727],[.906,.469],[.914,.273],[.906,.145]];
  for(const [i,[x,z]] of feet.entries()){
    const dx=i<3?.09:.0675,dz=i<3?.09:.072;
    box(x-dx,0,z-dz,Math.min(x+dx,.995),.22,z+dz,'trim','podium-support');
  }
  for(const z of [.27,.60])box(.14,0,z,.25,.22,z+.09,'trim','podium-support');
  box(.055,.22,.19,.995,.25,.89,'trim','podium-platform');
  for(const z of [.19,.865])box(.055,.25,z,.995,.30,z+.025,'white','podium-parapet');
  for(const x of [.055,.970])box(x,.25,.215,x+.025,.30,.865,'white','podium-parapet');
  const floors=stage===0?0:stage===1?5:9,top=base+floors*pitch,open=stage<3;
  const frameZ0=z0-(open?.02:0),frameZ1=z1-(open?.02:0);
  function face(side,a,b,y0,y1,inset,depth,paint,kind){
    if(side===0)box(x0+a*(x1-x0),y0,frameZ1-inset-depth,x0+b*(x1-x0),y1,frameZ1-inset,paint,kind);
    if(side===1)box(x1-inset-depth,y0,frameZ1-b*(z1-z0),x1-inset,y1,frameZ1-a*(z1-z0),paint,kind);
    if(side===2)box(x1-b*(x1-x0),y0,frameZ0+inset,x1-a*(x1-x0),y1,frameZ0+inset+depth,paint,kind);
    if(side===3)box(x0+inset,y0,frameZ0+a*(z1-z0),x0+inset+depth,y1,frameZ0+b*(z1-z0),paint,kind);
  }
  if(floors){
    const bays=[5,6,5,6],halfPost=open?.023:.013;
    for(let side=0;side<4;side++){
      // The open frame shows the much darker -Z row through the bays (1533).
      const steel=open&&side===2?'dark':'trim';
      for(let bay=0;bay<=bays[side];bay++){const u=bay/bays[side];face(side,Math.max(0,u-halfPost),Math.min(1,u+halfPost),base,top,0,open?.022:.012,steel,'curtain-mullion');}
      for(let level=0;level<=floors;level++)face(side,0,1,Math.max(base,base+level*pitch-(open?.014:.01)),Math.max(base+.002,base+level*pitch+(open?.004:0)),0,.015,steel,'curtain-floor-band');
      for(let level=0;level<floors;level++)for(let bay=0;bay<bays[side];bay++)if(stage===4||(stage===3&&level<7))face(side,bay/bays[side]+.013,(bay+1)/bays[side]-.013,base+level*pitch+.013,base+(level+1)*pitch-.012,.012,.008,'blue','curtain-blue-pane');
    }
    if(stage>=3)for(let level=0;level<floors;level++){
      box(x0+.015,base+level*pitch,z0+.015,x1-.015,base+level*pitch+.01,z1-.015,'slab','office-floor');
    }
    const flights=stage===1?4:8,stairPitch=.134,stairBase=base+.05;
    for(let flight=0;flight<flights;flight++)for(let step=0;step<7;step++){
      const x=.292+(flight%2?6-step:step)*.064,y=stairBase+flight*stairPitch+(step+1)*stairPitch/7;
      box(x,y-.025,.835,x+.064,y,.965,'brick','external-stair-tread');
      box(x,y+.05,.963,x+.064,y+.078,.975,'brick','external-stair-rail');
      if(step%2===0)box(x+.014,y,.965,x+.021,y+.053,.973,'brick','external-stair-baluster');
    }
    for(let landing=0;landing<=flights;landing++){
      const y=stairBase+landing*stairPitch,x=landing%2?.714:.272;
      box(x,landing===0?.235:y-.018,frameZ1-.005,x+.109,y+.004,.978,'brick','external-stair-landing');
    }
    for(const x of [.313,.736])box(x,.235,.966,x+.034,stairBase+flights*stairPitch+.06,.988,'brick','external-stair-support');
  }
  if(stage>=3){
    box(.08,top,.23,.97,top+.025,.81,'roof','office-flat-roof');
    for(const z of [.225,.795])box(.075,top+.025,z,.975,top+.05,z+.02,'trim','office-roof-rim');
  }
  return resizeAuthored(finish(stage,phase.name),[1,1.39,1],.28,.60);
});}
