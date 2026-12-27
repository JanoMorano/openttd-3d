// GPL-2.0-only. The three OpenGFX airship silhouettes share their tail axis.
const ink=(sprite,...rect)=>({sprite,rect});
const sectors=12;
// Station, half width, and half height of the fabric envelope.
const envelope=[[-16.2,.43,.69],[-13.65,1.51,2.66],[-9.73,2.86,4.56],
  [-3.3,4.32,6.04],[3.82,4.78,7.02],[9.90,4.33,6.74],
  [14.08,3.5,5.19],[16.28,1.67,3.14],[16.88,.42,1.02]];

const shell=(name,rings)=>({kind:'loft',name,rings});

function hullPoint([x,w,h],angle,thickness=1){
  return [x,7.23+Math.sin(angle)*h*thickness,Math.cos(angle)*w*thickness];
}

const ring=(section)=>Array.from({length:sectors},(_,i)=>hullPoint(section,i*2*Math.PI/sectors));

const box=(name,x0,y0,z0,x1,y1,z1)=>shell(name,[y0,y1].map(y=>[
  [x0,y,z0],[x1,y,z0],[x1,y,z1],[x0,y,z1],
]));

function fins(){
  // The tail planes sit on the taper of the envelope.
  const horizontal=[[-16.2,0],[-16.55,3.78],[-12.84,5.84],[-9.66,1.31]];
  return [
    shell('tail-plane',[6.85,7.18].map(y=>horizontal.map(([x,z])=>[x,y,z]))),
    shell('tail-plane',[6.85,7.18].map(y=>[...horizontal].reverse().map(([x,z])=>[x,y,-z]))),
    shell('rudder',[-.27,.27].map(z=>[[-16.12,8.05,z],[-11.35,8.20,z],[-14.83,15.11,z],[-15.65,14.57,z]])),
  ];
}

function wreck(){
  const sections=envelope.map(([x,w,h],i)=>i<3?[x,w,h]:[x,w*(i%2?.99:.91),h*(i%2?.85:.95)]);
  const openings=[[],[],[2],[1,4,8],[2,5,9],[0,3,8,11],[1,4,6,9],[2,5,10]];
  const parts=[shell('tail-envelope',sections.slice(0,3).map(ring))];
  for(let i=2;i<sections.length-1;i++)for(let j=0;j<sectors;j++){
    if(openings[i].includes(j))continue;
    const a=2*Math.PI*j/sectors,b=2*Math.PI*(j+1)/sectors;
    parts.push(shell('opened-shell',sections.slice(i,i+2).map(s=>[
      hullPoint(s,a),hullPoint(s,b),hullPoint(s,b,.94),hullPoint(s,a,.94),
    ])));
  }
  return [...parts,...fins(),box('gondola',4.42,.85,-.54,8.90,1.83,.54),
    box('fragment',.05,.51,5.05,1.29,.83,5.46),
    box('fragment',5.04,.98,5.42,6.59,1.29,5.85),
    box('fragment',9.67,1.32,-5.22,10.36,1.66,-4.71),
    box('fragment',13.28,1.24,4.08,14.95,1.62,4.56),
  ];
}

function oriented(parts,angle,damaged){
  const c=Math.cos(angle),s=Math.sin(angle);
  const rings=parts.map(part=>({...part,rings:part.rings.map(ring=>ring.map(([x,y,z])=>{
    const along=x*c+(y-7.23)*s,height=7.23-x*s+(y-7.23)*c;
    if(!damaged)return [8+along,height,z+8];
    // The broken envelope sags between its higher tail and crumpled nose.
    const sag=6*(1-(along/18)**2);
    return [8+along*1.08,height*.82-along*.17-sag,8+z*1.28];
  }))}));
  const floor=Math.min(0,...rings.flatMap(p=>p.rings.flatMap(r=>r.map(([,y])=>y))));
  return rings.map(part=>({...part,rings:part.rings.map(r=>r.map(([x,y,z])=>[x,y-floor,z]))}));
}

function frame(sprite,label,angle,light,dark,tail){
  return {label,sources:[sprite],parts(){
    const parts=sprite===3907?wreck():[
      shell('envelope',envelope.map(ring)),...fins(),
      box('gondola',2.30,.42,-.75,9.20,1.90,.75),
      box('side-pod',-1.6,2.24,2.25,1.16,3.18,3.72),
      box('side-pod',-1.6,2.24,-3.72,1.16,3.18,-2.25),
    ];
    return oriented(parts,angle,sprite===3907);
  },material(name,[,y]){
    if(name==='tail-plane'||name==='rudder')return ink(sprite,...tail);
    return ink(sprite,...(y>.24&&name!=='gondola'?light:dark));
  }};
}

export const AIRSHIP_TRACE={
  name:'Vzducholoď Zeppeliner',extraSprites:[3906,3907],
  nativeSprites:{3905:'let',3906:'klesající vzducholoď',3907:'vrak'},
  description:'Protáhlý zaoblený plášť, ocasní plochy a gondola. Klesající stav sklápí celý objem. Vrak má skutečné průhledy v deformovaném plášti. Zakryté plochy používají materiál stejného nativního stavu.',
  frames:[
    frame(3905,'Let · #3905',0,[30,18,14,7],[28,26,12,6],[9,9,10,5]),
    frame(3906,'Klesání · #3906',.63,[25,19,14,7],[24,34,11,7],[11,8,11,6]),
    frame(3907,'Vrak · #3907',.35,[32,26,13,6],[37,41,11,7],[12,7,10,6]),
  ],
};
