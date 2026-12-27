// GPL-2.0-only. The two OpenGFX hotel tiles form one manually authored 1×2 study.
import {authoredMesh} from './authored-mesh.mjs';

const referenceNote='Společný hotel 1×2 z dvojice house7/8; neviditelné fasády a hloubka jsou ruční autorský výklad, nikoli rekonstrukce ze spritu.';
export const HOUSE7_PHASES=[
  {name:'Základy hotelu',reference:1448,description:'Spojené základy hlavní hmoty, pokračování a nízkého křídla přes dva nativní díly.',referenceNote},
  {name:'Spodní patra',reference:1449,description:'Poloviční výška otevřeného hotelového skeletu; navržený mezikrok bez vlastního nativního spritu.',referenceNote},
  {name:'Plný skelet',reference:1449,description:'Čtyřpodlažní otevřená konstrukce a nižší navazující křídlo, bez bazénu a hotových střech.',referenceNote},
  {name:'Dokončování hotelu',reference:1450,description:'Částečně osazená okna, hotová střešní terasa a rozestavěný pavilon; navržený mezikrok.',referenceNote},
  {name:'Hotel s bazénem',reference:1450,description:'Jediný cihlový hotel s šedými pilastry, balkony, střešním bazénem, zábradlím a malým pavilonem.',referenceNote},
];

