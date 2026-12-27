// GPL-2.0-only. OpenGFX roadworks bulldozer in the native NE orientation.
const box=(name,x0,y0,z0,x1,y1,z1)=>({kind:'box',name,
  x0:x0+8,y0,z0:z0+8,x1:x1+8,y1,z1:z1+8,bottom:true});

const loft=(name,bands)=>({kind:'loft',name,rings:bands.map(([y,x0,x1,z0,z1])=>
  [[x0,y,z0],[x1,y,z0],[x1,y,z1],[x0,y,z1]].map(([x,y,z])=>[x+8,y,z+8]))});

const ink=(sprite,...rect)=>({sprite,rect});
const roof=ink(1417,4,0,3,2);
const engine=ink(1416,11,5,3,1);
const rear=ink(1419,12,4,3,1);
const steel=ink(1417,13,9,4,3);
const glassLeft=ink(1418,13,3,3,2);
const glassRight=ink(1417,4,3,3,1);
const glassRear=ink(1416,6,7,3,1);
const pipe=ink(1419,6,0,1,2);
const bladeBack=ink(1416,14,5,3,3);
const darkTread=ink(1419,5,10,4,2);
const ochre=ink(1419,1,5,2,2);

export const BULLDOZER_TRACE={
  name:'Buldozer · silniční práce',
  sources:[1416,1417,1418,1419],
  nativeSprites:{1416:'SV',1417:'JV',1418:'JZ',1419:'SZ'},
  description:'Pásový buldozer s radlicí, kapotou, kabinou a výfukem. Čtyři původní směry určují tvar a poskytují UV výřezy. Zakrytý spodek a zadní strana radlice přebírají blízký materiál.',
  parts(){
    const parts=[
      box('chassis',-1.22,1.35,-2.5,1.22,2.52,2.45),
      box('cab-base',-1.08,2.46,.09,1.08,3.45,2.18),
      box('cab-glass',-.99,3.43,.21,.99,6.13,2.1),
      box('cab-roof',-1.08,6.08,.12,1.08,6.66,2.27),
      box('engine',-.94,2.49,-2.48,.94,4.52,.1),
      box('exhaust',.57,4.5,-1.37,.84,7.8,-1.0),
      loft('blade',[[.06,-2.13,2.13,-3.39,-3.05],[1.0,-2.13,2.13,-3.48,-3.08],
        [2.4,-2.03,2.03,-3.24,-2.97]]),
    ];
    for(const x of [-1.0,1.0])for(const z of [.23,2.08]){
      parts.push(box('cab-post',x-.09,3.42,z-.09,x+.09,6.09,z+.09));
    }
    for(const [side,x0,x1,outer] of [['left',-1.81,-.96,-1.81],['right',.96,1.81,1.81]]){
      parts.push(loft(`track-${side}`,[[0,x0,x1,-2.28,2.18],[.46,x0,x1,-2.59,2.49],
        [1.32,x0,x1,-2.59,2.49],[1.82,x0,x1,-2.29,2.19]]));
      parts.push(box(`blade-arm-${side}`,x0+.2,.82,-3.12,x1-.2,1.46,-1.77));
      for(const z of [-1.77,1.68])parts.push(box(`hub-${side}`,outer-.045,.58,z-.43,outer+.045,1.41,z+.43));
      const x=(x0+x1)*.39;
      parts.push(box(`rear-light-${side}`,x-.15,2.49,2.43,x+.15,2.86,2.51));
    }
    return parts;
  },
  material(name,[nx,ny,nz]){
    if(name==='blade')return nz>.5?bladeBack:nx<-.5?ink(1418,1,8,4,3):steel;
    if(name==='exhaust')return pipe;
    if(name.startsWith('rear-light-'))return nx<0?ink(1416,5,10,1,1):ink(1419,11,10,1,1);
    if(name.startsWith('track-'))return nx>.5?ink(1417,8,6,3,2):darkTread;
    if(name.startsWith('hub-'))return nx<0?ochre:ink(1417,6,9,2,1);
    if(name==='cab-glass')return nz>.5?glassRear:nx<-.5?glassLeft:glassRight;
    if(name==='cab-roof'||name==='cab-post')return roof;
    if(name==='engine')return nz<-.5?ink(1417,11,7,2,2):engine;
    if(name==='cab-base')return nx<-.5?ochre:rear;
    if(name.startsWith('blade-arm-'))return ink(1416,11,8,2,1);
    return ny<-.5?darkTread:ochre;
  },
};
