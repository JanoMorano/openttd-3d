// GPL-2.0-only. Country airfield terminal slices in airport_defaults.h order.
const box=(name,x0,y0,z0,x1,y1,z1)=>({kind:'box',name,x0,y0,z0,x1,y1,z1,bottom:true});

// Inclusive pixel spans, read from the baked terminal sprites before projection.
// The grey line at the feet of the walls belongs to the building's foundation.
const bakedSpans={
  2665:[[33,33],[31,35],[29,37],[27,39],[25,41],[23,43],[21,45],[21,47],[21,49],[21,51],
    [21,53],[21,55],[21,57],[21,57],[21,55],[21,53],[23,51],[25,49],[27,47],[29,45],
    [31,43],[33,41],[35,39],[37,37]],
  2666:[[33,33],[31,35],[29,37],[27,39],[27,41],[28,43],[21,45],[19,47],[17,49],[15,51],
    [13,53],[11,54],[9,53],[7,57],[5,55],[3,53],[2,51],[4,35,38,49],[6,35,40,47],
    [8,35,42,45],[10,35,44,44],[12,35],[14,35],[16,34],[18,33],[20,31],[22,29],
    [24,27],[26,27]],
  2667:[[30,33],[28,35],[26,35],[24,39],[22,39],[20,39],[18,41],[16,41],[14,43],[12,43],
    [12,43],[11,43],[9,43],[7,43],[5,43],[3,43],[2,43],[4,43],[6,43],[8,43],
    [10,43],[12,42],[14,41],[16,39],[18,37],[20,35],[22,33],[24,31],[26,27]],
};

function bakedBuilding(x,y,{id,rgba,width}){
  const spans=bakedSpans[id][y]??[];
  if(id===2667){
    const at=(y*width+x)*4;
    const [r,g,b]=rgba.subarray(at,at+3);
    if(g>r+6&&g>b+8)return false;
  }
  return spans.some((start,i)=>i%2===0&&x>=start&&x<=spans[i+1]);
}
function grass(x,y,sprite){
  if(bakedBuilding(x,y,sprite))return false;
  if(sprite.id!==2667||x<=43||y>=20)return true;
  // The portion of the water tank stand beneath the overlay is baked into 2667.
  const at=(y*sprite.width+x)*4;
  const [r,g,b]=sprite.rgba.subarray(at,at+3);
  return g>=r-4&&g>b+8;
}
const cabinPixels=x=>x<30;
function tankSupports(x,y,{width,rgba}){
  const at=(y*width+x)*4;
  return x>=45&&y>=22&&rgba[at]>rgba[at+1]+12;
}
const tankPixels=(x,y,sprite)=>x>=35&&!tankSupports(x,y,sprite);
const swatch=(x,y)=>Array.from({length:16},(_,i)=>[x+i%4,y+Math.floor(i/4)]);
const grassSwatches={2665:swatch(13,9),2666:swatch(41,21),2667:swatch(44,20)};
const corniceWood=[[4,12],[6,14],[16,12],[17,12]];
const cabinSurfaces={
  'control-cab-roof':{pixels:swatch(11,5),replace:(rgba,i)=>{
    const [r,g,b]=rgba.subarray(i,i+3);
    return Math.max(r,g,b)-Math.min(r,g,b)>20;
  }},
  'control-tower-cornice':{pixels:Array.from({length:16},(_,i)=>corniceWood[i%4]),
    replace:(rgba,i)=>rgba[i+2]>rgba[i]+15&&rgba[i+2]>rgba[i+1]+15},
};

function roofFinish(roof,other={}){
  const replace=(rgba,i)=>{
    const [r,g,b]=rgba.subarray(i,i+3);
    return Math.max(r,g,b)-Math.min(r,g,b)>30;
  };
  const surfaceSwatches=Object.fromEntries(Object.entries(roof).map(([face,pixels])=>[face,{pixels,replace}]));
  return {surfaceFill:{...roof,...other},surfaceSwatches};
}

