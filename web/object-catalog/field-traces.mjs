// GPL-2.0-only. Farmland ground from _clear_land_sprites_farmland in clear_land.h.
// DrawTile_Clear adds SlopeToSpriteOffset(tileh), so sprite base+i is slope SPRITE_SLOPES[i].
const SPRITE_SLOPES=[0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,29,23,27,30];
const corners=[[8,'S'],[4,'V'],[2,'J'],[1,'Z']];
export function slopeLabel(slope){
  if(!slope)return 'Rovina';
  const raised=corners.filter(([bit])=>slope&bit).map(([,name])=>name).join('');
  if(slope&16){
    const low=corners.find(([bit])=>!(slope&bit))[1];
    const high={S:'J',J:'S',V:'Z',Z:'V'}[low];
    return `Strmý svah · vrchol ${high}`;
  }
  return `Svah · zvednuté ${raised}`;
}

export function groundSlopeFrames(base,withSlopes=true){
  return (withSlopes?SPRITE_SLOPES:[0]).map((slope,i)=>{
    const ground=base+i;
    return {ground,groundSlope:slope,label:`${slopeLabel(slope)} · #${ground}`};
  });
}

// _clear_land_sprites_farmland: each state starts 19 sprites after the previous one.
const STATES=[
  ['holá zoraná půda','Holá zoraná půda'],
  ['vzcházející osev','Zoraná půda s řádky vzcházejícího osevu'],
  ['mladý porost','Hustý mladý zelený porost'],
  ['vzrostlý porost','Vzrostlý zelený porost'],
  ['dozrávající porost','Dozrávající zelenožlutý porost'],
  ['žloutnoucí porost','Žloutnoucí porost před sklizní'],
  ['zralý porost','Zralý světle hnědý porost'],
  ['strniště','Sklizené strniště'],
  // OpenGFX 8.0 draws SPR_FARMLAND_HAYPACKS with the stubble pixels and no bales.
  ['balíky sena','Strniště po sklizni sena'],
];

export const FIELD_TRACES=Object.fromEntries(STATES.map(([name,lead],state)=>[`scenery-field_sprites-${state}`,{
  name:`Pole · ${name}`,
  description:`${lead} je samotný terén bez prostorových prvků. Rovina a 18 nativních svahů mají výšky rohů a lom dlaždice podle GetPartialPixelZ. Každý trojúhelník nese odstřižené pixely svého původního svahového spritu.`,
  frames:groundSlopeFrames(4126+19*state),
}]));
