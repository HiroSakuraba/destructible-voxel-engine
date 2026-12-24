#!/usr/bin/env node
// Packs every plant of WeedsJS (MIT, github.com/maxliebscher/WeedsJS) into one file for dve_vegetation:
//   node tools/vegetation/bake_weedsjs.mjs <WeedsJS folder, with three installed> assets/vegetation/weedsjs.dveplants
//
// Little endian. "DVEPLNT1", u32 plants, then for each plant:
//   u16 length + UTF-8 key, u16 length + label, u16 length + group, u16 length + scientific name, f32 roughness,
//   u32 variants, then per variant u32 levels (finest first), then per level:
//     f32x3 minimum, f32x3 size, u32 vertices, u32 indices,
//     vertices x 14 bytes: u16x3 position in the box, s8x2 octahedral normal, u8x3 sqrt(linear colour / 2),
//                          u8 share of light let through, u8 organ, u8 height above the joint (0..1 of the plant)
//     indices x u16 (u32 above 65535 vertices)
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [root, out, most = '1'] = process.argv.slice(2); // most: variants kept of each plant
if (!root || !out) { console.error('usage: bake_weedsjs.mjs <WeedsJS folder> <output.dveplants> [variants of each plant, 1]'); process.exit(2); }
const { plantCatalog, getPlantData } = await import(pathToFileURL(path.resolve(root, 'src/geometry.js')).href);

const chunks = [];
const push = (bytes, write) => { const b = Buffer.alloc(bytes); write(b); chunks.push(b); };
const u32 = (v) => push(4, (b) => b.writeUInt32LE(v));
const f32 = (...v) => push(4 * v.length, (b) => v.forEach((x, i) => b.writeFloatLE(x, 4 * i)));
const text = (s) => { const t = Buffer.from(s ?? '', 'utf8'); push(2, (b) => b.writeUInt16LE(t.length)); chunks.push(t); };
const byte = (v) => Math.max(0, Math.min(255, Math.round(v)));

function octahedral(x, y, z) {
  const s = Math.abs(x) + Math.abs(y) + Math.abs(z) || 1;
  let u = x / s, v = y / s;
  if (z < 0) [u, v] = [(1 - Math.abs(v)) * (u >= 0 ? 1 : -1), (1 - Math.abs(u)) * (v >= 0 ? 1 : -1)];
  return [Math.round(u * 127), Math.round(v * 127)];
}

function level(d) {
  const a = d.attributes, n = a.position.length / 3;
  const lo = [Infinity, Infinity, Infinity], hi = [-Infinity, -Infinity, -Infinity];
  for (let i = 0; i < a.position.length; i++) { const k = i % 3, p = a.position[i]; if (p < lo[k]) lo[k] = p; if (p > hi[k]) hi[k] = p; }
  const size = hi.map((h, k) => Math.max(h - lo[k], 1e-6));
  f32(...lo, ...size); u32(n); u32(d.index.length);
  push(n * 14, (b) => {
    for (let i = 0; i < n; i++) {
      const o = i * 14;
      for (let k = 0; k < 3; k++) b.writeUInt16LE(Math.round(65535 * (a.position[3 * i + k] - lo[k]) / size[k]), o + 2 * k);
      const [u, v] = octahedral(a.normal[3 * i], a.normal[3 * i + 1], a.normal[3 * i + 2]);
      b.writeInt8(u, o + 6); b.writeInt8(v, o + 7);
      for (let k = 0; k < 3; k++) b[o + 8 + k] = byte(255 * Math.sqrt(Math.max(a.color[3 * i + k], 0) / 2));
      b[o + 11] = byte(255 * a.transmission[i]);
      b[o + 12] = a.organ[i];
      const away = Math.hypot(a.position[3 * i] - a.joint[3 * i], a.position[3 * i + 1] - a.joint[3 * i + 1], a.position[3 * i + 2] - a.joint[3 * i + 2]);
      b[o + 13] = byte(255 * away / size[1]);
    }
  });
  const wide = n > 65535;
  push(d.index.length * (wide ? 4 : 2), (b) => d.index.forEach((v, i) => (wide ? b.writeUInt32LE(v, 4 * i) : b.writeUInt16LE(v, 2 * i))));
  return n;
}

chunks.push(Buffer.from('DVEPLNT1'));
const keys = Object.keys(plantCatalog).sort();
u32(keys.length);
let vertices = 0;
for (const key of keys) {
  const p = plantCatalog[key];
  text(key); text(p.label); text(p.group); text(p.scientificName);
  f32(getPlantData(key, { lod: 'far' }).material.roughness);
  const variants = Math.max(1, Math.min(Number(most), p.variants ?? 1));
  u32(variants);
  const lods = ['near', 'mid', 'far'].filter((l) => p.lods.includes(l));
  for (let variant = 0; variant < variants; variant++) {
    u32(lods.length);
    for (const lod of lods) vertices += level(getPlantData(key, { lod, variant, seed: 1 + variant }));
  }
}
const file = Buffer.concat(chunks);
fs.mkdirSync(path.dirname(path.resolve(out)), { recursive: true });
fs.writeFileSync(out, file);
console.log(`${keys.length} plants, ${vertices} vertices, ${(file.length / 1e6).toFixed(1)} MB -> ${out}`);
