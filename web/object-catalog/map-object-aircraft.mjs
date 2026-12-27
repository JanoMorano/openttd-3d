// GPL-2.0-only. Volumes for the fixed OpenGFX fly-by views and the separate rotor.
const ink=(sprite,...rect)=>({sprite,rect});

const plan=(name,outline,bottom,top)=>({kind:'loft',name,
  rings:[bottom,top].map(y=>outline.map(([x,z])=>[x+8,y,z+8])),
});

const sections=(name,bands)=>({kind:'loft',name,rings:bands.map(([z,w,low,high])=>
  Array.from({length:8},(_,i)=>{
    const angle=(i+.5)*Math.PI/4;
    return [8+w*Math.cos(angle),(low+high-(high-low)*Math.sin(angle))/2,z+8];
  })),
});

const fin=(name,x,outline,thickness=.28)=>({kind:'loft',name,
  rings:[x-thickness/2,x+thickness/2].map(a=>outline.map(([y,z])=>[8+a,y,8+z])),
});

function wingPair(name,outline,low,high){
  return [plan(`${name}-right`,outline,low,high),
    plan(`${name}-left`,outline.map(([x,z])=>[-x,z]).reverse(),low,high)];
}

function rotorParts(angle,lift=0,offset=0){
  const c=Math.cos(angle),s=Math.sin(angle);
  const blade=[[-.28,.19],[.24,.19],[.24,5.25],[-.17,5.40],[-.28,5.07]];
  const rotate=(outline,a)=>outline.map(([x,z])=>[x*a*c-z*a*s,x*a*s+z*a*c+offset]);
  return [
    plan('hub',[[-.28,offset-.28],[.28,offset-.28],[.28,offset+.28],[-.28,offset+.28]],lift,lift+.55),
    plan('blade-right',rotate(blade,1),lift+.29,lift+.49),
    plan('blade-left',rotate(blade,-1),lift+.29,lift+.49),
  ];
}

const rotorStates=[
  [3902,-94,[[16,7],[18,8],[20,9],[22,10],[25,11]],[[13,5],[10,4],[8,3],[6,3],[6,2]]],
  [3903,-45,[[14,8],[14,9],[14,10],[14,12],[14,13]],[[15,4],[15,3],[15,2],[15,1],[15,0]]],
  [3904,4,[[13,7],[10,8],[8,9],[5,10],[4,11]],[[17,6],[19,5],[21,4],[24,3],[25,2]]],
];

function rotorFrame([id,angle,right,left],includeBody){
  const direction=angle*Math.PI/180;
  const offset=includeBody ? .65 : 0;
  const point=distance=>[8-Math.sin(direction)*distance,8+offset+Math.cos(direction)*distance];
  const blade=(pixels,sign)=>({sprite:id,strip:{pixels,from:point(sign*.19),to:point(sign*5.4)}});
  const blades={'blade-right':blade(right,1),'blade-left':blade(left,-1)};
  return {
    label:`Rotor · #${id}`,
    sources:includeBody?[3922,id]:[id],
    parts(){
      return includeBody?[...helicopterParts(),...rotorParts(direction,7.18,offset)]:rotorParts(direction);
    },
    material(name,normal){
      if(name==='hub')return ink(id,14,5,2,1);
      return blades[name]??helicopterPaint(name,normal);
    },
  };
}

const helicopterSections={
  body:[[-2.25,.23,3.5,4.96],[-1.30,1.05,2.13,6.09],[.53,1.38,1.46,6.58],
    [2.36,1.33,1.47,5.71],[3.66,.88,1.23,4.02],[4.26,.29,1.70,2.53]],
  cab:[[1.54,1.31,3.49,6.08],[2.69,1.34,2.66,5.25],[3.83,.66,2.30,3.82]],
  'tail-boom':[[-5.48,.22,4.87,5.66],[-4.65,.40,4.28,5.49],[-2,.64,3.44,5.46],[-1.53,.91,3.33,5.95]],
};

