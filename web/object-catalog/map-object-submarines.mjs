// GPL-2.0-only. OpenGFX submarines show the parts exposed above the waterline.
const box=(name,x0,y0,z0,x1,y1,z1)=>({kind:'box',name,
  x0:x0+8,y0,z0:z0+8,x1:x1+8,y1,z1:z1+8,bottom:true});

const section=(name,bands)=>({kind:'loft',name,rings:bands.map(([y,w,l,cutX,cutZ])=>[
  [-w+cutX,-l],[w-cutX,-l],[w,-l+cutZ],[w,l-cutZ],
  [w-cutX,l],[-w+cutX,l],[-w,l-cutZ],[-w,-l+cutZ],
].map(([x,z])=>[x+8,y,z+8]))});

const ink=(sprite,...rect)=>({sprite,rect});

function smallParts(){
  return [
    section('waterline',[[0,1.08,1.90,.49,.61],[.42,1.16,1.93,.48,.60],[1.18,.79,1.48,.32,.40]]),
    section('sail',[[.48,.74,1.62,.31,.45],[7.62,.72,1.59,.30,.44],[8.02,.63,1.43,.28,.39]]),
    box('periscope',-.02,7.99,-.48,.29,12.86,-.17),
    box('periscope-head',-.49,12.58,-.48,.30,12.93,-.17),
    box('vent',-.25,7.99,.24,.04,10.21,.52),
  ];
}

function largeParts(){
  const aerialZ=1.57;
  const lattice=[[-.95,17.30],[0,18.90],[.95,17.30],[0,15.79]];
  return [
    section('waterline',[[0,1.59,4.13,.70,.95],[.64,1.64,4.26,.77,1.05],[1.64,1.23,3.77,.57,.78]]),
    section('sail',[[.84,1.56,2.80,.77,.61],[10.98,1.51,2.75,.83,.65],[11.64,1.31,2.58,.80,.63]]),
    box('deck-hatch',-.55,11.64,-.63,.55,11.79,.40),
    box('periscope',-.12,11.59,-2.23,.25,16.31,-1.80),
    box('periscope-head',-.57,16.03,-2.23,.25,16.35,-1.80),
    box('antenna-mast',-.16,11.59,aerialZ-.16,.16,18.59,aerialZ+.16),
    ...lattice.map(([x,y],i)=>{
      const [endX,endY]=lattice[(i+1)%lattice.length];
      return {kind:'brace',name:'antenna-lattice',width:.16,
        from:[8+x,y,8+aerialZ],to:[8+endX,endY,8+aerialZ]};
    }),
    box('antenna-lattice',-1.08,17.18,aerialZ-.16,1.08,17.42,aerialZ+.16),
  ];
}

const smallPaint={
  side:ink(3910,4,10,5,4),opposite:ink(3912,4,10,5,4),
  bow:ink(3911,3,9,3,5),stern:ink(3913,5,10,3,5),
  deck:ink(3910,4,8,2,1),lip:ink(3912,1,16,5,1),mast:ink(3913,6,1,1,3),
};
const largePaint={
  side:ink(3914,8,12,8,7),opposite:ink(3916,8,15,8,7),
  bow:ink(3915,6,12,5,7),stern:ink(3917,12,16,5,6),
  deck:ink(3914,7,7,7,3),lip:ink(3916,3,25,5,2),mast:ink(3917,13,8,1,3),
  hatch:ink(3914,10,6,2,2),aerial:ink(3916,13,2,1,1),
};

function trace(name,base,parts,paint,description){
  return {
    name,description,parts,
    sources:[base,base+1,base+2,base+3],
    nativeSprites:Object.fromEntries(['SV','JV','JZ','SZ'].map((direction,i)=>[base+i,direction])),
    material(part,[x,y,z]){
      if(part==='waterline')return paint.lip;
      if(part==='deck-hatch')return paint.hatch;
      if(part.startsWith('antenna-'))return paint.aerial;
      if(part.startsWith('periscope')||part==='vent')return paint.mast;
      if(y>.5)return paint.deck;
      if(Math.abs(x)>Math.abs(z))return x>0?paint.side:paint.opposite;
      return z<0?paint.bow:paint.stern;
    },
  };
}

export const SUBMARINE_TRACES={
  'disaster-13':trace('Malá ponorka',3910,smallParts,smallPaint,
    'Nad hladinou vystupuje úzká zaoblená věž, periskop a krátké odvětrání. UV bere čtyři směry 3910–3913. Dno u hladiny používá stejný zdrojový materiál jako lem.'),
  'disaster-14':trace('Velká ponorka',3914,largeParts,largePaint,
    'Nad hladinou vystupuje širší věž s poklopem, periskopem a průhlednou mříží antény. UV bere čtyři směry 3914–3917. Dno u hladiny používá stejný zdrojový materiál jako lem.'),
};
