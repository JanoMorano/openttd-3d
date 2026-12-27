// GPL-2.0-only. Volumes read from the pinned OpenGFX object sprites.
import {STATUE_TRACE} from './map-object-statue.mjs';
import {TRANSMITTER_OBJECT_TRACE,TRANSMITTER_TRACE} from './map-object-transmitter.mjs';
import {HQ_TRACES} from './map-object-hq.mjs';
import {AQUEDUCT_TRACE} from './map-object-aqueduct.mjs';
import {BULLDOZER_TRACE} from './map-object-bulldozer.mjs';
import {SUBMARINE_TRACES} from './map-object-submarines.mjs';
import {UFO_TRACES} from './map-object-ufo.mjs';
import {AIRCRAFT_TRACES} from './map-object-aircraft.mjs';
import {AIRSHIP_TRACE} from './map-object-airship.mjs';
import {PARTICLE_TRACES} from './map-object-particles.mjs';
import {SHADOW_TRACES} from './map-object-shadows.mjs';
import {OIL_RIG_TRACE,OIL_RIG_TILE_TRACES} from './industry-oil-rig.mjs';
import {OIL_WELLS_TRACE,OIL_WELL_TILES} from './industry-oil-wells.mjs';
import {BANK_TRACES} from './industry-bank.mjs';
import {FOOD_PLANT_TRACES} from './industry-food-plant.mjs';
import {PAPER_MILL_TRACES} from './industry-paper-mill.mjs';
import {GOLD_MINE_TRACES} from './industry-gold-mine.mjs';
import {DIAMOND_MINE_TRACES} from './industry-diamond-mine.mjs';
import {IRON_MINE_TRACES} from './industry-iron-mine.mjs';
import {PLANTATION_TRACES} from './industry-plantation.mjs';
import {WATER_TRACES} from './industry-water.mjs';
import {TROPIC_FACTORY_TRACES} from './industry-tropic-factory.mjs';
import {FARM_TRACES} from './industry-farm.mjs';
import {LUMBER_MILL_TRACES} from './industry-lumber-mill.mjs';
import {CANDYFLOSS_TRACES} from './industry-candyfloss.mjs';
import {CANDY_FACTORY_TRACES} from './industry-candy-factory.mjs';
import {TOYLAND_GROVE_TRACES} from './industry-toyland-groves.mjs';
import {TOY_SHOP_TRACES} from './industry-toy-shop.mjs';
import {TOY_FACTORY_TRACES} from './industry-toy-factory.mjs';
import {PLASTIC_FOUNTAIN_TRACES} from './industry-plastic-fountain.mjs';
import {FIZZY_BUBBLE_TRACES} from './industry-fizzy-bubbles.mjs';
import {SWEET_MINE_TRACES} from './industry-sweet-mines.mjs';
import {COAL_MINE_TRACES} from './industry-coal-mine.mjs';
import {BLENDER_TRACES,applyBlenderTiles,applyScenes,applyBlenderStages} from './blender/blender-traces.mjs';
import {trackTraces} from './blender/tracks.mjs';
import {vehicleTraces} from './blender/vehicle.mjs';
import {POWER_STATION_TRACES} from './industry-power-station.mjs';
import {TIMBER_TRACES} from './industry-timber.mjs';
import {OIL_REFINERY_TRACES} from './industry-oil-refinery.mjs';
import {PRINTING_WORKS_TRACES} from './industry-printing-works.mjs';
import {STEEL_MILL_TRACES} from './industry-steel-mill.mjs';
import {COPPER_MINE_TRACES} from './industry-copper-mine.mjs';
import {HANGAR_TRACES} from './airport-hangar-traces.mjs';
import {JETWAY_COMPONENTS} from './airport-jetway-traces.mjs';
import {TERMINAL_TRACES} from './airport-terminal-traces.mjs';
import {WINDSOCK_FRAMES} from './airport-windsock-traces.mjs';
import {RADAR_FRAMES} from './airport-radar-traces.mjs';
import {SMALL_AIRPORT_TRACES} from './airport-small-traces.mjs';
import {FIELD_FENCE_TRACES} from './field-fence-traces.mjs';
import {FIELD_TRACES,groundSlopeFrames,slopeLabel} from './field-traces.mjs';
import {atHeight} from './sprite-trace.mjs';

