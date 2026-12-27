// GPL-2.0-only. A fourth native quadrant of the same complete 2×2 stadium.
import {HOUSE20_PHASES} from './house-20-geometry.mjs';
export {buildHouse20Stages as buildHouse23Stages,HOUSE20_NATIVE_STAGES as HOUSE23_NATIVE_STAGES} from './house-20-geometry.mjs';
export const HOUSE23_PHASES=HOUSE20_PHASES.map(phase=>({...phase,reference:1486,referenceNote:phase.referenceNote.replace('1483','1486')}));
