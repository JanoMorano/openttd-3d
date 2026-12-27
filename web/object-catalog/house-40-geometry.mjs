// GPL-2.0-only. OpenGFX shopping mall quadrants 4412/4414/4416 over roofs 4411/4413/4415/4417 form one manually authored 2×2 mall.
import {authoredMesh} from './authored-mesh.mjs';
export const HOUSE40_NATIVE_STAGES=[0,0,4,4];
export const HOUSE40_PHASE_SOURCES=[4407,4412,4412,4412,4412];
const interpretation='Celé nákupní centrum přes čtyři políčka. Profil střechy vychází ze složené předlohy; zakryté strany a hloubka krajního zasklení jsou autorský prostorový výklad.';
export const HOUSE40_PHASES=[
  {name:'Staveniště',reference:4412,description:'Nativní stavy 0–1 nemají nadzemní díl: sprite 4407 je prázdný 1×1 a oplocené staveniště je součástí podkladů 4406/4408–4410.',referenceNote:'4412 je reference hotové prosklené haly; staveniště dodává podklad.'},
  {name:'Základová deska a sokl',reference:4412,description:'Betonová deska přes čtyři políčka, cihelné pilíře a nízký obvodový sokl.',referenceNote:'Autorský mezikrok; původní hra má pouze staveniště nebo hotové centrum. '+interpretation},
  {name:'Obvodové zdi a stropní deska',reference:4412,description:'Cihelné obvodové zdi s tmavými výkladci a betonová stropní deska bez zasklení.',referenceNote:'Autorský mezikrok bez samostatného nativního stavebního spritu. '+interpretation},
  {name:'Rastry prosklených střech',reference:4412,description:'Žebra dvou střešních rovin a rámy průběžného světlíku před osazením skla.',referenceNote:'Autorský mezikrok bez samostatného nativního stavebního spritu. '+interpretation},
  {name:'Celé nákupní centrum',reference:4412,description:'Cihelný přízemní obvod s výkladci a vstupy, dvě prosklené střešní roviny s průběžným světlíkem a proskleným zakřiveným zakončením.',referenceNote:interpretation},
];