export function buildHouse7Stages(materials){
  return HOUSE7_PHASES.map((phase,stage)=>{
    // The second native tile is one unit along the sprite's x axis.
    const {box,block,finish}=authoredMesh(materials,[[0,-.012,0],[2,1.65,1]]);
    const pitch=.31,base=.025,floors=stage===0?0:stage===1?2:4,top=base+floors*pitch;
    const rearWindowFaces=[];
    const pair=(axis,back,front)=>{
      const [rear,visible]=axis==='x'?[[4,5,6,7],[3,2,1,0]]:[[20,21,22,23],[16,19,18,17]];
      rearWindowFaces.push([rear.map(i=>back+i),visible.map(i=>front+i)]);
    };
    const wings=[
      {x0:.04,z0:.035,x1:.86,z1:.84,bays:[2,2,2,2],kind:'hotel-main'},
      {x0:1.12,z0:.035,x1:1.96,z1:.84,bays:[2,2,2,2],kind:'hotel-return'},
      {x0:.84,z0:.035,x1:1.14,z1:.60,bays:[1,2,1,2],kind:'hotel-link'},
    ];
    const facade=stage>=3?'trim':'wall';
    for(const wing of wings)block({...wing,floors:4,pitch,base,stage:Math.min(stage,2),paint:facade});
    block({x0:.86,z0:.57,x1:1.12,z1:.77,floors:2,pitch,base,bays:[2,1,2,1],stage,kind:'hotel-low-wing'});
    if(stage===0)return finish(stage,phase.name);
    for(const wing of wings){
      const {x0,z0,x1,z1,bays}=wing;
      for(const x of [x0,(x0+x1)/2-.014,x1-.028])for(const z of [z0,z1-.018])
        box(x,base,z,x+.028,top,z+.018,'trim','hotel-pilaster');
      for(const z of [z0,(z0+z1)/2-.014,z1-.028])for(const x of [x0,x1-.018])
        box(x,base,z,x+.018,top,z+.028,'trim','hotel-pilaster');
      for(let level=1;level<=floors;level++){
        const y=base+level*pitch;
        box(x0,y-.026,z0,x1,y+.003,z0+.018,'trim','hotel-floor-trim');
        box(x0,y-.026,z1-.018,x1,y+.003,z1+.018,'trim','hotel-floor-trim');
        box(x0,y-.026,z0,x0+.018,y+.003,z1,'trim','hotel-floor-trim');
        box(x1-.018,y-.026,z0,x1+.012,y+.003,z1,'trim','hotel-floor-trim');
        if(stage>=3&&(stage===4||level<floors)){
          const lo=y-pitch+.024,hi=y-.044;
          for(let bay=0;bay<bays[0];bay++){
            const xa=x0+(bay+.15)*(x1-x0)/bays[0],xb=x0+(bay+.85)*(x1-x0)/bays[0],rim=(xb-xa)*.14;
            pair('z',box(xa,lo,z0+.022,xb,hi,z0+.032,'wall','hotel-window-surround'),
              box(xa,lo,z1-.032,xb,hi,z1-.022,'wall','hotel-window-surround'));
            pair('z',box(xa+rim,lo+.048,z0+.013,xb-rim,hi-.048,z0+.022,'glass',wing.kind+'-glass'),
              box(xa+rim,lo+.048,z1-.022,xb-rim,hi-.048,z1-.013,'glass',wing.kind+'-glass'));
          }
          for(let bay=0;bay<bays[1];bay++){
            const za=z0+(bay+.15)*(z1-z0)/bays[1],zb=z0+(bay+.85)*(z1-z0)/bays[1],rim=(zb-za)*.14;
            pair('x',box(x0+.022,lo,za,x0+.032,hi,zb,'wall','hotel-window-surround'),
              box(x1-.032,lo,za,x1-.022,hi,zb,'wall','hotel-window-surround'));
            pair('x',box(x0+.013,lo+.048,za+rim,x0+.022,hi-.048,zb-rim,'glass',wing.kind+'-glass'),
              box(x1-.022,lo+.048,za+rim,x1-.013,hi-.048,zb-rim,'glass',wing.kind+'-glass'));
          }
        }
      }
    }

    function railing(x0,z0,x1,z1,y,kind){
      const h=.08,t=.012;
      box(x0,y+h,z0,x1,y+h+t,z0+t,'trim',kind);
      box(x0,y+h,z1-t,x1,y+h+t,z1,'trim',kind);
      box(x0,y+h,z0,x0+t,y+h+t,z1,'trim',kind);
      box(x1-t,y+h,z0,x1,y+h+t,z1,'trim',kind);
      for(let x=x0;x<=x1+.00001;x+=.105){
        box(x,y,z0,Math.min(x+t,x1),y+h,z0+t,'trim',kind);
        box(x,y,z1-t,Math.min(x+t,x1),y+h,z1,'trim',kind);
      }
      for(let z=z0+.105;z<z1-.01;z+=.105){
        box(x0,y,z,x0+t,y+h,z+t,'trim',kind);
        box(x1-t,y,z,x1,y+h,z+t,'trim',kind);
      }
    }
    for(let level=1;level<floors;level++){
      const y=base+level*pitch;
      box(.52,y-.018,.82,.85,y,.91,'slab','hotel-balcony-floor');
      if(stage>=3)railing(.52,.82,.85,.91,y,'hotel-balcony-railing');
    }
    if(stage>=3){
      for(const wing of wings){
        box(wing.x0,top-.012,wing.z0,wing.x1,top+.016,wing.z1,'trim','hotel-roof-cornice');
        box(wing.x0,top+.016,wing.z0,wing.x1,top+.026,wing.z1,'roof',wing.kind+'-roof');
      }
      const wingTop=base+2*pitch;
      box(.86,wingTop,.57,1.12,wingTop+.02,.77,'roof','hotel-low-wing-roof');
      railing(.04,.035,.86,.84,top+.026,'hotel-roof-railing');
      railing(1.12,.035,1.96,.84,top+.026,'hotel-roof-railing');
      railing(.86,.57,1.12,.77,wingTop+.02,'hotel-low-wing-railing');

      box(1.36,top+.027,.37,1.72,top+.036,.70,'dark','hotel-pool-basin');
      box(1.38,top+.037,.39,1.70,top+.041,.68,'water','hotel-pool-water');
      box(1.35,top+.035,.36,1.73,top+.058,.39,'trim','hotel-pool-rim');
      box(1.35,top+.035,.68,1.73,top+.058,.71,'trim','hotel-pool-rim');
      box(1.35,top+.035,.39,1.38,top+.058,.68,'trim','hotel-pool-rim');
      box(1.70,top+.035,.39,1.73,top+.058,.68,'trim','hotel-pool-rim');

      const p0=top+.026,p1=p0+.225;
      for(const x of [.22,.56])for(const z of [.17,.49])box(x,p0,z,x+.025,p1,z+.025,'trim','hotel-pavilion-pilaster');
      for(const y of [p0,p1-.04]){
        box(.22,y,.17,.585,y+.04,.20,'wall','hotel-pavilion-band');
        box(.22,y,.485,.585,y+.04,.515,'wall','hotel-pavilion-band');
        box(.22,y,.20,.25,y+.04,.485,'wall','hotel-pavilion-band');
        box(.555,y,.20,.585,y+.04,.485,'wall','hotel-pavilion-band');
      }
      if(stage===4){
        box(.25,p0+.04,.185,.555,p1-.04,.195,'glass','hotel-pavilion-glass');
        box(.25,p0+.04,.49,.555,p1-.04,.50,'glass','hotel-pavilion-glass');
        box(.235,p0+.04,.20,.245,p1-.04,.485,'glass','hotel-pavilion-glass');
        box(.56,p0+.04,.20,.57,p1-.04,.485,'glass','hotel-pavilion-glass');
        box(.20,p1,.15,.605,p1+.025,.535,'roof','hotel-pavilion-roof');
        for(const x of [.45,.65,.84]){
          box(x,0,.932,x+.012,.70,.944,'trim','hotel-flagpole');
          box(x+.012,.58,.932,x+.065,.70,.944,'glass','hotel-flag');
        }
      }
    }
    return {...finish(stage,phase.name),...(rearWindowFaces.length?{rear_window_faces:rearWindowFaces}:{})};
  });
}
