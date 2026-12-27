// GPL-2.0-only. Snow-covered variant of the garden cottage, OpenGFX 4571 on 4570.
import {buildHouse37Stages} from './house-37-geometry.mjs';
export const HOUSE38_NATIVE_STAGES=[0,4,4,4];
export const HOUSE38_PHASES=[
  {name:'Holá zasněžená zahrada',reference:4571,description:'Nativní stav 0 nemá dům; zasněžený zahradní podklad 4570 dodává katalog.',referenceNote:'4571 je hotová předloha, nikoli sprite prázdného pozemku.'},
  {name:'Navržené základy domku',reference:4571,description:'Nízké obvodové základy malého obdélníkového domku.',referenceNote:'Autorský mezikrok; nativní stav 1 již obsahuje hotový dům.'},
  {name:'Navržené otevřené zdivo',reference:4571,description:'Šedé nosné zdivo s otevřenými okenními otvory a stropem.',referenceNote:'Autorská pracovní fáze, nikoli samostatný nativní stav.'},
  {name:'Navržené pokládání střechy',reference:4571,description:'Spodní dvě řady zasněžené sedlové střechy a šedé štíty.',referenceNote:'Autorská pracovní fáze; nativní stavy 1–3 používají hotový dům.'},
  {name:'Hotový domek pod sněhem',reference:4571,description:'Stejný šedý domek jako house-37, sedlová střecha pokrytá sněhem, komín a dveře.',referenceNote:'Sdílená geometrie s house-37; liší se pouze zdrojové pixely 4571 a sníh na střeše.'},
];
export function buildHouse38Stages(materials){return buildHouse37Stages(materials,HOUSE38_PHASES);}
