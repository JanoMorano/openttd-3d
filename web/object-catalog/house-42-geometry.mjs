// GPL-2.0-only. A further native quadrant of the same complete 2×2 shopping mall.
import {HOUSE40_PHASES} from './house-40-geometry.mjs';
export {buildHouse40Stages as buildHouse42Stages} from './house-40-geometry.mjs';
export const HOUSE42_NATIVE_STAGES=[0,0,4,4];
export const HOUSE42_PHASE_SOURCES=[4416,4416,4416,4416,4416];
export const HOUSE42_PHASES=HOUSE40_PHASES.map(phase=>({...phase,reference:4416,referenceNote:phase.referenceNote.replace('4412 je reference hotové prosklené haly','4416 je reference hotového světlíku tohoto dílu')}));
