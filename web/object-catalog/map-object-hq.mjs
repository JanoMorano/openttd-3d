// GPL-2.0-only. Five headquarters read from the pinned OpenGFX object sprites.
const box=(name,x0,y0,z0,x1,y1,z1)=>({kind:'box',name,x0,y0,z0,x1,y1,z1,bottom:true});
const gable=(name,x0,z0,x1,z1,eaves,ridge)=>({
  kind:'gable',name,x0,z0,x1,z1,eaves,ridge,axis:'z',m:(x0+x1)/2,bottom:true,
});
const cells=(name,xs,zs,y0,heights)=>({kind:'cells',name,xs,zs,y0,heights});

function hq(ground,upper,description,parts,materials){
  // _object_hq order is North, West, East, South. Native tile X projects
  // towards the left, while the trace coordinate x projects to the right.
  const offsets=[[0,0],[0,16],[16,0],[16,16]];
  return {
    anchor:[0,0],samplePixelCells:true,uvDensity:4,
    tiles:offsets.map(([x,z],i)=>({x,z,ground:ground[i],sprite:upper[i]})),
    description,parts:()=>parts,
    swatches:Object.fromEntries(parts.map(({name})=>[name,materials[name.replace(/-\d+(?:-\d+)*$/,'')]])),
  };
}

function starterOffice(){
  return [
    box('office',12.9,0,6.1,18.8,8.5,15.9),
    gable('office-roof',12.6,5.9,19.05,16,8.5,11.9),
  ];
}

function strip(name,[x0,z0,x1,z1],y0,y1,width){
  const r=width/2;
  return x0===x1?box(name,x0-r,y0,z0,x1+r,y1,z1):box(name,x0,y0,z0-r,x1,y1,z1+r);
}

// The three pale lines are two source pixels apart vertically. The break in
// the east corner is the driveway, so the two ends are measured independently.
const fenceEdges=[[6.55,4.8,25.25,4.8],[6.55,28.8,26.55,28.8],
  [6.55,4.8,6.55,28.8],[26.55,13.1,26.55,28.8]];
function shortFence(){
  const posts=new Map();
  for(const [x0,z0,x1,z1] of fenceEdges){
    const bays=Math.round(Math.hypot(x1-x0,z1-z0)/4.3);
    for(let i=0;i<=bays;i++){
      const x=x0+(x1-x0)*i/bays,z=z0+(z1-z0)*i/bays;
      posts.set(`${x},${z}`,[x,z]);
    }
  }
  return [
    ...fenceEdges.flatMap((edge,i)=>[1.1,3.1,5.1].map((y,j)=>strip(`fence-rail-${i}-${j}`,edge,y-.34,y+.34,.24))),
    ...[...posts.values()].map(([x,z],i)=>box(`fence-post-${i}`,x-.33,0,z-.33,x+.33,6.05,z+.33)),
  ];
}

const raisedOutlines=[[[53,21],[75,10],[83,9],[89,12],[90,22],[85,26],[66,34],[58,32],[53,27]],
  [[21,26],[39,18],[45,21],[44,27],[28,35],[22,34]]];
const yardSwatch=Array.from({length:16},(_,i)=>[46+i%4,39+Math.floor(i/4)]);

function officeYardPixel(x,y,{width,rgba,meta:{offset:[left,top]}}){
  // The catalogue source joins 2607, 2609, 2608, 2610 in native tile order.
  // Their ground drawings also carry the two raised buildings and the fence.
  if(raisedOutlines.some(polygon=>polygon.every(([a,b],i)=>{
    const [c,d]=polygon[(i+1)%polygon.length];
    return (c-a)*(y+.5-b)-(d-b)*(x+.5-a)>=0;
  })))return false;
  const at=(y*width+x)*4,r=rgba[at],g=rgba[at+1],b=rgba[at+2];
  const light=Math.min(r,g,b);
  if(Math.max(r,g,b)-light>14)return true;
  if(light>=128)return false;
  if(light<88)return true;
  const sx=x+.5+left,sy=y+.5+top;
  return !fenceEdges.some(([x0,z0,x1,z1])=>{
    const x=x0===x1?x0:z0+sx/2,z=x0===x1?x0-sx/2:z0;
    const h=x+z-sy;
    return x>=x0-1&&x<=x1+1&&z>=z0-1&&z<=z1+1&&h>=-.7&&h<=6.6;
  });
}