const box=(name,x0,y0,z0,x1,y1,z1)=>({kind:'box',name,x0,y0,z0,x1,y1,z1});

// Station display entries with a flat ground sprite and no child or structure.
const airportGround=[
  [0,2634,'odbavovací plocha'],
  [4,2636,'pojezdová dráha · západní okraj'],[5,2637,'pojezdová dráha · jižní okraj'],
  [6,2638,'křížení · jižní díl'],[7,2639,'křížení · západní díl'],
  [8,2640,'pojezdová dráha · sever–jih'],[9,2641,'křížení · východní díl'],
  [10,2642,'pojezdová dráha · východní okraj'],[11,2643,'pojezdová dráha · severní okraj'],
  [12,2644,'pojezdová dráha · východ–západ'],[29,3981,'travnatá plocha'],
  [37,2670,'travnaté letiště · plocha B'],[38,2671,'travnaté letiště · plocha C'],
  [45,2649,'konec vzletové dráhy'],[46,2646,'výjezd ze vzletové dráhy'],
];

// The two native fence drawings are opposite slopes of the same assembly.
function fence(sprite){
  const member=(name,a,y,b,c,h,d)=>sprite===2663?box(name,a,y,b,c,h,d):box(name,b,y,a,d,h,c);
  const posts=Array.from({length:9},(_,i)=>{
    const along=Math.min(15.91,.262+i*2);
    return member('fence-post-'+i,along-.09,0,.62,along+.09,4.713,.944);
  });
  const rails=[[2.253,3.105],[4.6,5.2]].map(([low,high],i)=>
    member('fence-rail-'+i,.34,low,.829,15.92,high,.993));
  return [...posts,...rails];
}

const airportFences=[
  [2664,[0,0],'severozápadním',[[1,2634],[49,2649],[50,2646]]],
  [2663,[0,15],'jihozápadním',[[2,2634],[13,2643],[36,2669]]],
  [2664,[15,0],'jihovýchodním',[[14,2645],[15,2646],[16,2647],[17,2648],[18,2649],[40,2673],[41,2674],[42,2675],[65,2634]]],
  [2663,[0,0],'severovýchodním',[[30,3981],[48,2634],[56,2634]]],
];

const fenceLayer=(sprite,x,z)=>({sprite,anchor:[x,z],uvDensity:6,samplePixelCells:true,parts:()=>fence(sprite)});
const northWest=fenceLayer(2664,0,0),northEast=fenceLayer(2663,0,0);
const southWest=fenceLayer(2663,0,15),southEast=fenceLayer(2664,15,0);
function movingAirport(ground,name,description,poses,fence){
  return {ground,preciseGround:true,fixedPreview:poses===RADAR_FRAMES,name:`Letiště · ${name}`,description,
    frames:poses.map((pose,i)=>({label:`Snímek ${i+1} · #${pose.sprite}`,components:[pose,fence]}))};
}
const windsockDescription='Větrný praporek má pevný stožár a čtyři prostorové tvary látky podle původních spritů. Přepínač ukazuje jednotlivé snímky nad stejným podkladem a plotem.';
const radarDescription='Otočná anténa má šest samostatných příček a nepohyblivý ocelový stožár. Odvrácené plochy příček mají dvanáct pásů zarovnaných podél antény podle širokého záběru #2683 a barev dané polohy. Stožár má stejnou základnu a UV ve všech dvanácti polohách. Kamera má stejné ukotvení a měřítko.';
const apronPad={sprite:4982,anchor:[6,10],uvDensity:8,samplePixelCells:true,parts:()=>[
  {kind:'loft',name:'helipad',rings:[[0,1],[.3,.98]].map(([y,scale])=>Array.from({length:16},(_,i)=>{
    const angle=i*Math.PI/8;
    return [2.625+6.775*scale*Math.cos(angle),y,-2.63125+6.8375*scale*Math.sin(angle)];
  }))},
]};
const paintedPad=[[5966,1,0,2]];
const officeTrim=(colour)=>({lower:.15,upper:.30,colour,fallback:0x838583ff,
  isBand:(rgba,i)=>rgba[i]>rgba[i+1]+11&&rgba[i+1]>rgba[i+2]+9});
