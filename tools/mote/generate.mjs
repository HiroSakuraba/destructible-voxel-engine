import { readFileSync, writeFileSync, mkdirSync, existsSync } from 'node:fs';
import { resolve, join } from 'node:path';
import { spawnSync } from 'node:child_process';
import { create, globals } from 'webgpu';
import { shaderText } from '../../third_party/mote/src/gpu/programs.ts';
import { ROCKS, ROCK_RULE, rockFigures } from '../../third_party/mote/src/world/rocks.ts';

globalThis.location = new URL('https://localhost/?worldTree=0');
const { VISITS, bearing, placeOf } = await import('../../third_party/mote/src/world/places.ts');
const sites = Object.keys(VISITS).filter((k) => placeOf(k)?.survey);
const [cooker, folder, site = 'granite', levelText = '18', sizeText = '128', offsetText = '0,0,0'] =
    process.argv.slice(2);
if (!folder || !sites.includes(site)) {
    console.log(
        'node generate.mjs COOKER DIRECTORY [site] [level 12..22] [side 16..192] [east,up,south in metres]',
    );
    console.log(sites.join(' '));
    process.exit(folder ? 1 : 0);
}
for (const file of ['game.dvegame', 'terrain.dvoxscene.json', 'terrain.dvox']) {
    if (existsSync(join(folder, file))) throw Error('Choose a new output directory. Found ' + file);
}
const level = Number(levelText);
const size = Number(sizeText);
const offset = offsetText.split(',').map(Number);
if (
    !Number.isInteger(level) ||
    level < 12 ||
    level > 22 ||
    !Number.isInteger(size) ||
    size < 16 ||
    size > 192 ||
    offset.length !== 3 ||
    !offset.every((x) => Math.abs(x) <= 100000)
)
    throw Error('Invalid level, size or offset');
const cell = 2 ** (18 - level);
const { at, survey } = VISITS[site];
const up = at.map((x) => x / Math.hypot(...at));
const east = bearing(at, 90).map((x) => x / 100);
const south = bearing(at, 180).map((x) => x / 100);
const center = up.map(
    (v, i) =>
        (v * (survey.ground ?? 6371000 + survey.above) +
            east[i] * offset[0] +
            v * offset[1] +
            south[i] * offset[2]) /
        cell,
);
const radius = up.map((v, i) => ((Math.abs(v) + Math.abs(east[i]) + Math.abs(south[i])) * size) / 2);
const low = center.map((v, i) => Math.floor((v - radius[i]) / 16));
const high = center.map((v, i) => Math.floor((v + radius[i]) / 16));

// Every level is a dense box in x-major order. Each child only needs one parent.
const levels = [];
let count = 0;
for (let l = 0; l <= level; ++l) {
    const scale = 2 ** (level - l);
    const origin = low.map((x) => Math.floor(x / scale));
    const dims = high.map((x, i) => Math.floor(x / scale) - origin[i] + 1);
    const length = dims[0] * dims[1] * dims[2];
    const first = count;
    function index(x, y, z) {
        return first + x - origin[0] + dims[0] * (y - origin[1] + dims[1] * (z - origin[2]));
    }
    levels.push({ origin, dims, first, length, index });
    count += length;
}

