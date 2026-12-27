// GPL-2.0-only. A further native quadrant of the same complete 2×2 stadium 2.
import {HOUSE32_PHASES} from './house-32-geometry.mjs';
export {buildHouse32Stages as buildHouse34Stages,HOUSE32_NATIVE_STAGES as HOUSE34_NATIVE_STAGES} from './house-32-geometry.mjs';
export const HOUSE34_PHASES=HOUSE32_PHASES.map(phase=>({...phase,reference:1560,referenceNote:phase.referenceNote.replace('1558','1560')}));
