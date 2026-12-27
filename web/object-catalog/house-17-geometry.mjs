// GPL-2.0-only. OpenGFX 1470–1472 platform tower; hidden connections are authored.
import {authoredMesh} from './authored-mesh.mjs';
import {resizeAuthored} from './authored-proportions.mjs';

export const HOUSE17_PHASES=[
  {reference:1470,name:'Nosná plošina a dvě věže',description:'Zvýšená základní plošina na pilířích a dvě různě vysoké bílé věže s modrými pásy.',referenceNote:'Nativní 1470 již obsahuje obě vysoké věže; není nahrazen prázdným základovým stavem.'},
  {reference:1471,name:'Spodní centrální konstrukce',description:'Dvě otevřené bílé buňky a první vysunuté plošiny mezi hotovými věžemi.',referenceNote:'Autorovaný mezikrok podle konstrukční předlohy 1471, nikoli další nativní stav.'},
  {reference:1471,name:'Otevřená centrální věž',description:'Pět otevřených rámových podlaží s nesouměrnými bočními plošinami, zatím bez modrých kabin.',referenceNote:'Prostorová interpretace konstrukce 1471; zadní propojení jsou autorovaná.'},
  {reference:1472,name:'Osazování kabin',description:'Spodní tmavé výplně centrálních rámů a první modrá kabina, další dvě stanoviště otevřená.',referenceNote:'Autorovaný mezikrok podle hotového spritu 1472.'},
  {reference:1472,name:'Hotová bílá plošinová věž',description:'Členitá bílá centrální věž, tmavé otvory, vysunuté plošiny, modré kabiny a dvě různě vysoké pásované věže.',referenceNote:'Boční náhledy 90° a 270° používají tělo domu a UV z pohledů 0° a 180°. Dva pásované sloupy zachovávají orientaci bočních pohledů.'},
];

