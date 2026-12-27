// GPL-2.0-only. A further native quadrant of the same complete 2×2 stadium 2.
import {HOUSE32_PHASES} from './house-32-geometry.mjs';
export {buildHouse32Stages as buildHouse35Stages,HOUSE32_NATIVE_STAGES as HOUSE35_NATIVE_STAGES} from './house-32-geometry.mjs';
export const HOUSE35_PHASES=HOUSE32_PHASES.map(phase=>({...phase,reference:1561,referenceNote:phase.referenceNote.replace('1558','1561')}));
