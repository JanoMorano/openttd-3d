// GPL-2.0-only. SE hangars from the OpenGFX station_land.h layers.

const box = (name, x0, y0, z0, x1, y1, z1) =>
  ({kind: 'box', name, x0, y0, z0, x1, y1, z1, bottom: true});

function roofPanel(name, x0, x1, z0, y0, z1, y1, thickness) {
  const top = [[x0,y0,z0],[x1,y0,z0],[x1,y1,z1],[x0,y1,z1]];
  return {kind:'loft', name, quadCap:true, rings:[top.map(([x,y,z])=>[x,y-thickness,z]),top]};
}

function largeHangar() {
  return [
    box('near-wall', -.7, 0, 14.65, 15.9, 19.9, 15.25),
    box('far-wall', -.7, 0, -.2, 14.55, 19.9, .25),
    box('rear-wall', -.7, 0, .25, .05, 19.9, 14.65),
    box('near-portal', 14.85, 0, 13.15, 16, 19.9, 14.65),
    box('far-portal', 14.55, 0, -.2, 16, 19.9, 2.45),
    {kind:'gable', name:'rear-gable', x0:-.7, x1:.05, z0:-.2, z1:15.25,
      eaves:19.9, ridge:29.25, m:6.25, axis:'x'},
    roofPanel('roof-far', -.7, 16, -.25, 20.55, 6.25, 29.7, 1.2),
    roofPanel('roof-near', -.7, 16, 6.25, 29.7, 15.3, 20.55, 1.2),
  ];
}

function smallHangar() {
  return [
    box('near-wall', .25, 0, 14.67, 16, 17.45, 15.35),
    box('far-wall', .25, 0, -.25, 16.28, 17.45, .10),
    box('rear-wall', .25, 0, .10, 1, 17.45, 14.67),
    {kind:'gable', name:'roof', x0:.1, x1:16.42, z0:-.25, z1:15.38,
      eaves:17.45, ridge:25.45, m:6.15, axis:'x', bottom:true,
      ridgeAt:x=>25.45+x*.12},
  ];
}

function hangar(front, rear, name, description, parts, skin) {
  // The farther side is drawn behind the front. Native tile x is trace z.
  return {
    ground:2634, preciseGround:true, name:`Letiště · ${name}`, description,
    components:[{layers:[[rear,0,0,0],[front,0,14,0]], anchor:[0,0],
      uvDensity:6, samplePixelCells:true, parts,
      registeredFacadeDonors:{'far-wall-z0':'near-wall-z1'},
      rearFacadeTile:{source:'near-wall-z1',parts:['rear-wall'],rect:[5,0,9]},
      ...skin}],
  };
}

export const HANGAR_TRACES = {
  'airport-tile-24':hangar(2655,2656,'velký hangár',
    'Prostorový vstup pod sedlovou střechou, dva nosné boky a podlaha z původní odbavovací plochy. Modré pásy navazují přes hřeben. Protější bok přebírá okna ve stejné vzdálenosti od vjezdu a zadní stěna přebírá souvislé plechové panely v celé výšce.',
    largeHangar, {swatches:{'rear-wall':[2655,4,25], 'rear-gable':[2655,17,2]},
      mirroredDonors:{'roof-far-cap':'roof-near-cap'},fullWidthMirror:'roof-far-cap'}),
  'airport-tile-43':hangar(2657,2658,'malý hangár',
    'Dřevěné boky, modrý štít a otevřený vjezd navazují na původní odbavovací plochu. Oba šedé sklony používají stejnou krytinu a modrá barva zůstává na štítu. Okna na bocích mají stejnou vzdálenost od vjezdu a zadní fasáda přebírá celé dřevěné pole s jednou řadou ve stejné výšce.',
    smallHangar, {swatches:{'rear-wall':[2657,4,25]}, mirroredDonors:{'roof-roof-z0':'roof-roof-z1'},
      rearRoofSwatch:{fill:'roof-roof-z1',
        pixels:Array.from({length:16},(_,i)=>[26+i%4,9+Math.floor(i/4)]),
        accepts:(r,g,b)=>Math.max(r,g,b)-Math.min(r,g,b)<=20},
      rearFacadeTile:{source:'near-wall-z1',parts:['rear-wall'],rect:[3,0,45]}}),
};