// Trace the top, side and underside separately along the original tail-to-nose direction.
function longitudinalStrip(sprite,from,to,pixels){
  return {sprite,strip:{pixels,from:[8,8+from],to:[8,8+to]}};
}
function helicopterStrip(name,pixels){
  const bands=helicopterSections[name];
  return longitudinalStrip(3922,bands[0][0],bands.at(-1)[0],pixels);
}
const helicopterGlass=helicopterStrip('cab',[[6,15],[4,16],[3,17],[3,18]]);
const helicopterSkin={
  body:[
    helicopterStrip('body',[[15,9],[14,11],[10,12],[7,13],[4,15],[2,19]]),
    helicopterStrip('body',[[15,12],[13,13],[11,14],[8,16],[4,17],[2,18]]),
    helicopterStrip('body',[[15,13],[13,14],[11,15],[9,17],[8,20],[3,21]]),
  ],
  'tail-boom':[
    helicopterStrip('tail-boom',[[21,5],[20,7],[17,9],[15,10],[14,11]]),
    helicopterStrip('tail-boom',[[21,7],[21,8],[19,9],[17,11],[14,12]]),
    helicopterStrip('tail-boom',[[20,6],[23,8],[20,9],[19,10],[14,13]]),
  ],
};
const skidOutline=[[1.10,-1.37],[1.43,-1.37],[1.43,3.01],[1.16,3.32]];
const skidDepth=skidOutline.map(([,z])=>z);
const skidSkin=[
  [[12,18],[11,19],[10,19],[9,18],[8,19]],
  [[12,17],[11,18],[10,17],[9,17],[7,17]],
  [[9,17],[7,19],[8,20],[5,16],[1,18]],
].map(pixels=>longitudinalStrip(3922,Math.min(...skidDepth),Math.max(...skidDepth),pixels));

function helicopterParts(){
  return [
    ...Object.entries(helicopterSections).map(([name,bands])=>sections(name,bands)),
    fin('tail-fin',0,[[4.86,-5.52],[8.47,-5.92],[8.68,-5.44],[4.97,-4.15]],.40),
    ...wingPair('stub-wing',[[.75,1.29],[2.27,1.19],[2.25,2.92],[.75,3.01]],2.42,2.94),
    ...wingPair('skid',skidOutline,.11,.41),
    ...wingPair('strut',[[.91,.37],[1.28,.37],[1.28,.70],[.91,.70]],.39,1.98),
    plan('rotor-seat',[[-.29,.44],[.29,.44],[.29,.87],[-.29,.87]],5.92,7.22),
  ];
}

function helicopterPaint(name,[,y]){
  if(name==='cab')return helicopterGlass;
  if(helicopterSkin[name])return helicopterSkin[name][y>.45?0:y<-.42?2:1];
  if(name.startsWith('skid-'))return skidSkin[y>.45?0:y<-.42?2:1];
  if(name==='tail-fin')return ink(3922,21,3,1,4);
  return y>.45?ink(3922,5,14,4,3):ink(3922,6,16,5,4);
}

const skyRangerSections=[[-5.37,.69,1.06,3.75],[-3.95,1.32,.90,5.08],[-1.67,1.44,.70,4.94],
  [2.43,1.30,.59,4.49],[4.16,.89,.74,3.64],[5.34,.22,1.19,2.37]];
const skyRangerSkin=[
  [[17,5],[16,6],[13,7],[11,9],[8,10],[4,10]],
  [[20,6],[18,7],[15,8],[13,9],[10,11],[8,14]],
  [[23,12],[20,12],[17,13],[14,13],[11,14],[5,16]],
].map(pixels=>longitudinalStrip(3921,skyRangerSections[0][0],skyRangerSections.at(-1)[0],pixels));
const skyRangerWing=[[.99,-5.90],[5.31,-5.00],[4.88,-4.16],[1.17,-.35]];
const wingSpan=skyRangerWing.map(([x])=>x);
function skyRangerWingPaint(sign){
  const from=[8+sign*Math.min(...wingSpan),8],to=[8+sign*Math.max(...wingSpan),8];
  return [
    [[21,10],[22,10],[25,10],[27,10],[28,10]],
    [[22,11],[23,11],[24,11],[26,11],[28,11]],
    [[20,12],[21,12],[22,12],[23,12],[25,12]],
  ].map(pixels=>({sprite:3921,strip:{pixels,from,to}}));
}
const skyRangerWingSkin={'wing-left':skyRangerWingPaint(-1),'wing-right':skyRangerWingPaint(1)};

