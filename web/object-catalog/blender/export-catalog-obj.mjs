// GPL-2.0-only. node export-catalog-obj.mjs <mesh.json> <out.obj> : start shape for Blender.
import {readFileSync,writeFileSync} from 'node:fs';
import {catalogToOBJ} from './obj-format.mjs';
const [input,output]=process.argv.slice(2);
writeFileSync(output,catalogToOBJ(JSON.parse(readFileSync(input)),{skip:['ground']}),{flag:'wx'});
