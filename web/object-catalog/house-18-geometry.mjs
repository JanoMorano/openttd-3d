// GPL-2.0-only. Manually authored low warehouse, OpenGFX 1473–1475.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE18_PHASES=[
  {name:'Základy skladu',reference:1473,description:'Obvodový základ širokého jednopodlažního skladu.'},
  {name:'Spodní rám',reference:1474,description:'Spodní část otevřeného rámu a zárubně nakládacího otvoru.',referenceNote:'Autorský mezikrok bez vlastního nativního spritu.'},
  {name:'Nosný rám',reference:1474,description:'Plná výška otevřené konstrukce se samostatným horním pásem oken.'},
  {name:'Zakrytí skladu',reference:1475,description:'Dřevěné stěny, první horní okna a široká šedá střecha.',referenceNote:'Autorský mezikrok bez vlastního nativního spritu.'},
  {name:'Hotový sklad',reference:1475,description:'Nízký hnědý sklad, pás drobných horních oken, posuvná vrata, valbová střecha s vyvýšeným hřebenem a vikýřem.',referenceNote:'Hloubka, skryté stěny a vikýř jsou autorskou prostorovou interpretací spritu.'},
];
export function buildHouse18Stages(materials){return HOUSE18_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,.8,1]]),lo=.08,hi=.92,base=.025,top=stage===0?.08:stage===1?.20:.38;
  box(lo,0,lo,hi,base,hi,'foundation','warehouse-foundation');
  function wall(side,a,b,y0,y1,inset,depth,material,kind){
    if(side===0)box(a,y0,hi-inset-depth,b,y1,hi-inset,material,kind);
    if(side===1)box(hi-inset-depth,y0,a,hi-inset,y1,b,material,kind);
    if(side===2)box(a,y0,lo+inset,b,y1,lo+inset+depth,material,kind);
    if(side===3)box(lo+inset,y0,a,lo+inset+depth,y1,b,material,kind);
  }
  for(let side=0;side<4;side++){
    if(stage===0){wall(side,lo,hi,base,top,0,.03,'foundation','warehouse-foundation-wall');continue;}
    for(let bay=0;bay<=6;bay++){
      if(side===0&&bay===3)continue;
      const u=lo+bay*.14;wall(side,Math.max(lo,u-.013),Math.min(hi,u+.013),base,top,0,.032,'wood','warehouse-post');
    }
    wall(side,lo,hi,top-.022,top,0,.032,'wood','warehouse-upper-beam');
    if(stage>=2)wall(side,lo,hi,.274,.298,0,.032,'wood','warehouse-window-sill');
    if(stage>=3)for(let bay=0;bay<6;bay++){
      const a=lo+bay*.14+.013,b=a+.114,door=side===0&&(bay===2||bay===3);
      if(!door)wall(side,a,b,base,.274,.004,.024,'wood','warehouse-lower-panel');
      if(stage===4||side<2)wall(side,a,b,.300,.358,.025,.009,'glass','warehouse-upper-glass');
    }
  }
  if(stage>=2){
    for(const x of [.347,.627])box(x,base,.875,x+.026,.298,.925,'wood','warehouse-door-jamb');
    box(.347,.274,.875,.653,.302,.925,'wood','warehouse-door-lintel');
  }
  if(stage>=3){
    box(.36,base,.856,.64,.273,.866,'dark','warehouse-door-recess');
    box(.35,.295,.925,.73,.308,.94,'dark','warehouse-door-track');
    for(let panel=0;panel<(stage===4?2:1);panel++){
      const x=.36+panel*.14;
      box(x,.029,.878,x+.135,.271,.892,'wood','warehouse-loading-door');
      for(let slat=0;slat<5;slat++)box(x+.006+slat*.026,.033,.892,x+.014+slat*.026,.267,.900,'wood','warehouse-door-slat');
    }
    box(.05,top,.05,.95,top+.022,.95,'roof','warehouse-eaves');
    for(let step=0;step<5;step++){
      const inset=step*.064;
      box(.05+inset,top+.022+step*.034,.05+inset,.95-inset,top+.056+step*.034,.95-inset,'roof','warehouse-hip-step');
    }
    box(.40,top+.19,.28,.60,top+.245,.72,'roof','warehouse-ridge');
    box(.59,top+.10,.18,.73,top+.20,.34,'wood','warehouse-dormer');
    if(stage===4)box(.614,top+.127,.172,.706,top+.175,.183,'glass','warehouse-dormer-glass');
    box(.575,top+.20,.165,.745,top+.22,.35,'roof','warehouse-dormer-cap');
  }
  return finish(stage,phase.name);
});}