// Paired sides at the tile cuts use only opaque hues found in all three sprites.
// Bands run from the left wall across both roof slopes to the right wall.
const joinColours=[
  [0x4c2810ff,0x58340cff,0x4c2810ff,0x381c00ff],
  [0x525052ff,0x414041ff,0x525052ff,0x626562ff],
  [0x737573ff,0x838583ff,0x737573ff,0x626562ff],
  [0x744428ff,0x58340cff,0x603418ff,0x58340cff],
];
const wingJoin=(name,end)=>Object.fromEntries(joinColours.map((colours,band)=>[`${name}-band-0-${band}`,{end,colours}]));

const wingProfile=[[5.15,.62],[5.15,8.83],[9.6,15.88],[13.58,11.35],[13.58,.62]];
const brickOrigin={2665:[38,12],2666:[44,14],2667:[22,13]};

function alignGableBrickwork(quads,{id,width:sourceWidth,rgba}){
  const [left,top]=brickOrigin[id],size=16;
  const texture={width:size,height:size,rgba:Buffer.alloc(size*size*4)};
  for(let y=0;y<size;y++)for(let x=0;x<size;x++){
    const source=((top+y%4)*sourceWidth+left+x%4)*4;
    rgba.copy(texture.rgba,(y*size+x)*4,source,source+4);
  }
  const [x0,y0]=wingProfile[0],x1=wingProfile.at(-1)[0],y1=wingProfile[2][1];
  const at=t=>(Math.min(1,Math.max(0,t))*(size-1)+.5)/size;
  const uv=([x,y])=>[at((x-x0)/(x1-x0)),at((y1-y)/(y1-y0))];
  for(const face of quads.filter(q=>/^(terminal|entrance)-wing-(base|cap)-/.test(q.kind))){
    if(!face.seen){
      face.texture=texture;
      face.textureUV=face.corners.map(uv);
      continue;
    }
    // Keep brick sampled on the source-facing end. Roof or glazing sampled
    // along the silhouette must not become paint on the brickwork.
    const [a,b,c]=face.corners,{width,height,rgba:projected}=face.texture;
    const pixels=Buffer.from(projected);
    for(let y=0;y<height;y++)for(let x=0;x<width;x++){
      const offset=(y*width+x)*4,[r,g,b0,alpha]=pixels.subarray(offset,offset+4);
      if(alpha===255&&r>g+12&&g>b0+6)continue;
      const u=(x+.5)/width,v=(y+.5)/height;
      const [s,t]=uv(a.map((value,k)=>value+u*(b[k]-value)+v*(c[k]-b[k])));
      const source=(Math.floor(t*size)*size+Math.floor(s*size))*4;
      texture.rgba.copy(pixels,offset,source,source+4);
    }
    face.texture={width,height,rgba:pixels};
  }
}

// A brick wing with an asymmetric gable and a separate stone base. The profile
// remains continuous through the cut between adjacent tiles.
function wing(name,z0,z1){
  return [box(`${name}-foundation`,5.15,0,z0,13.58,.62,z1),
    {kind:'loft',name,rings:[z0,z1].map(z=>wingProfile.map(([x,y])=>[x,y,z]))}];
}

const traceLayer=(sprite,mask,parts,swatches)=>({sprite,mask,anchor:[0,0],samplePixelCells:true,uvDensity:8,parts,swatches});
function terminal(ground,name,description,parts,extra=[],completion){
  return {ground,groundMask:grass,groundSwatch:grassSwatches[ground],preciseGround:true,
    name:`Letiště · ${name}`,description:description+' Štíty používají zdivo z téže předlohy a zadní strany mají souvislé UV přes celou plochu. Na spojích dlaždic navazují krytina i zdivo. Zakrytou zem doplňuje tráva z podkladového spritu.',
    components:[{...traceLayer(ground,bakedBuilding,parts),refineSurfaceTextures:alignGableBrickwork,...completion},...extra]};
}