const plantTrim=colour=>({lower:.08,upper:.35,colour,fallback:0x525052ff,
  isBand:(rgba,i)=>rgba[i+2]>rgba[i+1]+25&&rgba[i+1]>rgba[i]+16});
const heliOffice={sprite:2095,anchor:[3,3],uvDensity:7,samplePixelCells:true,
  surfaceSwatches:{'office-roof':{
    pixels:Array.from({length:16},(_,i)=>[19+i%4,3+Math.floor(i/4)]),
    replace:(rgba,i)=>rgba[i+2]>rgba[i+1]+25&&rgba[i+1]>rgba[i]+16,
  }},horizontalBands:{
    'office-windows-z0':officeTrim(0x68502cff),'office-windows-z1':officeTrim(0x68502cff),
    'office-windows-x0':officeTrim(0x98845cff),'office-windows-x1':officeTrim(0x98845cff),
    'roof-plant-z0':plantTrim(0x3878bcff),'roof-plant-z1':plantTrim(0x3878bcff),
    'roof-plant-x0':plantTrim(0x64ace0ff),'roof-plant-x1':plantTrim(0x64ace0ff),
  },parts:()=>[
  box('office-base',-.45,0,-1.61,9.2,2.1,6.64),
  box('office-windows',-.4,2.1,-1.56,9.15,10.5,6.59),
  box('office-roof',-.48,10.5,-1.64,9.23,11.6,6.67),
  box('roof-access',.55,11.6,2.7,2.95,13.15,4.5),
  box('roof-plant',4.675,11.6,.425,7.175,14.9,3.425),
]};
const controlTower={sprite:2651,anchor:[3,3],uvDensity:6,samplePixelCells:true,parts:()=>{
  const octagon=(name,bands)=>({kind:'loft',name,rings:bands.map(([y,r])=>
    Array.from({length:8},(_,i)=>{const a=(i+.5)*Math.PI/4;return [5+r*Math.cos(a),y,Math.max(-3,3.98+r*Math.sin(a))];}))});
  return [
    box('tower-base',.08,0,-.43,9.85,1.75,8.94),
    box('tower-base-windows',.15,1.75,-.36,9.78,9.95,8.87),
    box('tower-base-roof',.05,9.95,-.46,9.88,11.15,8.97),
    box('entrance-canopy',9.76,3.65,1.36,11.05,4.32,5.35),
    octagon('tower-shaft',[[11.15,2.28],[34.0,2.28]]),
    octagon('control-deck',[[34,2.68],[35.8,4.62],[40.6,6.38],[43.85,7.8],[49,7.8]]),
    octagon('control-cab',[[49,5.42],[55.2,5.42],[58.0,4.57]]),
    octagon('control-roof',[[58,4.57],[60.25,3.85],[63.1,1.78]]),
    ...[[4.3,3.75,67],[6.0,4.05,68.15],[4.6,1.0,63.15],[7.35,6.0,61.3],[1.55,3.9,62.12]].map(([x,z,y],i)=>
      box('control-aerial-'+i,x-.125,57.8,z-.125,x+.125,y,z+.125)),
  ];
}};
const roofLights=[[32,5],[40,5],[28,7],[44,7],[28,11],[44,11],[32,13],[40,13]];
const rooftopHeliport={sprite:2633,anchor:[0,0],uvDensity:7,samplePixelCells:true,
  swatches:Object.fromEntries(roofLights.map(([x,y],i)=>['heliport-light-'+i,[2633,x,y]])),parts:()=>{
  const deck=(name,bands)=>({kind:'loft',name,rings:bands.map(([y,x0,z0,x1,z1,c])=>
    [[x0+c,y,z0],[x1-c,y,z0],[x1,y,z0+c],[x1,y,z1-c],
      [x1-c,y,z1],[x0+c,y,z1],[x0,y,z1-c],[x0,y,z0+c]])});
  return [
    box('heliport-plaza',0,0,0,16,.22,16),
    box('heliport-podium',2.92,.22,.72,14.58,29.3,15.46),
    box('heliport-podium-roof',2.86,29.3,.66,14.64,30.05,15.52),
    box('heliport-tower',2.96,30.05,.72,14.58,55.85,11.86),
    deck('heliport-roof-edge',[[55.85,2.88,.64,14.66,11.94,.76],[59.7,3.54,1.30,14.0,11.28,1.16]]),
    box('heliport-roof-marking',4.45,59.7,2.1,12.1,59.76,9.7),
    ...roofLights.map(([x,y],i)=>{
      const [a,,b]=atHeight(60,x+.5,y+.5,[-31,-56]);
      return box('heliport-light-'+i,a-.3,59.74,b-.3,a+.3,60,b+.3);
    }),
  ];
}};
const airportLayered=[
  [20,3981,'řídicí věž s plotem',[controlTower,southWest]],
  [25,2635,'nástupní most u stání s plotem',[JETWAY_COMPONENTS[25],northWest]],
  [26,2635,'nástupní most u stání',[JETWAY_COMPONENTS[26]]],
  [27,2634,'šikmý nástupní most',[JETWAY_COMPONENTS[27]]],
  [28,2634,'krytá chodba pro cestující',[JETWAY_COMPONENTS[28]]],
  [32,3981,'vysílač s plotem',[TRANSMITTER_TRACE,northEast]],
  [44,3981,'střešní heliport',[rooftopHeliport]],
  [47,2634,'řídicí věž',[controlTower]],
  [53,2634,'kruhový heliport s jihozápadním plotem',[apronPad,southWest]],
  [54,2634,'kruhový heliport se severozápadním plotem',[apronPad,northWest]],
  [55,2634,'kruhový heliport',[apronPad]],
  [57,2649,'konec dráhy · severozápad a jihozápad',[northWest,southWest]],
  [58,2649,'konec dráhy · jihozápad a jihovýchod',[southWest,southEast]],
  [59,2649,'konec dráhy · severozápad a severovýchod',[northWest,northEast]],
  [60,2649,'konec dráhy · severovýchod a jihovýchod',[northEast,southEast]],
  [61,2634,'kruhový heliport se dvěma ploty',[apronPad,northEast,southEast]],
  [62,2634,'odbavovací plocha · protilehlé ploty',[northEast,southWest]],
  [63,2634,'kancelář heliportu se dvěma ploty',[northWest,northEast,heliOffice]],
  [64,2634,'kancelář heliportu se severozápadním plotem',[northWest,heliOffice]],
  [66,2634,'značení H · jihozápad a jihovýchod',[southWest,southEast],paintedPad],
  [67,2634,'značení H · jihozápad a severozápad',[southWest,northWest],paintedPad],
  [68,2634,'značení H · severozápadní plot',[northWest],paintedPad],
  [69,2634,'kancelář heliportu',[heliOffice]],
  [70,2634,'odbavovací plocha · severovýchod a jihovýchod',[northEast,southEast]],
  [71,2634,'přechod z asfaltu do trávy · západ',[],[[5968,0,0,0]]],
  [72,2634,'přechod z asfaltu do trávy · východ',[],[[5967,0,0,0]]],
];

