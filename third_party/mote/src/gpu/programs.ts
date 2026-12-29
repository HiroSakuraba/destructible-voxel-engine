// DVE's Node loader for Mote's bare planet (worldTree=0).
import { readFileSync } from 'node:fs';

export function shaderText(name: string): string {
    if (name === 'fossil') return '';
    return readFileSync(new URL('../shaders/' + name + '.wgsl', import.meta.url), 'utf8')
        .replace(/\/\/! tree-begin[^]*?\/\/! tree-end/g, '')
        .replace('const WORLD_TREE = true;', 'const WORLD_TREE = false;');
}
