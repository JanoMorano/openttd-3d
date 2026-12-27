// GPL-2.0-only. Standalone terminals traced from the pinned OpenGFX sprites.
const box=(name,x0,y0,z0,x1,y1,z1)=>({kind:'box',name,x0,y0,z0,x1,y1,z1,bottom:true});

function parapet(name,x0,z0,x1,z1,deck,top,width){
  return {kind:'cells',name,xs:[x0,x0+width,x1-width,x1],zs:[z0,z0+width,z1-width,z1],
    y0:deck,heights:[[top,top,top],[top,null,top],[top,top,top]]};
}

function canopy(name,x0,z0,x1,z1,farHeight,nearHeight,axis){
  const corners=[[x0,z0],[x1,z0],[x1,z1],[x0,z1]];
  return {kind:'loft',name,rings:[-.48,0].map(offset=>corners.map(([x,z])=>
    [x,offset+((axis==='x'?x===x1:z===z1)?nearHeight:farHeight),z]))};
}

function aerial(name,x,z,base,top){
  return box(name,x-.16,base,z-.16,x+.16,top,z+.16);
}

function terminal(sprite,anchor,name,description,parts,swatches){
  return {ground:2634,components:[{sprite,anchor,uvDensity:6,samplePixelCells:true,parts,swatches}],
    preciseGround:true,name:`Letiště · ${name}`,description};
}

export const TERMINAL_TRACES={
  // station_land.h uses (native X, native Y); the trace's (x,z) reverses them.
  'airport-tile-19':terminal(2650,[0,2],'velký terminál s věžičkou',
    'Prosklená třípodlažní budova má zapuštěnou střechu s technickým nástavcem, vyvýšenou kabinu s anténami a modrý přístřešek na sloupcích.',()=>[
      box('concrete-plinth',.05,0,.8,17.844,4.35,10.7),
      box('terminal-hall',.3,4.35,1.08,17.4,25.15,10.35),
      parapet('terminal-parapet',.15,.88,17.59,10.47,25.15,26.8,.48),
      box('roof-plant',2.45,25.15,4.1,7.05,27.28,8.35),
      box('cab-base',10,25.15,.12,15.17,35.27,6.53),
      box('cab-windows',10,35.27,.12,15.17,44.38,6.53),
      parapet('cab-parapet',9.87,.03,15.26,6.64,44.38,46.6,.64),
      aerial('cab-aerial-1',11.825,5.575,44.38,46.9),
      aerial('cab-aerial-2',15.11,6.45,44.38,47.2),
      aerial('cab-aerial-3',12.025,1.775,44.38,47.3),
      aerial('cab-aerial-4',14.025,1.275,44.38,46.8),
      canopy('entrance-canopy',2.2,10.26,16.76,13.43,6.58,2.95,'z'),
      ...[4.13,7.13,11.13,14.13].map((x,i)=>aerial(`canopy-post-${i}`,x,13.31,0,2.92)),
    ],{'cab-aerial-1':[2650,34,6],'cab-aerial-2':[2650,39,9],
      'cab-aerial-3':[2650,42,2],'cab-aerial-4':[2650,47,4],
      'canopy-post-0':[2650,3,50],'canopy-post-1':[2650,9,53],
      'canopy-post-2':[2650,17,57],'canopy-post-3':[2650,23,60]}),

  'airport-tile-21':terminal(2652,[1,0],'kruhová odbavovací hala',
    'Čtvercová prosklená hala nese kruhový nástavec s ustupující spodní částí, zapuštěnou střechou a třemi anténami.',()=>[
      box('concrete-plinth',1.45,0,1.45,11.02,4,11.02),
      box('terminal-hall',1.57,4,1.57,10.91,19.7,10.91),
      parapet('terminal-parapet',1.48,1.48,10.99,10.99,19.7,21.29,.55),
      {kind:'loft',name:'round-concourse',rings:[
        [19.7,2.6],[21,3.23],[25.7,3.31],[27.2,3.27],[27.2,2.76],[25.68,2.61],
      ].map(([y,r])=>Array.from({length:16},(_,i)=>{
        const angle=i*Math.PI/8;
        return [5.82+r*Math.cos(angle),y,5.86+r*Math.sin(angle)];
      }))},
      aerial('concourse-aerial-1',6.43,7.14,25.68,31.12),
      aerial('concourse-aerial-2',6.11,5.86,25.68,30.77),
      aerial('concourse-aerial-3',7.05,5.8,25.68,28.28),
    ],{'concourse-aerial-1':[2652,17,2],'concourse-aerial-2':[2652,19,1],'concourse-aerial-3':[2652,21,4]}),

  'airport-tile-22':terminal(2653,[3,3],'kompaktní terminál s bočním vstupem',
    'Čtvercový prosklený terminál má nízký střešní světlík a modrý boční přístřešek na dvou sloupcích.',()=>[
      box('concrete-plinth',-.37,0,-1.16,9.52,4.5,8.43),
      box('terminal-hall',-.28,4.5,-1.03,9.41,23.75,8.32),
      parapet('terminal-parapet',-.31,-1.1,9.48,8.39,23.75,25.52,.47),
      box('roof-light',4.68,23.75,2.4,8.35,26.86,5.64),
      box('roof-light-cap',4.53,26.86,2.27,8.48,27.33,5.77),
      canopy('entrance-canopy',9.26,1.37,12.4,7.52,5.48,2.87,'x'),
      aerial('canopy-post-1',12.15,3.37,0,2.92),
      aerial('canopy-post-2',12.15,5.75,0,2.92),
    ],{'canopy-post-1':[2653,34,39],'canopy-post-2':[2653,30,42]}),

  'airport-tile-23':terminal(2654,[3,0],'široký terminál s ustupujícími patry',
    'Terminál má půdorys do L, stupňovité prosklené fasády, nízký střešní světlík a modrý vstupní přístřešek.',()=>[
      ...[
        ['concrete-plinth',-2.4,11.35,2.27,15.71,0,5.15],
        ['terminal-floor-1',-2.22,11.15,2.44,15.53,5.15,13.1],
        ['terminal-floor-2',-1.92,10.92,2.6,15.31,13.1,19.95],
        ['terminal-floor-3',-1.52,10.68,2.75,15.06,19.95,24.85],
      ].map(([name,x0,x1,z0,z1,y0,y1])=>({kind:'cells',name,xs:[x0,2.45,x1],zs:[z0,6.74,z1],y0,
        heights:[[null,y1],[y1,y1]]})),
      {kind:'cells',name:'terminal-parapet',xs:[-1.52,-1.03,2.45,2.94,10.19,10.68],
        zs:[2.75,3.24,6.74,7.23,14.57,15.06],y0:24.85,
        heights:[[null,null,26.45,26.45,26.45],[null,null,26.45,null,26.45],
          [26.45,26.45,26.45,null,26.45],[26.45,null,null,null,26.45],[26.45,26.45,26.45,26.45,26.45]]},
      box('roof-light',3.56,24.85,3.94,7.92,28.02,7.86),
      box('roof-light-cap',3.37,28.02,3.76,8.1,28.53,8.07),
      canopy('entrance-canopy',2.5,15.35,8.32,17.95,5.8,2.92,'z'),
      aerial('canopy-post-1',3.13,17.8,0,2.92),
      aerial('canopy-post-2',5.65,17.8,0,2.92),
    ],{'canopy-post-1':[2654,6,40],'canopy-post-2':[2654,11,43]}),
};
