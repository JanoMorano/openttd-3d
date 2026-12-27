// GPL-2.0-only. A further native quadrant of the same complete 2×2 shopping mall.
import {HOUSE40_PHASES} from './house-40-geometry.mjs';
export {buildHouse40Stages as buildHouse41Stages} from './house-40-geometry.mjs';
export const HOUSE41_NATIVE_STAGES=[0,0,4,4];
export const HOUSE41_PHASE_SOURCES=[4414,4414,4414,4414,4414];
export const HOUSE41_PHASES=HOUSE40_PHASES.map(phase=>({...phase,reference:4414,referenceNote:phase.referenceNote.replace('4412 je reference hotové prosklené haly','4414 je reference hotového proskleného atria tohoto dílu')}));