function fenceSwatch({part,kind}){
  const top=kind.endsWith('-top');
  if(part.startsWith('fence-rail-'))return top?[2607,33,8]:[2607,32,7];
  if(part.startsWith('fence-post-'))return top?[2607,31,7]:[2609,19,16];
}

function rectangularParapet(name,x0,z0,x1,z1,y0,y1,width){
  return [
    box(`${name}-0`,x0,y0,z0,x1,y1,z0+width),
    box(`${name}-1`,x0,y0,z1-width,x1,y1,z1),
    box(`${name}-2`,x0,y0,z0+width,x0+width,y1,z1-width),
    box(`${name}-3`,x1-width,y0,z0+width,x1,y1,z1-width),
  ];
}

function perimeter(name,height,width,edges,posts=[]){
  return [
    ...edges.map((edge,i)=>strip(`${name}-${i}`,edge,0,height,width)),
    ...posts.map(([x,z,top],i)=>box(`${name}-post-${i}`,x-.5,0,z-.5,x+.5,top,z+.5)),
  ];
}

function flag(i,x,z,height){
  return [
    box(`flagpole-${i}`,x-.21,0,z-.21,x+.21,height,z+.21),
    box(`flag-${i}-0`,x+.1,height-4.3,z-.13,x+1.02,height-.7,z+.13),
    box(`flag-${i}-1`,x+1.02,height-5.15,z-.055,x+1.7,height-1.6,z+.205),
  ];
}

function flowerbed(i,x0,z0,x1,z1){
  return {
    kind:'frustum',name:`flowerbed-${i}`,x0,z0,x1,z1,y0:0,y1:1.35,
    X0:x0+.45,Z0:z0+.45,X1:x1-.45,Z1:z1-.45,bottom:true,
  };
}

const mediumOffice=[
  cells('office',[2.65,8.3,14.4],[3.25,8.65,14.8],0,[[5.65,5.65],[5.65,null]]),
  cells('office-roof',[2.65,8.3,14.4],[3.25,8.65,14.8],5.65,[[5.82,5.82],[5.82,null]]),
  ...[[2.9,3.5,14.15,3.5],[14.15,3.5,14.15,8.4],[8.05,8.4,14.15,8.4],
    [8.05,8.4,8.05,14.55],[2.9,14.55,8.05,14.55],[2.9,3.5,2.9,14.55]]
    .map((edge,i)=>strip(`office-parapet-${i}`,edge,5.82,6.75,.5)),
];

const largeOffice=[
  box('office',3.9,0,.9,18.05,24,15.2),
  box('office-roof',3.9,24,.9,18.05,24.25,15.2),
  ...rectangularParapet('office-parapet',3.9,.9,18.05,15.2,24.25,26.35,.72),
  box('rooflight-glass',8.55,24.25,6.35,12.8,25.9,11.25),
  ...rectangularParapet('rooflight',8.55,6.35,12.8,11.25,24.25,27.45,.54),
];

const tower=[
  box('tower',1.45,0,6.6,14.25,48.65,23.05),
  box('tower-roof',1.45,48.65,6.6,14.25,48.9,23.05),
  ...rectangularParapet('tower-parapet',1.45,6.6,14.25,23.05,48.9,50.43,.68),
  ...[1.45,5.7,10,14.25].flatMap((x,i)=>[6.6,23.05].map((z,j)=>
    box(`tower-rib-0-${i}-${j}`,x-.28,0,z-.27,x+.28,51.8,z+.27))),
  ...[10.7,14.85,18.95].flatMap((z,i)=>[1.45,14.25].map((x,j)=>
    box(`tower-rib-1-${i}-${j}`,x-.27,0,z-.28,x+.27,51.8,z+.28))),
];