export function buildHouse40Stages(materials){return HOUSE40_PHASES.map((phase,stage)=>{
  const {box,finish}=authoredMesh(materials,[[0,-.012,0],[2,.69,2]]);
  const model=finish(stage,phase.name);
  if(stage===0)return model;
  const wallTop=stage===1?.07:.14,deck=.14,deckTop=.152;
  box(.04,0,.04,1.96,.025,1.96,'foundation','mall-foundation');
  // Far walls and the perimeter piers, with the two street entrances open.
  box(.06,.025,.06,1.94,wallTop,.09,'brick','mall-wall');
  box(.06,.025,.09,.09,wallTop,1.91,'brick','mall-wall');
  for(const x of [.06,.53,1,1.47,1.90])for(const z of [.06,1.90]){
    if(z<1||x!==1)box(x,.025,z,x+.04,wallTop+.02,z+.04,'brick','mall-pier');
  }
  for(const z of [.53,1,1.47])for(const x of [.06,1.90]){
    if(x<1||z!==1)box(x,.025,z,x+.04,wallTop+.02,z+.04,'brick','mall-pier');
  }
  for(const [alongZ,start,end] of [[false,.88,1.32],[true,.82,1.28]]){
    const front=(a,y0,d0,b,y1,d1,material,kind)=>alongZ?box(d0,y0,a,d1,y1,b,material,kind):box(a,y0,d0,b,y1,d1,material,kind);
    for(const [a,b] of [[alongZ?.09:.06,start],[end,alongZ?1.91:1.94]]){
      front(a,.025,1.91,b,wallTop,1.94,'brick','mall-wall');
    }
    front(start-.03,.025,1.728,start,wallTop,1.91,'brick','mall-wall');
    front(end,.025,1.728,end+.03,wallTop,1.91,'brick','mall-wall');
    front(start,.025,1.716,end,wallTop,1.728,'brick','mall-wall');
    if(stage>=2)for(let i=0;i<9;i++){
      const a=.14+i*.19;
      if(a+.11<=start||a>=end)front(a,.045,1.938,a+.11,.115,1.946,'dark','mall-shopfront');
    }
    if(stage===4){
      const mid=(start+end)/2;
      front(start,0,1.728,end,.028,1.98,'foundation','mall-entrance-step');
      front(mid-.16,.028,1.728,mid+.16,.125,1.740,'glass','mall-entrance');
      for(const a of [mid-.17,mid-.005,mid+.16])front(a,.028,1.726,a+.01,.13,1.742,'white','mall-entrance-frame');
      front(mid-.20,.125,1.694,mid+.20,.14,1.779,'white','mall-entrance-canopy');
    }
  }
  if(stage>=2){
    for(let i=0;i<9;i++){const a=.14+i*.19;
      box(a,.045,.054,a+.11,.115,.062,'dark','mall-shopfront');
      box(.054,.045,a,.062,.115,a+.11,'dark','mall-shopfront');
    }
    box(.06,deck,.06,1.94,deckTop,1.94,'slab','mall-roof-deck');
  }
  if(stage>=3){
    const lowX=.06,ridgeX=1.03,highX=1.94,z0=.04,z1=1.94,roofThickness=.012;
    const upper=x=>.22+(x-lowX)*(.50-.22)/(ridgeX-lowX);
    const lower=x=>.245+(x-ridgeX)*(.18-.245)/(highX-ridgeX);
    const mesh=model.parts[0];
    // Keep the authored box topology and atlas module order on tilted faces.
    function slopedBox(x0,z0,x1,z1,bottom,top,material,kind){
      const start=mesh.positions.length;
      box(x0,0,z0,x1,1,z1,material,kind);
      for(let i=start;i<mesh.positions.length;i++){
        const [x,y,z]=mesh.positions[i],heights=y===0?bottom:top;
        mesh.positions[i]=[x,heights[x===x0?0:1],z];
        const ny=mesh.normals[i][1];
        if(ny){
          const slope=(heights[1]-heights[0])/(x1-x0),length=Math.hypot(slope,1);
          mesh.normals[i]=[-ny*slope/length,ny/length,0];
        }
      }
      const {bounds:[lo,hi]}=model.modules.at(-1);
      lo[1]=Math.min(...bottom);hi[1]=Math.max(...top);
    }
    function sheet(x0,z0,x1,z1,height,offset,thickness,material,kind){
      const bottom=[height(x0)+offset,height(x1)+offset];
      slopedBox(x0,z0,x1,z1,bottom,bottom.map(y=>y+thickness),material,kind);
    }
    // 4412 and 4415 share the long +x-facing clerestory. The lower glass uses
    // the lighter 4413 at one end and continues across the 4417 quadrant.
    if(stage===4){
      sheet(lowX,z0,ridgeX,z1,upper,-roofThickness,roofThickness,'glass','mall-upper-roof');
      sheet(ridgeX,z0,highX,1,lower,-roofThickness,roofThickness,'roof','mall-lower-roof');
      sheet(ridgeX,1,highX,z1,lower,-roofThickness,roofThickness,'glass','mall-lower-roof');
      box(ridgeX-.013,lower(ridgeX),z0,ridgeX,upper(ridgeX),z1,'blue','mall-clerestory-glazing');
      for(const z of [z0,z1-.018]){
        slopedBox(lowX,z,ridgeX,z+.018,[deckTop,deckTop],[upper(lowX),upper(ridgeX)],'skylight','mall-upper-end');
        slopedBox(ridgeX,z,highX,z+.018,[deckTop,deckTop],[lower(ridgeX),lower(highX)],'glass','mall-lower-end');
      }
      box(lowX,deckTop,z0,lowX+.018,upper(lowX),z1,'skylight','mall-eave');
      box(highX-.018,deckTop,z0,highX,lower(highX),z1,'glass','mall-eave');
    }
    for(const [a,b,height] of [[lowX,ridgeX,upper],[ridgeX,highX,lower]]){
      for(let k=0;k<=8;k++){
        const z=z0+(z1-z0-.014)*k/8;
        sheet(a,z,b,z+.014,height,0,.008,'white','mall-roof-rib');
      }
      for(let k=0;k<=4;k++){
        const x=a+(b-a-.014)*k/4;
        sheet(x,z0,x+.014,z1,height,0,.008,'white','mall-roof-rib');
      }
    }
    for(const y of [lower(ridgeX),.36,upper(ridgeX)-.012]){
      box(ridgeX-.014,y,z0,ridgeX+.008,y+.012,z1,'white','mall-clerestory-rail');
    }
    for(let k=0;k<=15;k++){
      const z=z0+(z1-z0-.021)*k/15;
      box(ridgeX-.014,lower(ridgeX),z,ridgeX+.008,upper(ridgeX),z+.021,'white','mall-clerestory-mullion');
    }
    // The 4414 outline is a curved glazed end where the raised roof meets
    // the right-hand slope. Its profile follows the sprite's upper contour.
    const curve=[[ridgeX,.50],[1.17,.36],[1.32,.30],[1.51,.24],[1.70,.205],[highX,.19]];
    for(let i=1;i<curve.length;i++){
      const [a,ha]=curve[i-1],[b,hb]=curve[i],top=[ha,hb];
      if(stage===4)slopedBox(a,z0,b,z0+.045,[lower(a),lower(b)],top,'atrium','mall-atrium-glazing');
      slopedBox(a,z0,b,z0+.045,top,top.map(y=>y+.008),'white','mall-atrium-rib');
    }
  }
  return model;
});}