export function buildHouse17Stages(materials){
  return HOUSE17_PHASES.map((phase,stage)=>{
    const {box,finish}=authoredMesh(materials,[[0,-.012,0],[1,2.1,1]]);
    // Separate the two patches visible between the piers so the rest of the
    // occluded floor does not prevent the compiler from projecting their UVs.
    const floorRows=[
      [.11,.266,[.11,.89]],
      [.266,.422,[.11,.578,.734,.89]],
      [.422,.578,[.11,.89]],
      [.578,.734,[.11,.266,.422,.89]],
      [.734,.89,[.11,.89]],
    ];
    for(const [z0,z1,xs] of floorRows){
      for(let i=1;i<xs.length;i++)box(xs[i-1],0,z0,xs[i],.025,z1,'foundation','tower-footprint');
    }
    for(const x of [.155,.785])for(const z of [.125,.755]){
      box(x,.025,z,x+.12,.301,z+.12,'trim','base-pier');
      box(x-.008,.025,z-.008,x+.128,.05,z+.128,'trim','base-foot');
    }
    box(.056,.301,.011,.919,.341,.889,'trim','base-ledge');
    box(.082,.341,.038,.893,.388,.862,'white','base-platform',
      ['trim','trim',null,null,'trim','trim']);
    // These two complete striped masts are already present in native source 1470.
    for(const [cx,cz,width,top] of [[.3225,.556875,.18,2.768/1.56],[.561875,.3025,.163,3.10/1.56]]){
      const x=cx-width/2,z=cz-.099,endX=cx+width/2,endZ=cz+.099;
      box(x-.01,.285,z-.01,endX+.01,.35,endZ+.01,'trim','stack-foot');
      box(x,.325,z,endX,top-.16,endZ,'mast-stone','stack-shaft',
        ['mast-light','mast-shadow',null,null,'mast-shadow','mast-light']);
      box(x-.002,top-.16,z-.002,endX+.002,top-.12,endZ+.002,'blue','stack-blue-band');
      box(x,top-.12,z,endX,top-.08,endZ,'white','stack-white-gap');
      box(x-.002,top-.08,z-.002,endX+.002,top-.04,endZ+.002,'blue','stack-blue-band');
      box(x,top-.04,z,endX,top,endZ,'white','stack-cap');
    }
    const levels=stage===0?0:stage===1?2:5,base=.34,pitch=.17;
    const platforms=[[[.25,.32],[.79,.76]],[[.25,.31],[.92,.78]],[[.13,.27],[.78,.78]],[[.24,.22],[.99,.80]],[[.19,.22],[.91,.71]]];
    for(let level=0;level<levels;level++){
      const y=base+level*pitch;
      box(.31,y,.32,.72,y+.026,.71,'white','central-floor');
      for(const x of [.32,.65])for(const z of [.33,.64])box(x,y+.026,z,x+.058,y+.146,z+.058,'white','central-post',
        [null,'bay-stone',null,null,'bay-stone',null]);
      box(.31,y+.137,.32,.72,y+.171,.71,'white','central-upper-frame');
      const [lo,hi]=platforms[level];box(lo[0],y-.018,lo[1],hi[0],y+.03,hi[1],'white','projecting-platform');
      if(stage===4||(stage===3&&level<3)){
        // Dark panels sit well behind the white aperture rims and have actual depth.
        box(.38,y+.05,.665,.63,y+.129,.675,'dark','central-recess');
        box(.672,y+.05,.4,.682,y+.129,.635,'dark','central-side-recess');
        box(.49,y+.025,.657,.515,y+.051,.675,'white','recess-support');
        box(.663,y+.025,.50,.682,y+.051,.525,'white','recess-support');
        box(.39,y+.035,.392,.62,y+.13,.402,'dark','central-recess');
        box(.392,y+.035,.40,.402,y+.13,.60,'dark','central-side-recess');
      }
      if(level===1||level===2){
        const [x,z,lift]=level===1?[.205,.665,.064]:[.195,.6525,.032];
        const sill=y+lift;
        box(x,sill+.018,z,x+.21,sill+.047,z+.13,'white','cantilever-base');
        for(const dx of [0,.16])box(x+dx,sill+.047,z,x+dx+.05,sill+.115,z+.13,'white','cantilever-jamb');
        box(x,sill+.115,z,x+.21,sill+.155,z+.13,'white','cantilever-cap');
        if(stage>=2)box(x+.05,sill+.047,z+.09,x+.16,sill+.115,z+.10,'dark','cantilever-recess');
      }
      if(level>=2&&(level<4||stage>=3)){
        const [y,x,z]=[[.575,.91,.255],[.765,.985,.20],[1.13,.985,.20]][level-2];
        box(.68,y,z,x,y+.035,.51,'white','east-gallery-floor');
        box(.68,y+.148,z,x,y+.186,.51,'white','east-gallery-roof');
        for(const edge of [z,.45])box(.68,y+.035,edge,x,y+.148,edge+.06,'white','east-gallery-jamb');
        box(x-.075,y+.04,z+.06,x-.065,y+.146,.45,'dark','east-gallery-recess');
      }
    }
    if(stage>=3){
      box(.34,1.17,.37,.66,1.195,.62,'white','upper-service-floor');
      box(.35,1.195,.38,.41,1.31,.61,'white','upper-service-post');
      box(.59,1.195,.38,.65,1.31,.61,'white','upper-service-post');
      box(.34,1.305,.37,.66,1.34,.62,'white','upper-service-roof');
      box(.59,1.235,.25,.88,1.32,.43,'trim','upper-pod-gallery');
      if(stage>=3)box(.41,1.20,.544,.59,1.30,.557,'dark','upper-service-recess');
      const pods=[{bounds:[[.305,1.173,.555],[.505,1.338,.755]]},{bounds:[[.68,1.32,.195],[.89,1.465,.395]]},{bounds:[[.55,.987,.48],[.82,1.172,.70]]}];
      for(const [i,{bounds:[lo,hi]}] of pods.entries()){
        box(lo[0]-.018,lo[1]-.025,lo[2]-.018,hi[0]+.018,lo[1],hi[2]+.018,'white','pod-platform');
        if(i===1)box(.60,lo[1]-.055,.26,lo[0]+.05,lo[1],.34,'white','upper-pod-bridge');
        if(stage===4||(stage===3&&i===0)){
          box(...lo,...hi,'cabin-blue','blue-pod',
            [null,'cabin-shadow','cabin-roof',null,'cabin-shadow',null]);
          box(lo[0]-.003,lo[1]-.008,lo[2]-.003,hi[0]+.003,lo[1]+.009,hi[2]+.003,'trim','pod-lower-rim');
        }
      }
    }
    return resizeAuthored(finish(stage,phase.name),[1,1.56,1]);
  });
}

