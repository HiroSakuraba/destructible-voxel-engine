// Integration smoke test on a WebGPU machine with a built DVE cooker.
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const cooker = resolve(process.argv[2]);
const generate = fileURLToPath(new URL('./generate.mjs', import.meta.url));
const dir = mkdtempSync(join(tmpdir(), 'dve-mote-'));
try {
    const run = (name) => {
        const folder = join(dir, name);
        const result = spawnSync(process.execPath, [generate, cooker, folder, 'granite', '18', '96'], {
            encoding: 'utf8',
            timeout: 180000,
        });
        assert.equal(result.status, 0, result.error?.message ?? result.stderr);
        assert.match(result.stdout, /[1-9]\d* roof transitions/);
        const scene = JSON.parse(readFileSync(join(folder, 'terrain.dvoxscene.json'), 'utf8'));
        assert.equal(scene.objects[0].generateCollision, true);
        return readFileSync(join(folder, scene.objects[0].file));
    };
    const first = run('first');
    assert.equal(first.equals(run('second')), true, 'Repeated cook changed the DVOX');
    const bad = spawnSync(cooker, [join(dir, 'bad.dvox'), '16', '1'], { input: Buffer.alloc(10) });
    assert.equal(bad.status, 1);
    // A fully solid single-material brick reloads with a fresh brick generation;
    // the cooker's round-trip check must compare voxel content, not that count.
    const uniform = Buffer.alloc(132 * 3 + 16 ** 3);
    for (let z = 0; z < 8; ++z)
        for (let y = 0; y < 8; ++y)
            for (let x = 0; x < 8; ++x) uniform[132 * 3 + x + 16 * (y + 16 * z)] = 1;
    const solid = spawnSync(cooker, [join(dir, 'uniform.dvox'), '16', '1'], { input: uniform });
    assert.equal(solid.status, 0, solid.stderr?.toString());
    console.log('Mote repeatability, overhangs and short input passed');
} finally {
    rmSync(dir, { recursive: true, force: true });
}