export const AIRCRAFT_TRACES={
  'disaster-4':{
    name:'Proudové letadlo',sources:[3918],nativeSprites:{3918:'let'},
    description:'Štíhlý proudový letoun s kabinou, prostorovým trupem, šípovými křídly a dvojicí svislých ocasních ploch. Zakryté strany přebírají šedé plechy ze spritu 3918.',
    parts(){
      return [
        sections('fuselage',[[-9.67,.80,1.84,3.81],[-7.54,1.27,1.72,4.44],[-2.73,1.37,1.69,4.97],
          [2.25,1.07,1.74,4.96],[5.88,.73,1.92,4.44],[8.57,.27,2.40,3.73],[9.56,.09,2.79,3.35]]),
        sections('cockpit',[[1.72,.66,4.08,5.23],[2.64,.73,4.24,5.95],[4.63,.61,3.91,5.38],[5.67,.40,3.71,4.56]]),
        ...wingPair('wing',[[.90,-2.42],[5.92,-2.00],[5.44,-.05],[.90,4.71]],2.19,2.61),
        ...wingPair('tailplane',[[.64,-7.57],[3.21,-7.31],[2.84,-5.95],[.64,-4.73]],1.9,2.19),
        ...[-.92,.92].map(x=>fin('tail-fin',x,[[2.92,-7.54],[5.40,-7.18],[5.56,-6.34],[3.15,-4.21]])),
      ];
    },
    material(name,[,y]){
      if(name==='cockpit')return ink(3918,6,12,4,3);
      if(name==='tail-fin')return ink(3918,25,3,5,3);
      if(y<-.4)return ink(3918,11,12,5,3);
      return y>.45?ink(3918,16,5,6,4):ink(3918,17,8,7,3);
    },
  },
  'disaster-6':{
    name:'Vrtulník',extraSprites:[3902,3903,3904],fixedPreview:true,
    nativeSprites:{3922:'trup',3902:'rotor 1',3903:'rotor 2',3904:'rotor 3'},
    description:'Trup, zasklení, ocasní nosník a lyžiny používají podélné vzorky ze spritu 3922. Zakryté boky přebírají odpovídající boční plech. Každý list vrtule používá barvy původního snímku od kořene ke špičce a náboj má vlastní vzorek ze středu. Kamera drží stejný záběr ve všech polohách.',
    frames:rotorStates.map(state=>rotorFrame(state,true)),
  },
  'disaster-8':{
    name:'Rotor vrtulníku',extraSprites:[3903,3904],fixedPreview:true,
    nativeSprites:{3902:'poloha 1',3903:'poloha 2',3904:'poloha 3'},
    description:'Samostatný náboj a dva prostorové listy. Ze spritů 3902–3904 jsou odečtené barvy podél listů od kořene ke špičce i barvy samostatného náboje.',
    frames:rotorStates.map(state=>rotorFrame(state,false)),
  },
  'disaster-11':{
    name:'Transportní letoun SkyRanger',sources:[3921],nativeSprites:{3921:'let'},
    description:'Široký světlý trup s kabinou, nízko uloženými křídly a dvěma výraznými ocasními plochami. Horní plech, boky a spodek trupu mají souvislé podélné UV. Křídla mají UV od kořene ke špičce, kabina a ocas vlastní odstín. Všechny vzorky pocházejí ze spritu 3921.',
    parts(){
      return [
        sections('fuselage',skyRangerSections),
        sections('cockpit',[[1.72,.73,3.12,4.47],[3.07,.78,3.0,4.34],[4.09,.45,2.60,3.71]]),
        ...wingPair('wing',skyRangerWing,1.6,2.58),
        ...[-1.27,1.27].map(x=>fin('tail-fin',x,[[2.48,-5.28],[7.53,-5.41],[7.84,-4.72],[3.34,-2.44]],.62)),
      ];
    },
    material(name,[,y]){
      if(name==='tail-fin')return ink(3921,22,4,3,3);
      if(name==='cockpit')return ink(3921,3,12,3,2);
      const skin=name==='fuselage'?skyRangerSkin:skyRangerWingSkin[name];
      return skin[y>.45?0:y<-.45?2:1];
    },
  },
};