export const HQ_TRACES={
  'object-4':hq([2603,2605,2604,2606],[],
    'Malá zděná kancelář s modrou sedlovou střechou, příjezdovou cestou a travnatým dvorem.',
    starterOffice(),{office:[2603,39,26],'office-roof':[2603,41,19]}),
  'object-5':{
    ...hq([2607,2609,2608,2610],[],
      'Odvrácené stěny kanceláře a přístavku přebírají celé fasády z pohledu 0°. Světlý plot má tři skutečné příčky, sloupky a otevřený vjezd. Jeho původní kresba je odebraná z povrchu dvora.',
      [...starterOffice(),box('shed',7.4,0,21.5,11.25,4.4,27.8),
        gable('shed-roof',7.2,21.3,11.45,27.98,4.4,7.3),...shortFence()],
      {office:[2607,39,26],'office-roof':[2607,41,19],shed:[2609,31,17],'shed-roof':[2609,31,10]}),
    groundMask:officeYardPixel,groundSwatch:yardSwatch,faceSwatch:fenceSwatch,
    mirroredRoofSlopes:['office-roof-roof-x0','shed-roof-roof-x0'],
    surfaceDonors:{'office-x0':'office-x1','office-z0':'office-z1','shed-x0':'shed-x1','shed-z0':'shed-z1',
      'office-roof-end-z0':'office-roof-end-z1','shed-roof-end-z0':'shed-roof-end-z1'},
  },
  'object-6':hq([2611,2615,2613,2617],[2612,2616,2614],
    'Nízká kancelář ve tvaru L, zděný přístavek se dvěma tmavými střechami, vlajka a cihlové oplocení.',
    [...mediumOffice,box('shed',1.9,0,20.55,11.65,4.3,28.2),
      gable('shed-roof-0',1.7,20.35,6.73,28.4,4.3,7.8),
      gable('shed-roof-1',6.73,20.35,11.88,28.4,4.3,7.8),
      ...perimeter('brick-perimeter',2.2,.65,[[.5,.5,31.5,.5],[.5,31.5,31.5,31.5],
        [.5,.5,.5,31.5],[31.5,.5,31.5,1.8],[31.5,10.65,31.5,31.5]]),
      ...flag(0,20.15,24.15,26.1)],
    {office:[2611,13,20],'office-roof':[2611,36,8],'office-parapet':[2611,40,16],shed:[2615,29,21],
      'shed-roof':[2615,25,11],'brick-perimeter':[2614,24,13],flag:[2611,24,21],flagpole:[2615,55,18]}),
  'object-7':hq([2618,2622,2620,2624],[2619,2623,2621],
    'Víc podlaží z cihel, zapuštěná modrá střecha se střešním světlíkem, dvě vlajky, parkoviště a záhon.',
    [...largeOffice,
      ...perimeter('brick-perimeter',3.9,.76,[[.5,.5,31.5,.5],[.5,31.5,31.5,31.5],
        [.5,.5,.5,31.5],[31.5,.5,31.5,17.4],[31.5,31,31.5,31.5]],[[31.5,17.4,5.55],[31.5,31.4,5.55]]),
      flowerbed(0,3.7,18.45,9.3,26.75),...flag(0,22.17,3.9,27.25),...flag(1,23.6,13.2,26.6)],
    {office:[2618,21,14],'office-roof':[2619,50,15],'office-parapet':[2619,44,23],
      rooflight:[2619,36,20],'rooflight-glass':[2619,36,16],'brick-perimeter':[2622,33,30],
      'brick-perimeter-post':[2619,44,23],flowerbed:[2622,31,11],flag:[2621,6,10],flagpole:[2618,51,21]}),
  'object-8':hq([2625,2629,2627,2631],[2626,2630,2628],
    'Vysoká věž s modrými svislými žebry, zapuštěnou střechou, betonovou zídkou a dvěma záhony.',
    [...tower,
      ...perimeter('concrete-perimeter',4.15,.84,[[.55,.55,31.45,.55],[.55,31.45,4.55,31.45],
        [20.4,31.45,31.45,31.45],[.55,.55,.55,31.45],[31.45,.55,31.45,31.45]],
      [[.55,31.45,6.05],[20.4,31.45,6.05],[31.45,31.45,6.05],[31.45,15.5,6.05],[31.45,.55,6.05]]),
      flowerbed(0,21.55,.55,26.45,8.15),flowerbed(1,21.55,16.15,26.45,24.15),
      ...flag(0,24.9,13.4,25.7)],
    {tower:[2630,31,39],'tower-roof':[2626,31,16],'tower-parapet':[2626,34,7],
      'tower-rib':[2625,13,17],'concrete-perimeter':[2627,41,21],
      'concrete-perimeter-post':[2631,9,11],flowerbed:[2627,42,11],flag:[2625,56,16],flagpole:[2627,22,10]}),
};