Object.assign(globalThis, globals);
async function generate() {
    const gpu = create([]);
    const adapter = await gpu.requestAdapter({ powerPreference: 'high-performance' });
    if (!adapter) throw Error('No WebGPU adapter');
    const fieldBytes = count * 13720;
    const device = await adapter.requestDevice({
        requiredLimits: {
            maxComputeWorkgroupStorageSize: 32768,
            maxStorageBufferBindingSize: Math.max(134217728, fieldBytes),
        },
    });
    async function pipeline(own) {
        const uses = own
            .match(/^\/\/! uses (.+)/m)[1]
            .trim()
            .split(/\s+/);
        const code = ['common', ...uses].map(shaderText).join('\n') + '\n' + own;
        const module = device.createShaderModule({ code });
        const info = await module.getCompilationInfo();
        for (const m of info.messages)
            if (m.type === 'error') throw Error(m.message + ' at ' + code.split('\n')[m.lineNum - 1]);
        return device.createComputePipelineAsync({ layout: 'auto', compute: { module, entryPoint: 'main' } });
    }
    const [refine, sample] = await Promise.all([
        pipeline(shaderText('refine')),
        pipeline(readFileSync(new URL('./sample.wgsl', import.meta.url), 'utf8')),
    ]);
    const { STORAGE, UNIFORM, COPY_SRC, COPY_DST, MAP_READ } = GPUBufferUsage;
    function buffer(size, usage, data) {
        const b = device.createBuffer({ size, usage, mappedAtCreation: !!data });
        if (data) {
            new Uint8Array(b.getMappedRange()).set(
                new Uint8Array(data.buffer, data.byteOffset, data.byteLength),
            );
            b.unmap();
        }
        return b;
    }
    function run(program, buffers, ...groups) {
        const entries = Object.entries(buffers).map(([key, b]) => ({
            binding: Number(key),
            resource: { buffer: b },
        }));
        const encoder = device.createCommandEncoder();
        const pass = encoder.beginComputePass();
        pass.setPipeline(program);
        pass.setBindGroup(0, device.createBindGroup({ layout: program.getBindGroupLayout(0), entries }));
        pass.dispatchWorkgroups(...groups);
        pass.end();
        device.queue.submit([encoder.finish()]);
    }
    device.pushErrorScope('validation');
    const rocks = rockFigures(ROCK_RULE, ROCKS);
    const figures = buffer(rocks.length, UNIFORM, rocks);
    const field = buffer(fieldBytes, STORAGE);
    const last = levels.at(-1);
    const made = buffer(last.length * 2096, STORAGE);
    const stride = (48 + 80 * 80) / 4; // Job, counts, 80 Stone records
    const lists = buffer(last.length * stride * 4, STORAGE | COPY_DST);
    for (const [l, box] of levels.entries()) {
        const jobs = new Uint32Array(box.length * stride);
        const [ox, oy, oz] = box.origin;
        const [nx, ny, nz] = box.dims;
        for (let z = oz; z < oz + nz; ++z)
            for (let y = oy; y < oy + ny; ++y)
                for (let x = ox; x < ox + nx; ++x) {
                    const id = box.index(x, y, z);
                    const parent = l ? levels[l - 1].index(x >> 1, y >> 1, z >> 1) : 0xffffffff;
                    const octant = (x & 1) | ((y & 1) << 1) | ((z & 1) << 2);
                    jobs.set([id, parent, octant, l, x, y, z, id], (id - box.first) * stride);
                }
        device.queue.writeBuffer(lists, 0, jobs);
        run(refine, { 0: lists, 1: field, 3: made, 6: figures }, box.length);
    }
    const words = new Uint32Array(28);
    words.set([...low, last.first, ...last.dims, level, size, size, size]);
    new Float32Array(words.buffer).set(
        [...center.map((v, i) => v - low[i] * 16), 0, ...east, 0, ...up, 0, ...south, 0],
        12,
    );
    const bytes = size ** 3 * 4;
    const output = buffer(bytes, STORAGE | COPY_SRC);
    const read = buffer(bytes, MAP_READ | COPY_DST);
    const groups = Math.ceil(size / 4);
    run(sample, { 0: field, 1: figures, 2: output, 3: buffer(112, UNIFORM, words) }, groups, groups, groups);
    const encoder = device.createCommandEncoder();
    encoder.copyBufferToBuffer(output, 0, read, 0, bytes);
    device.queue.submit([encoder.finish()]);
    const error = await device.popErrorScope();
    if (error) throw Error(error.message);
    await read.mapAsync(GPUMapMode.READ);
    const ids = Uint8Array.from(new Uint32Array(read.getMappedRange()));
    read.unmap();
    device.destroy();
    return ids;
}

const ids = await generate();
const colors = Buffer.alloc(132 * 3);
function color(id, rgb) {
    rgb.forEach((c, i) => (colors[id * 3 + i] = Math.round(255 * Math.min(1, Math.max(0, c)))));
}
for (const { id, light, dark } of Object.values(ROCKS)) {
    for (let k = 0; k < 4; ++k)
        color(
            1 + 4 * id + k,
            dark.map((v, i) => v + (light[i] - v) * (0.23 + 0.17 * k)),
        );
}
color(129, [0.12, 0.19, 0.067]);
color(130, [0.66, 0.46, 0.22]);
color(131, [0.88, 0.92, 0.98]);
console.log({ site, level, cell, size, bricks: count, materials: [...new Set(ids)] });
mkdirSync(folder, { recursive: true });
const result = spawnSync(resolve(cooker), [join(folder, 'terrain.dvox'), String(size), String(cell)], {
    input: Buffer.concat([colors, ids]),
    stdio: ['pipe', 'inherit', 'inherit'],
});
if (result.error) throw result.error;
if (result.status !== 0) throw Error('DVE terrain cook failed');
const scene = {
    format: 'DVOXSCENE',
    version: 1,
    name: site,
    objects: [
        {
            index: 0,
            id: 1,
            name: site,
            nodePath: '/' + site,
            file: 'terrain.dvox',
            parent: null,
            anchored: true,
            structural: false,
            generateCollision: true,
            worldMatrix: [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1],
        },
    ],
};
writeFileSync(join(folder, 'terrain.dvoxscene.json'), JSON.stringify(scene, null, 2));
const span = cell * size;
writeFileSync(
    join(folder, 'game.dvegame'),
    [
        'DVE_GAME 1',
        'name=Mote ' + site,
        'version=1',
        'entryScene=terrain.dvoxscene.json',
        'camera=' + [0.72 * span, 0.72 * span, 1.04 * span].join(',') + ' -> 0,0,0',
        '',
    ].join('\n'),
);
// Dawn's native event loop can outlive the destroyed device. All writes above are synchronous.
process.exit(0);
