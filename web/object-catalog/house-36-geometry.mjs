// GPL-2.0-only. Round glass office tower between two construction masts, OpenGFX 1563/1565.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE36_NATIVE_STAGES=[0,1,1,4];
export const HOUSE36_PHASES=[
  {name:'Holý pozemek kanceláří',reference:1563,description:'Nativní stav 0 nemá nadzemní geometrii; betonový podklad dodává katalog.',referenceNote:'1563 je reference nativních stavů 1–2, nikoli sprite prázdného pozemku.'},
  {name:'Dva stavební stožáry',reference:1563,description:'Dva žluté segmentové stožáry po stranách budoucí věže, zatím bez stavby.',referenceNote:'Odpovídá nativnímu 1563: původní hra v rozestavěném stavu kreslí jen stožáry a beton.'},
  {name:'Navržená spodní polovina věže',reference:1563,description:'Základová deska a čtyři otevřená podlaží kruhové věže mezi stožáry.',referenceNote:'Autorský mezikrok; nativní 1563 věž neobsahuje.'},
  {name:'Navržený otevřený válec s jeřábem',reference:1565,description:'Plná výška devíti podlaží, stropní prstence, spodní zasklení a jeřábové rameno ze stožáru.',referenceNote:'Autorský mezikrok podle dokončené předlohy 1565.'},
  {name:'Hotová kruhová věž kanceláří',reference:1565,description:'Šedá válcová věž s devíti řadami modrých oken, tmavou plochou střechou, dvěma žlutými stožáry a jeřábovým ramenem.',referenceNote:'Viditelná silueta 1565 je válec; stupňovité kruhové řady jsou voxelová adaptace bez zakřivených ploch.'},
];
const rows=12,radius=.315,step=2*radius/rows;
export function buildHouse36Stages(materials){return HOUSE36_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,3.72,1]]);
  if(stage===0)return finish(stage,phase.name);
  const base=.025,pitch=.36,floors=stage===2?4:9,top=base+floors*pitch;
  // The two mast feet project to columns 3 and 33 of 1563/1565.
  for(const [centre,kind] of [[.04,'tower-mast-left'],[.967,'tower-mast-right']])for(let segment=0;segment<3;segment++){
    const width=[.067,.053,.046][segment],y0=segment*1.21,y1=Math.min(3.64,y0+1.23);
    box(centre-width/2,y0,.5-width/2,Math.min(1,centre+width/2),y1,.5+width/2,'wood',kind);
  }
  if(stage===1)return finish(stage,phase.name);
  // Stepped voxel circle: each row is one horizontal slice of the cylinder.
  const slices=[];for(let k=0;k<rows;k++){const z0=.5+(k-rows/2)*step,zc=z0+step/2,half=Math.sqrt(Math.max(0,radius*radius-(zc-.5)**2));slices.push({z0,z1:z0+step,x0:.5-half,x1:.5+half,outer:k===0||k===rows-1});}
  for(const s of slices)box(s.x0-.01,0,s.z0,s.x1+.01,base,s.z1,'foundation','tower-foundation');
  for(const s of slices){
    box(s.x0+.012,base,s.z0,s.x1-.012,top,s.z1,'wall','tower-core');
    for(let level=0;level<=floors;level++)box(s.x0,Math.max(base,base+level*pitch-.052),s.z0,s.x1,base+level*pitch+(level===floors?.012:0),s.z1,stage>=3?'silver':'wall','tower-band');
    for(let level=0;level<floors;level++){
      const glazed=stage===4||(stage===3&&level<5),y0=base+level*pitch+.004,y1=base+(level+1)*pitch-.052;
      if(!glazed)continue;
      box(s.x0+.004,y0,s.z0+.004,s.x0+.012,y1,s.z1-.004,'glass','tower-glass');
      box(s.x1-.012,y0,s.z0+.004,s.x1-.004,y1,s.z1-.004,'glass','tower-glass');
      if(s.outer){const z=s.z0===slices[0].z0?s.z0+.004:s.z1-.012;box(s.x0+.016,y0,z,s.x1-.016,y1,z+.008,'glass','tower-glass');}
    }
  }
  if(stage>=3){
    for(const s of slices)box(s.x0-.006,top+.012,s.z0,s.x1+.006,top+.04,s.z1,'roof','tower-roof');
    for(let step=0;step<7;step++){
      const x=.05+step*.064,y=3.60-step*.038;
      box(x,y-.045,.483,x+.073,y,.516,'dark','tower-crane-jib');
    }
    box(.46,3.29,.47,.53,3.36,.53,'dark','tower-crane-hook');
  }
  if(stage===4){
    box(.455,base,.805,.545,.17,.822,'dark','tower-entry-door');
    box(.44,.17,.80,.56,.19,.84,'trim','tower-entry-canopy');
    box(.44,0,.81,.56,base,.86,'foundation','tower-entry-step');
  }
  return finish(stage,phase.name);
});}