// DrawRoughLandTile uses the hash-selected table on flats and base + slope elsewhere.
const roughGround=[4000,4019,4020,4021,4022,4000,4019,4020];

// DrawShoreTile uses these offsets from SPR_SHORE_BASE. Diagonal saddles 16 and 17 are unused.
const shoreOffsets=[[1,1],[2,2],[3,3],[4,4],[6,6],[7,7],[8,8],[9,9],
  [11,11],[12,12],[13,13],[14,14],[23,0],[27,5],[29,10],[30,15]];

const flatTerrain=[
  [3924,[0,1,2,3],'Holá půda'],
  [3981,[0,1,2,3],'Hustá tráva'],
  [4000,[0,1,2,3],'Hrubý povrch'],
  [4023,[0,1,2,3],'Skalnatý povrch'],
  [4126,[0,1,2,3],'Holá zoraná půda'],
  [4550,[2],'Plná vrstva pouště'],
  [4550,[1],'Plná vrstva sněhu'],
];

export const MAP_OBJECT_TRACES={
  aqueduct:AQUEDUCT_TRACE,
  'scenery-fence_sprites-6':{empty:true,name:'Plot 6 · rezervováno'},
  'effect-8':BULLDOZER_TRACE,
  ...SUBMARINE_TRACES,
  ...UFO_TRACES,
  ...AIRCRAFT_TRACES,
  ...PARTICLE_TRACES,
  ...SHADOW_TRACES,
  'industry-5':OIL_RIG_TRACE,
  ...OIL_RIG_TILE_TRACES,
  'industry-11':OIL_WELLS_TRACE,
  ...OIL_WELL_TILES,
  ...BANK_TRACES,
  ...FOOD_PLANT_TRACES,
  ...PAPER_MILL_TRACES,
  ...GOLD_MINE_TRACES,
  ...DIAMOND_MINE_TRACES,
  ...IRON_MINE_TRACES,
  ...PLANTATION_TRACES,
  ...WATER_TRACES,
  ...TROPIC_FACTORY_TRACES,
  ...FARM_TRACES,
  ...LUMBER_MILL_TRACES,
  ...CANDYFLOSS_TRACES,
  ...CANDY_FACTORY_TRACES,
  ...TOYLAND_GROVE_TRACES,
  ...TOY_SHOP_TRACES,
  ...TOY_FACTORY_TRACES,
  ...PLASTIC_FOUNTAIN_TRACES,
  ...FIZZY_BUBBLE_TRACES,
  ...SWEET_MINE_TRACES,
  ...COAL_MINE_TRACES,
  ...POWER_STATION_TRACES,
  ...TIMBER_TRACES,
  ...OIL_REFINERY_TRACES,
  ...PRINTING_WORKS_TRACES,
  ...STEEL_MILL_TRACES,
  ...COPPER_MINE_TRACES,
  // Blender shapes replace the recipe industry tiles above (blender/blender-traces.mjs).
  ...BLENDER_TRACES,
  'disaster-0':AIRSHIP_TRACE,
  ...HQ_TRACES,
  ...HANGAR_TRACES,
  ...TERMINAL_TRACES,
  ...SMALL_AIRPORT_TRACES,
  ...FIELD_FENCE_TRACES,
  ...FIELD_TRACES,
  ...Object.fromEntries(roughGround.map((sprite,slot)=>[`scenery-rough_sprites-${slot}`,{
    name:`Hrubý povrch ${slot}`,
    description:slot===0?'Základní hrubý povrch se skládá z roviny a 18 nativních svahů. Pixely příslušného spritu 4000–4018 jsou promítnuté na dva trojúhelníky dlaždice.':
      `Nativní rovinná varianta hrubého povrchu v pozici ${slot} tabulky TileHash. Dva trojúhelníky nesou původní pixely spritu ${sprite}.`,
    frames:groundSlopeFrames(sprite,slot===0),
  }])),
  ...Object.fromEntries([4023,4042].map((sprite,slot)=>[`scenery-rock_sprites-${slot}`,{
    name:`Skalnatý povrch ${slot+1}`,
    description:`Samostatná nativní sada skalnatého povrchu ${sprite}–${sprite+18}. Rovina a 18 svahů mají vlastní původní texturu a rohové výšky podle hry.`,
    frames:groundSlopeFrames(sprite),
  }])),
  'terrain-slopes':{
    name:'Travnaté svahy',
    description:'Nativní sada 3981–3999 pro hustý travnatý povrch. Každý stav používá původní texturu na dvojici trojúhelníků se sdílenými rohy dlaždice.',
    frames:groundSlopeFrames(3981),
  },
  ...Object.fromEntries(flatTerrain.flatMap(([sprite,climates,ground],kind)=>climates.map(climate=>[`terrain-${kind}-${climate}`,{
    description:`${ground} má dva rovinné trojúhelníky s původní texturou spritu ${sprite} z příslušné krajiny.`,
    frames:groundSlopeFrames(sprite,false),
  }]))),
  'water-0':{
    name:'Moře',description:'Rovná mořská hladina z původního spritu 4061.',frames:groundSlopeFrames(4061,false),
  },
  'water-1':{
    name:'Kanál',description:'Základní rovná hladina z původního spritu 4061. Hráze hra dokresluje podle sousedních dlaždic.',
    frames:groundSlopeFrames(4061,false),
  },
  'water-2':{
    name:'Řeka',description:'Základní rovná hladina z původního spritu 4061. Břehy a svahové říční sprity hra vybírá samostatně.',
    frames:groundSlopeFrames(4061,false),
  },
  'water-3':{
    name:'Pobřeží',
    description:'Šestnáct pobřežních svahů v pořadí podle nativních hodnot sklonu. Původní břeh i voda jsou promítnuté na dva terénní trojúhelníky. Sprity 5952 a 5953 hra pro pobřeží nepoužívá.',
    frames:shoreOffsets.map(([groundSlope,offset])=>({ground:5936+offset,groundSlope,label:`${slopeLabel(groundSlope)} · #${5936+offset}`})),
  },
  'airport-0':{
    airportLayout:0,
    description:'Nativní sestava 4 × 3 s venkovským terminálem, hangárem, ranvejí a výchozím snímkem větrného praporku. Další polohy jsou u dlaždice 39.',
  },
  'airport-1':{
    airportLayout:1,
    description:'Nativní sestava 6 × 6 s městskými terminály, odbavovací plochou a výchozím snímkem radaru. Další polohy jsou u dlaždice 31.',
  },
  // The native 1 × 1 layout consists of APT_HELIPORT (44) at the origin.
  'airport-2':{
    ground:3981,components:[rooftopHeliport],preciseGround:true,
    description:'Nativní sestava 1 × 1 používá prostorovou budovu a osm střešních světel ze schválené dlaždice 44.',
  },
  'airport-3':{
    airportLayout:3,
    description:'Nativní sestava 6 × 6 se dvěma ranvejemi a výchozím snímkem radaru. Další polohy jsou u dlaždice 52.',
  },
  'airport-4':{
    airportLayout:4,
    description:'Nativní sestava 7 × 7 s nástupními mosty, odbavením a výchozím snímkem radaru. Další polohy jsou u dlaždice 51.',
  },
  'airport-5':{
    airportLayout:5,
    description:'Nativní sestava 5 × 4 přebírá 20 dlaždic ranveje, pojížděcích ploch, věže, hangáru a kruhového heliportu s původními texturami.',
  },
  'airport-6':{
    airportLayout:6,
    description:'Nativní sestava 2 × 2 s kanceláří, hangárem, kruhovým heliportem a odbavovací plochou.',
  },
  'airport-7':{
    airportLayout:7,
    description:'Nativní sestava 9 × 11 se dvěma protilehlými dráhami, terminály, radarem a větrným praporkem. Sestava používá výchozí snímky z dlaždic 52 a 73.',
  },
  'airport-8':{
    airportLayout:8,
    description:'Nativní sestava 4 × 2 s hangárem, kanceláří, značenými přistávacími plochami a návaznými ploty.',
  },
  'airport-9':{
    name:'Ropná plošina · staniční dlaždice',
    description:'Nativní staniční dlaždice používá rovnou vodní hladinu ze spritu 4061. Konstrukce plošiny patří k tovární kartě OIL RIG (industry-5).',
    frames:groundSlopeFrames(4061,false),
  },
  'airport-tile-31':movingAirport(3981,'radar na trávě',radarDescription,RADAR_FRAMES,southWest),
  'airport-tile-39':movingAirport(2672,'větrný praporek u odbavovací plochy',windsockDescription,WINDSOCK_FRAMES,northEast),
  'airport-tile-51':movingAirport(2634,'radar s jihozápadním plotem',radarDescription,RADAR_FRAMES,southWest),
  'airport-tile-52':movingAirport(2634,'radar se severovýchodním plotem',radarDescription,RADAR_FRAMES,northEast),
  'airport-tile-73':movingAirport(3981,'větrný praporek na trávě',windsockDescription,WINDSOCK_FRAMES,northEast),
  ...Object.fromEntries(airportLayered.map(([id,ground,name,components,groundOverlays])=>[`airport-tile-${id}`,{
    ground,components,groundOverlays,preciseGround:true,name:`Letiště · ${name}`,
    description:components.includes(apronPad)?'Nízký kruhový podstavec se značením z původního spritu.'+(components.length>1?' Ukotvené sloupky a příčky jsou samostatné.':''):
      components.includes(controlTower)?'Řídicí věž má prosklenou kabinu, rozšířený ochoz, nosný dřík a samostatné střešní antény.':
      components.includes(rooftopHeliport)?'Členitá prosklená budova se severním ustoupením. Osvětlené přistávací značení je na vystouplé střešní plošině.':
      components.includes(heliOffice)?'Nízká kancelář heliportu má zasklený pás a dva samostatné střešní nástavce. Zlatavé lemování vede ve stejné výšce podél všech čtyř fasád. Modré lemování zůstává na zvýšeném zařízení. Fasády i střecha používají odstíny z původního spritu.':
      groundOverlays?'Původní překryv je promítnutý do povrchu v nativním posunu. Případné ploty mají vlastní prostorovou geometrii.':
        'Samostatné prostorové vrstvy příslušenství jsou umístěné podle nativní tabulky. Každá používá UV texturu z vlastního spritu.',
  }])),
  ...Object.fromEntries(airportFences.flatMap(([sprite,anchor,side,entries])=>entries.map(([id,ground])=>
    [`airport-tile-${id}`,{sprite,ground,anchor,uvDensity:6,samplePixelCells:true,preciseGround:true,
      name:`Letiště · díl ${id} s ${side} plotem`,
      description:'Původní značení povrchu, modré sloupky a dvě prostorové příčky ve směru podle nativní dlaždice.',
      parts:()=>fence(sprite)}]))),
  'object-0':TRANSMITTER_OBJECT_TRACE,
  'object-2':STATUE_TRACE,
  'airport-tile-3':{ground:2635,centredGroundMarking:true,name:'Letiště · stání letadla',
    description:'Bílý obrys je vystředěný na čtvercové dlaždici. Čtyři strany používají symetricky rozmístěné původní pixely spritu 2635.'},
  ...Object.fromEntries(airportGround.map(([id,ground,name])=>[`airport-tile-${id}`,{ground,
    name:`Letiště · ${name}`,
    description:'Značení a materiál jsou odečtené z původního podkladového spritu v dlaždicové orientaci.'}])),
  'object-1':{
    sprite:2602,ground:3962,anchor:[4,4],uvDensity:6,samplePixelCells:true,holes:'ground',
    description:'Osmiboká věž s oddělenou lucernou, stříškou a přístavkem. Boky věže přebírají celé výškové pásy z viditelných stěn. Opačná střešní plocha používá zrcadlenou krytinu ze spritu 2602.',
    surfaceDonors:Object.fromEntries(Array.from({length:5},(_,band)=>[[2,1],[3,7],[5,1],[6,7]]
      .map(([face,donor])=>[`tower-band-${band}-${face}`,`tower-band-${band}-${donor}`])).flat()),
    mirroredRoofSlopes:['annex-roof-roof-x0'],
    read:()=>({}),parts(){
      const octagon=(name,bands)=>({kind:'loft',name,rings:bands.map(([y,r])=>
        Array.from({length:8},(_,i)=>{const a=(i+.5)*Math.PI/4;return [4.75+r*Math.cos(a),y,-.75+r*Math.sin(a)];}))});
      return [
        octagon('tower',[[0,2.44],[12,2.44],[14,2.3],[27,2.12],[28,2.08],[39.5,1.93]]),
        octagon('gallery',[[39.5,2.15],[41,2.5],[43,2.06]]),
        octagon('lantern',[[43,1.6],[49,1.6]]),
        octagon('lantern-roof',[[49,2.02],[51,1.45],[52.3,.46]]),
        box('annex',-2.4,0,-.8,2.65,8,8.52),
        {kind:'gable',name:'annex-roof',x0:-2.57,z0:-.92,x1:2.8,z1:8.7,eaves:8,ridge:12.4,axis:'z',m:.08,bottom:true},
      ];
    },
  },
  'object-3':{
    sprite:4790,ground:3924,anchor:[8,8],uvDensity:8,samplePixelCells:true,holes:'ground',
    description:'Tenká modrá vlajka na stožáru. Líc i rub používají pixely původního spritu. Barva odpovídá zdrojovému náhledu OpenGFX.',
    read:()=>({}),parts(){
      return [box('stake',.02,0,-.31,.27,9.75,.05),
        box('flag',-.09,4.75,-1.85,.09,9.75,1.47)];
    },
  },
};
// The rig itself is an industry; the game draws only the sea under its station.
MAP_OBJECT_TRACES['oilrig-station-0']={category:2,ground:4061,preciseGround:true,name:'Přístav ropné plošiny',
  description:'Hra tady kreslí jen moře; samotná plošina je průmysl.'};
applyBlenderTiles(MAP_OBJECT_TRACES);
applyScenes(MAP_OBJECT_TRACES);
Object.assign(MAP_OBJECT_TRACES,trackTraces(),vehicleTraces());
applyBlenderStages(MAP_OBJECT_TRACES);
