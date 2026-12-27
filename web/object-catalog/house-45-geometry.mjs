// GPL-2.0-only. Snow-covered variant of the L-shaped flats, OpenGFX 4420/4421/4422/4423.
import {buildHouse44Stages} from './house-44-geometry.mjs';
export const HOUSE45_NATIVE_STAGES=[0,2,3,4];
export const HOUSE45_PHASE_SOURCES=[4420,4421,4421,4422,4423];
export const HOUSE45_PHASES=[
  {name:'Nízké obvodové zdi',reference:4420,description:'Základová deska a nízké šedé obvodové zdi obou křídel.',referenceNote:'Odpovídá nativnímu stavu 0 (4420), sdílenému s house-44.'},
  {name:'Navržené první podlaží',reference:4421,description:'Jedno otevřené podlaží obou křídel se stropní deskou.',referenceNote:'Autorský mezikrok mezi nativními 4420 a 4421.'},
  {name:'Otevřená konstrukce obou podlaží',reference:4421,description:'Plná výška dvou podlaží s otevřenými okenními otvory.',referenceNote:'Odpovídá nativnímu stavu 1 (4421) bez zasklení a střechy.'},
  {name:'Hotové byty bez sněhu',reference:4422,description:'Dokončený dům s olivovou střechou, zatím bez sněhu.',referenceNote:'Odpovídá nativnímu stavu 2 (4422); sníh přidává až nativní stav 3.'},
  {name:'Hotové byty pod sněhem',reference:4423,description:'Stejný dům do L jako house-44, plochá střecha pokrytá sněhem, balkon a vstup v rohu.',referenceNote:'Sdílená geometrie s house-44; liší se pouze zdrojové pixely 4423 a sníh na střeše.'},
];
export function buildHouse45Stages(materials){return buildHouse44Stages(materials,HOUSE45_PHASES,'snow');}
