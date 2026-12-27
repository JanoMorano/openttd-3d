// GPL-2.0-only. How the game draws depots, stations, docks and locks: the ground
// sprite and the building sprites back to front as [sprite,dx,dy,dz], from
// src/table/{track,road,water,station}_land.h. Rows are named as in the catalog.
const X=(a,b)=>[a,b].map((s,i)=>[s,0,i*15]),Y=(a,b)=>[a,b].map((s,i)=>[s,i*15,0]);
const water=4061,railX=1012,railY=1011,roadX=1314,roadY=1313,grass=3981;
const each=(name,rows)=>rows.map((row,i)=>[`${name}-${i}`,row]);
export const STRUCTURES=Object.fromEntries([
  // NE, SE, SW, NW: the direction of the door
  ...each('rail-depot',[[grass,[1067,2,13]],[railY,[1063,2,2],[1064,13,2]],[railX,[1065,2,2],[1066,2,13]],[grass,[1068,13,2]]]),
  ...each('road-depot',[[2634,[1412,0,15]],[2634,[1408,0,0],[1409,15,0]],[2634,[1410,0,0],[1411,0,15]],[2634,[1413,15,0]]]),
  // Northern half along x and y, then the southern half; the catalog lists each twice.
  ...each('ship-depot',[0,1,2,3].map(i=>[water,i%2?[4073,15,0]:[4072,0,15]])),
  ...[4,5,6,7].map(i=>[`ship-depot-${i}`,[water,...(i%2?Y(4075,4071):X(4074,4070))]]),
  // Slope docks stand on the native shore slope.
  ...each('dock',[[5939,[2727,0,4]],[5945,[2728,4,0]],[5948,[2729,0,4]],[5942,[2730,4,0]],[water,[2731,0,4]],[water,[2732,4,0]]]),
  ...each('truck-stop',[
    [2708,[2720,2,0],[2716,13,0],[2712,0,15]],[2709,[2717,0,0],[2721,0,3],[2713,15,3]],
    [2710,[2718,0,0],[2714,3,0],[2722,3,15]],[2711,[2715,0,0],[2723,15,2],[2719,0,13]],
    [roadX,[5984,0,0],[5985,0,13]],[roadY,[5983,0,0],[5982,13,0]]]),
  ...each('bus-stop',[
    [2692,[2696,2,0],[2700,13,0],[2704,0,13]],[2693,[2701,0,0],[2697,0,3],[2705,13,3]],
    [2694,[2702,0,0],[2706,3,0],[2698,3,15]],[2695,[2707,0,0],[2699,15,2],[2703,0,13]],
    [roadX,[5980,0,0],[5981,0,13]],[roadY,[5979,0,0],[5978,13,0]]]),
  // The glass of the roof (1083-1086) only darkens what is behind it, so it has no picture.
  ...each('rail-station',[
    [railX,[1070,0,0],[1072,0,11]],[railY,[1071,0,0],[1069,11,0]],
    [railX,[1073,0,0],[1072,0,11]],[railY,[1074,0,0],[1069,11,0]],
    [railX,[1076,0,0],[1072,0,11],[1079,0,0,16]],[railY,[1077,0,0],[1069,11,0],[1080,0,0,16]],
    [railX,[1070,0,0],[1078,0,11],[1081,0,0,16]],[railY,[1071,0,0],[1075,11,0],[1082,0,0,16]]]),
  ...each('rail-waypoint',[[railX,[4974,0,0],[4975,0,11]],[railY,[4976,0,0],[4977,11,0]]]),
  ...each('road-waypoint',[[roadX,[6143,0,0],[6144,0,13]],[roadY,[6142,0,0],[6141,13,0]]]),
  // Middle, lower and upper part; NE, SE, SW, NW each.
  ...each('lock',[[5329,...X(5333,5337)],[5328,...Y(5332,5336)],[5330,...X(5334,5338)],[5331,...Y(5335,5339)],
    [water,...X(5341,5345)],[water,...Y(5340,5344)],[water,...X(5342,5346)],[water,...Y(5343,5347)],
    [water,...X(5349,5353)],[water,...Y(5348,5352)],[water,...X(5350,5354)],[water,...Y(5351,5355)]]),
  ['buoy-0',[water,[693,4,-1]]],
  ['oilrig-station-0',[water]],
]);