export function mirrorHouse17Rear(model){
  if(model.stage!==4)return;
  const {modules,parts:[mesh]}=model;
  const firstMast=modules.findIndex(({kind})=>kind.startsWith('stack-'));
  if(firstMast!==-1){
    const lastMast=modules.findLastIndex(({kind})=>kind.startsWith('stack-'));
    mesh.preview_side_fixed_vertices=[firstMast*24,(lastMast+1)*24];
    for(const part of model.parts.slice(1))part.preview_side_fixed_vertices=[0,0];
  }
  const {positions,normals,indices,uv0,source_pixels,colours}=mesh;
  // Reflect across x + z = plane. Move each cabin with its sill, rim and bridge
  // so the rear silhouette follows the original outline without losing depth.
  const reflected=([x,y,z],plane)=>[plane-z,y,plane-x];
  const podOffsets=[[-.005,.085,-.005],[.06,-.06,.11],[.095,0,.095]];
  let pod=-1,cantilever=-1,gallery=-1;
  for(const [index,module] of modules.slice().entries()){
    const {kind,bounds:[lo,hi]}=module;
    const start=index*24;
    // -X takes +Z and -Z takes +X in reverse corner order. Neither face is in
    // the 0° drawing, so every module shows its drawn sides at 90° and 270°.
    for(const [target,source] of [[4,19],[20,3]])for(let i=0;i<4;i++){
      uv0[start+target+i]=uv0[start+source-i];
      source_pixels[start+target+i]=source_pixels[start+source-i];
    }
    const recess=/^(central-(side-)?recess|recess-support)$/.test(kind)&&(lo[0]>.64||lo[2]>.64);
    const podPiece=/^(blue-pod|pod-platform|pod-lower-rim)$/.test(kind);
    const upperLink=kind.startsWith('upper-pod-');
    const cantileverPiece=kind.startsWith('cantilever-');
    const galleryPiece=kind.startsWith('east-gallery-');
    if(!recess&&!podPiece&&!upperLink&&!cantileverPiece&&!galleryPiece)continue;
    if(kind==='pod-platform')pod++;
    if(kind==='cantilever-base')cantilever++;
    if(kind==='east-gallery-floor')gallery++;
    const plane=recess?1.03:galleryPiece?.99:.92;
    let shift=[0,0,0];
    if(podPiece||upperLink){
      shift=podOffsets[upperLink?1:pod];
      // Tuck the first rear sill and rim behind the front silhouette.
      if(pod===0&&!upperLink&&kind!=='blue-pod')shift=[shift[0],shift[1],shift[2]-.042];
    }else if(cantileverPiece&&cantilever===1)shift=[.05,-.08,0];
    else if(galleryPiece&&gallery===1)shift=[0,0,.12];
    else if(galleryPiece&&gallery===2)shift=[-.04,-.04,.06];
    else if(recess&&kind==='central-recess')shift=[-.08,-.015,-.04];
    const place=point=>{
      const [x,y,z]=reflected(point,plane);
      // Extend the front end of the sill to meet the moved backing panel.
      const sillExtension=recess&&kind==='recess-support'&&lo[2]>.64&&point[2]===hi[2]?.08:0;
      return [x+shift[0]-sillExtension,y+shift[1],z+shift[2]];
    };
    const offset=positions.length;
    for(let i=start;i<start+24;i++){
      positions.push(place(positions[i]));
      normals.push(reflected(normals[i],0));
      uv0.push(uv0[i]);
      source_pixels.push(source_pixels[i]);
      colours.push(colours[i]);
    }
    for(let i=index*36;i<(index+1)*36;i+=3){
      const [a,b,c]=indices.slice(i,i+3).map(vertex=>offset+vertex-start);
      indices.push(a,c,b);
    }
    const rearLo=place([hi[0],lo[1],hi[2]]),rearHi=place([lo[0],hi[1],lo[2]]);
    const {faceMaterials}=module;
    modules.push({...module,kind:`rear-${kind}`,bounds:[rearLo,rearHi],
      ...(faceMaterials?{faceMaterials:[5,4,2,3,1,0].map(face=>faceMaterials[face])}:{})});
  }
}
