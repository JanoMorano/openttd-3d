// GPL-2.0-only. Native house8 is the second tile of the same complete hotel.
import {HOUSE7_PHASES} from './house-7-geometry.mjs';
export {buildHouse7Stages as buildHouse8Stages} from './house-7-geometry.mjs';
export const HOUSE8_PHASES=HOUSE7_PHASES.map((phase,index)=>({...phase,reference:[1451,1452,1452,1453,1453][index]}));
