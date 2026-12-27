// GPL-2.0-only. Volumes read from the pinned OpenGFX company statue sprite.

// Measure the profile across the drawing and along the viewing direction.
// An increase in depth shifts a point down in the native isometric view.
function profile(name, bands, sides = 8) {
  return {kind:'loft',name,rings:bands.map(([height,across,depth,width,length]) =>
    Array.from({length:sides}, (_, i) => {
      const angle = (i + .5) * 2 * Math.PI / sides;
      const cross = across + width * Math.cos(angle);
      const along = depth + length * Math.sin(angle);
      return [along + cross, height, along - cross];
    }))};
}

// Reuse the two visible facets of each band around all four quarters.
const pedestalDonors=Object.fromEntries([2,2,2,0,2,0,0].flatMap((even,band)=>
  Array.from({length:8},(_,side)=>side).flatMap(side=>{
    const donor=side%2?1:even;
    return side===donor?[]:[[`pedestal-band-${band}-${side}`,`pedestal-band-${band}-${donor}`]];
  })));

export const STATUE_TRACE = {
  sprite:2632, ground:1420, anchor:[0,0], uvDensity:8, samplePixelCells:true, holes:'ground',
  description:'Modrá postava na souměrném kamenném podstavci. Profil paty, světlé pásy a vršek vycházejí ze spritu 2632 a opakují se po čtvrtotáčce.',
  surfaceDonors:pedestalDonors,
  faceSwatch:q=>q.kind.startsWith('pedestal-cap-')?[2632,9,11]:null,
  surfaceSwatches:{pedestal:{
    pixels:Array.from({length:16},(_,i)=>[7+i%4,12+Math.floor(i/4)]),
    replace(rgba,at){
      const [r,g,b,a]=rgba.subarray(at,at+4);
      return a&&b>=88&&b>r*1.55&&b>g*1.3;
    },
  }},
  read:()=>({}),
  parts() {
    return [
      profile('pedestal', [
        [0,1.99], [1.15,2.32], [1.85,2.01], [3.51,1.81],
        [9.07,1.42], [10.24,1.07], [11.9,.68], [19.9,.46],
      ].map(([height,radius])=>[height,.26,7.5,radius,radius])),
      profile('left-leg', [
        [19.81,-.1,7.38,.16,.23],
        [21,-.15,7.37,.13,.26],
        [24.68,.06,7.13,.28,.24],
      ], 6),
      profile('right-leg', [
        [19.81,.42,7.1,.27,.23],
        [21.64,.37,6.77,.13,.16],
        [24.04,.25,6.9,.16,.23],
      ], 6),
      profile('torso', [
        [23.9,.1,6.96,.37,.27],
        [25.28,-.19,6.94,.28,.42],
        [27.85,-.1,6.82,.29,.33],
        [28.98,-.14,6.79,.15,.19],
      ], 6),
      profile('arm', [
        [22.82,-.3,7.13,.13,.15],
        [25.8,-.19,7.25,.1,.17],
        [27.87,-.23,7,.15,.2],
      ], 6),
      profile('head', [
        [28.57,.02,6.76,.15,.18],
        [29.2,.03,6.72,.23,.24],
        [30,.08,6.73,.19,.24],
        [30.2,0,6.73,.13,.19],
      ], 6),
    ];
  },
};