export const SMALL_AIRPORT_TRACES={
  'airport-tile-33':terminal(2665,'venkovský terminál, koncové křídlo',
    'Koncový úsek nízkého zděného křídla s kamennou podezdívkou, sedlovou střechou a štítem. Tráva a stavba mají vlastní vrstvy ze spritu 2665. Odvrácené plochy jsou odvozené z odpovídajícího materiálu předlohy.',
    ()=>wing('terminal-wing',0,10.15),[],{
      ...roofFinish({'terminal-wing-band-0-1':swatch(29,2),'terminal-wing-band-0-2':swatch(37,4)}),
      edgeSwatches:wingJoin('terminal-wing',false),
    }),
  'airport-tile-34':terminal(2666,'venkovský terminál, střední díl',
    'Prostřední díl nese pokračování dlouhého křídla a štít vyššího vstupního úseku. Tráva, vrata, fasáda i krytina vycházejí ze spritu 2666. Skrytý bok je odvozený z viditelných ploch.',
    ()=>[...wing('terminal-wing',11.2,16),...wing('entrance-wing',0,7.02)],[],{
      ...roofFinish({
        'terminal-wing-band-0-1':swatch(18,8),'terminal-wing-band-0-2':swatch(19,13),
        'entrance-wing-band-0-1':swatch(18,8),'entrance-wing-band-0-2':swatch(19,13),
      }),
      edgeSwatches:{...wingJoin('terminal-wing',true),...wingJoin('entrance-wing',false)},
    }),
  'airport-tile-35':terminal(2667,'venkovský terminál s věží a nádrží',
    'Zděný vstup a tráva jsou odečtené ze spritu 2667. Prosklená kabina, šedá střecha, dřevěná římsa, antény a modrá nádrž mají samostatné materiály ze spritu 2668. Zadní strany kabiny a nádrže přebírají viditelný materiál.',
    ()=>[...wing('entrance-wing',6.97,16),box('control-tower-base',3.35,0,5.75,8.75,14.9,13.85)],
    [{...traceLayer(2668,cabinPixels,()=>[
      box('control-tower-cornice',3.54,14.9,6.44,8.2,15.55,14.1),
      box('control-cab',3.71,15.55,6.86,7.92,19.5,13.88),
      box('control-cab-roof',3.34,19.5,6.24,8.2,21.5,14.3),
      ...[[4.8,12.05,25.35],[3.65,8.9,25.05],[6.6,8.35,25.45],[7.69,7.94,27.13]].map(([x,z,y],i)=>
        box(`control-aerial-${i+1}`,x-.21,21.5,z-.21,x+.21,y,z+.21)),
    ],{'control-aerial-1':[2668,6,6],'control-aerial-2':[2668,10,2],
      'control-aerial-3':[2668,17,5],'control-aerial-4':[2668,20,4]}),surfaceSwatches:cabinSurfaces},
    traceLayer(2668,tankPixels,()=>[
      {kind:'loft',name:'water-tank',rings:[[7.2,.79],[8.22,1.75],[11.3,2.62],[21.67,2.62],[23.35,1.22],[23.55,.75]]
        .map(([y,r])=>Array.from({length:12},(_,i)=>{
          const a=i*Math.PI/6;
          return [13.36+r*Math.cos(a),y,2.65+r*Math.sin(a)];
        }))},
    ]),
    traceLayer(2668,tankSupports,()=>[[12.15,1.45],[14.88,1.04],[12.15,3.9],[14.8,3.9]].map(([x,z],i)=>
      box(`tank-leg-${i+1}`,x-.31,0,z-.31,x+.31,10.85,z+.31)),
    {'tank-leg-1':[2668,48,25],'tank-leg-2':[2668,49,25],
      'tank-leg-3':[2668,47,24],'tank-leg-4':[2668,47,24]})],{
      ...roofFinish({'entrance-wing-band-0-1':swatch(7,13),'entrance-wing-band-0-2':swatch(12,17)},
        {'control-tower-base-z1':swatch(17,11),'control-tower-base-x1':swatch(27,13)}),
      edgeSwatches:wingJoin('entrance-wing',true),
      facadeDonors:{'control-tower-base-x0':'control-tower-base-z1','control-tower-base-z0':'control-tower-base-z1'},
    }),
};
