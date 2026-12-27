// GPL-2.0-only. DisasterVehicle's child shadow uses the same base sprite table.
const shadows=[
  [1,3905,'Stín vzducholodi'],[3,3908,'Stín malého UFO'],[5,3918,'Stín proudového letadla'],
  [7,3922,'Stín vrtulníku'],[10,3920,'Stín velkého UFO'],[12,3921,'Stín transportního letounu'],
];

export const SHADOW_TRACES=Object.fromEntries(shadows.map(([id,sprite,name])=>[`disaster-${id}`,{
  name,shadow:sprite,sources:[sprite],
  description:`Maska ze spritu ${sprite} je promítnutá na rovinu země. Kresba stínu ztmaví podklad o čtvrtinu stejně jako 32bitové vykreslení herního stínu. Náhled používá rovný terén.`,
}]));
