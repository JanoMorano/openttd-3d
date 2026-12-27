// GPL-2.0-only. Joined gray frontage and taller brick rear office, OpenGFX 1476–1478.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE19_PHASES=[
  {name:'Základy kanceláří',reference:1476,description:'Společné základy nižšího předního a vysokého zadního křídla.'},
  {name:'Spodní podlaží',reference:1477,description:'Dvě a tři otevřená podlaží spojených nestejně vysokých hmot.',referenceNote:'Autorský mezikrok bez vlastního nativního spritu.'},
  {name:'Plný skelet',reference:1477,description:'Otevřené třípodlažní přední a šestipodlažní zadní křídlo bez hotových střech.'},
  {name:'Dokončování fasád',reference:1478,description:'Část zapuštěných oken, terasa předního křídla a červená mansarda.',referenceNote:'Autorský mezikrok bez vlastního nativního spritu.'},
  {name:'Hotové kanceláře',reference:1478,description:'Šedé nízké čelo s okrovou terasou před vysokým cihlovým křídlem a červenou mansardou.',referenceNote:'Počty podlaží, skryté fasády a střešní profil jsou ruční interpretace, nikoli jednoznačná rekonstrukce.'},
];
export function buildHouse19Stages(materials){return HOUSE19_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,1.18,1]]),base=.025,pitch=.14;
  const count=n=>stage===0?0:stage===1?Math.ceil(n/2):n,frontTop=base+count(3)*pitch,rearTop=base+count(6)*pitch;
  function wing(z0,z1,floors,family,paint){
    const n=count(floors),top=base+n*pitch,bays=[4,3,4,3];
    box(.08,0,z0,.92,base,z1,'foundation',family+'-foundation');
    function wall(side,a,b,y0,y1,inset,depth,material,kind){
      // The join has no buried facade. The taller wall begins above the lower roof.
      if(family==='office-front'&&side===2)return;
      if(family==='office-rear'&&side===0){y0=Math.max(y0,frontTop);if(y1<=y0)return;}
      if(side===0)box(.08+a*.84,y0,z1-inset-depth,.08+b*.84,y1,z1-inset,material,kind);
      if(side===1)box(.92-inset-depth,y0,z0+a*(z1-z0),.92-inset,y1,z0+b*(z1-z0),material,kind);
      if(side===2)box(.08+a*.84,y0,z0+inset,.08+b*.84,y1,z0+inset+depth,material,kind);
      if(side===3)box(.08+inset,y0,z0+a*(z1-z0),.08+inset+depth,y1,z0+b*(z1-z0),material,kind);
    }
    for(let side=0;side<4;side++){
      if(!n){wall(side,0,1,base,.08,0,.035,'foundation',family+'-foundation-wall');continue;}
      for(let bay=0;bay<=bays[side];bay++){
        const u=bay/bays[side];wall(side,Math.max(0,u-.036),Math.min(1,u+.036),base,top,0,.035,paint,family+'-column');
      }
      for(let level=0;level<=n;level++)wall(side,0,1,Math.max(base,base+level*pitch-.035),Math.max(base+.001,base+level*pitch),0,.035,paint,family+'-band');
      for(let level=0;level<n;level++)for(let bay=0;bay<bays[side];bay++)if(stage===4||(stage===3&&level<n-1)){
        if(family==='office-front'&&side===0&&level===0&&bay===1)continue;
        wall(side,bay/bays[side]+.036,(bay+1)/bays[side]-.036,base+level*pitch+.004,base+(level+1)*pitch-.035,.032,.009,'glass',family==='office-rear'&&side===0?'office-rear-front-glass':family+'-glass');
      }
    }
    for(let level=1;level<n;level++)box(.115,base+level*pitch-.012,z0+.035,.885,base+level*pitch,z1-.035,'slab',family+'-slab');
  }
  wing(.48,.92,3,'office-front','wall');wing(.08,.50,6,'office-rear','brick');
  if(stage>=1){
    for(const x of [.08,.29,.50,.71,.90])box(x,base,.908,x+.02,frontTop,.932,'trim','office-front-pilaster');
    for(const x of [.08,.90])box(x,base,.065,x+.02,rearTop,.09,'brick','office-rear-corner-pier');
  }
  if(stage>=3){
    box(.065,frontTop,.49,.935,frontTop+.020,.935,'trim','office-terrace-cornice');
    box(.085,frontTop+.020,.505,.915,frontTop+.032,.915,'wood','office-terrace-deck');
    box(.065,frontTop+.020,.915,.935,frontTop+.087,.935,'wood','office-terrace-parapet');
    for(const x of [.065,.915])box(x,frontTop+.020,.505,x+.020,frontTop+.087,.915,'wood','office-terrace-parapet');
    box(.065,frontTop+.087,.915,.935,frontTop+.098,.935,'trim','office-terrace-cap');
    for(const x of [.065,.915])box(x,frontTop+.087,.505,x+.020,frontTop+.098,.915,'trim','office-terrace-cap');
    box(.32,base,.875,.46,.131,.885,'dark','office-entrance-recess');
    box(.315,.131,.895,.465,.15,.94,'trim','office-entrance-lintel');
    if(stage===4){box(.345,base,.891,.355,.131,.905,'trim','office-entrance-mullion');box(.36,.07,.904,.369,.082,.91,'trim','office-door-handle');}
    box(.065,rearTop,.065,.935,rearTop+.023,.515,'brick','office-rear-cornice');
    // Steep broad steps represent the red mansard as a volume with a flat ridge cap.
    for(let step=0;step<6;step++)box(.065+step*.026,rearTop+.023+step*.025,.065+step*.021,.935-step*.026,rearTop+.048+step*.025,.515-step*.021,'redroof','office-mansard-step');
    box(.22,rearTop+.173,.19,.78,rearTop+.19,.39,'roof','office-mansard-ridge');
    if(stage===4)for(const x of [.26,.64]){
      box(x,rearTop+.035,.487,x+.10,rearTop+.11,.526,'brick','office-roof-dormer');
      box(x+.016,rearTop+.052,.522,x+.084,rearTop+.093,.533,'glass','office-roof-dormer-glass');
      box(x-.008,rearTop+.11,.477,x+.108,rearTop+.127,.537,'redroof','office-roof-dormer-cap');
    }
  }
  return finish(stage,phase.name);
});}