// Railway bridges along x, one level above flat ground: northern ramp, three spans
// as [far side with the deck, near side, pillar] and the southern ramp
// (src/table/bridge_land.h, DrawBridgeMiddle). Some types differ only by a palette.
const spans=(north,south,...middle)=>{
  const at=(n,t,dy=0,dz=0)=>[n,16*t,dy,dz],near=k=>middle.map((m,i)=>m[k]&&at(m[k],i+1,12,5)).filter(Boolean);
  return {tiles:5,frames:[{ground:[0,1,2,3,4].map(t=>at(grass,t)),pillar:near(2),far:[at(north,0),...middle.map((m,i)=>at(m[0],i+1,0,5)),at(south,4)],near:near(1)}]};
};
const same=m=>[m,m,m],suspension=[[2473,2463,2481],[2486,2490,2492],[2474,2464,2482]];
const cantilever=[[2509,2521,0],[2508,2520,2526],[2507,2519,2525]],tube=[[2571,2561,0],[2570,2560,2566],[2569,2559,2565]];
const bridges=[spans(2538,2539,...same([2546,2550,2552])),...[same([2493,2497,2505]),same([2499,2503,2505]),suspension,suspension,suspension,
  cantilever,cantilever,cantilever,same([2553,2557,2505]),tube,tube,tube].map(m=>spans(2442,2441,...m))];
// Tunnels leading NE, SE, SW, NW into the hill, so the mouth is opposite: the cut with the track is the ground, the portal stands in front.
const tunnel=base=>({tiles:1,frames:[0,1,2,3].map(d=>({ground:[[base+2*d,0,0]],portal:[[base+2*d+1,15,15]]}))});
// Signals facing SW on the right of a track along x: stop, proceed.
const signal=base=>({tiles:1,frames:[0,1].map(go=>({ground:[[railX,0,0]],signal:[[base+go,11,13]]}))});
// Crossings are one ground drawing, open and closed: the warning lights are painted in it.
const crossing=base=>({tiles:1,frames:[0,2].map(shut=>({ground:[[base+shut,0,0]]}))});
/** Structures over several tiles or with several pictures: per frame the named layers back to front. */
export const FRAMED={
  ...Object.fromEntries(bridges.map((b,i)=>[`bridge-${i}`,b])),
  ...Object.fromEntries([2365,2365,2373,2381,2389,2389].map((b,i)=>[`tunnel-${i}`,tunnel(b)])),
  ...Object.fromEntries([[1275,5136],[5088,5152],[5104,5168],[5120,5184],[5200,5264],[5216,5280]].flatMap((v,t)=>v.map((b,i)=>[`signal-${t}-${i}`,signal(b)]))),
  ...Object.fromEntries([1370,1370,1382,1394].flatMap((b,t)=>[0,1].map(axis=>[`crossing-${t}-${axis}`,crossing(b+axis)]))),
};
export const isStructure=id=>id in STRUCTURES||id in FRAMED;
export const structureTiles=id=>Array.from({length:FRAMED[id]?.tiles??1},(_,i)=>[0,16*i,id]);
const place=([n,dx,dy,dz=0])=>[n,dy-dz/2,dx-dz/2];

/** Drawing layers [sprite,x,z] in trace units; every building sprite is also a source of its own: a, b, c. */
export function structureLayers(id,frame=0){
  if(id in FRAMED){
    const {frames}=FRAMED[id],{ground,...rest}=Object.fromEntries(Object.entries(frames[Math.min(frame,frames.length-1)]).map(([k,l])=>[k,l.map(place)]));
    const sprite=Object.values(rest).flat();
    return {ground,sprite,...rest,all:[...ground,...sprite]};
  }
  const [ground,...sprites]=STRUCTURES[id],sprite=sprites.map(place);
  return {ground:[[ground,0,0]],sprite,...Object.fromEntries(sprite.map((l,i)=>['abc'[i],[l]])),all:[[ground,0,0],...sprite]};
}
