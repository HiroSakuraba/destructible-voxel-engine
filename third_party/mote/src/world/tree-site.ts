// WHY: one planting per planet. Choose a broad dry basin, then give every
// consumer the same planet-space basis. Local X is up, Y north and Z east.
import type { Vec3 } from '../camera.ts';

const hash = (x: number): number => {
    const v = (Math.imul(x,747796405)+2891336453)>>>0;
    const w = Math.imul((v >>> ((v >>> 28)+4)) ^ v,277803737);
    return ((w >>> 22) ^ w) >>> 0;
};
const fract = (x: number): number => x-Math.floor(x);

// Match the two long waves used by basin_share in field.wgsl. Only needed
// while selecting the site. The surface and roots still come from the GPU.
function wave(at: Vec3, bits: number, seed: number): number {
    const q = at.map((v,i) => Math.floor(v*256)/2**bits+
        fract(Math.fround(seed*Math.fround([0.618,0.414,0.732][i]!))));
    const b = q.map(Math.floor), f = q.map(fract);
    const w = f.map(t=>t*t*t*(t*(6*t-15)+10));
    let sum=0;
    for (let i=0;i<8;i++) {
        let h = Math.imul(seed,2654435761), gain=1;
        const r = f.map((v,j) => {
            const k = (i>>j)&1;
            gain *= k ? w[j]! : 1-w[j]!;
            h ^= Math.imul(b[j]!+k,[73856093,19349663,83492791][j]!);
            return v-k;
        });
        h = hash(h);
        const k=h%12, u=r[k<8?0:1]!, v=r[k<4?1:k<8?2:0]!;
        sum += gain*((h&16?-u:u)+(h&32?-v:v));
    }
    return sum;
}
type Site = { up: Vec3; north: Vec3; east: Vec3; anchor: Vec3 };
export function siteFor(seed: number): Site {
    let best: Site | undefined, least=Infinity;
    for(let i=0;i<192;i++){
        const k = Math.imul(i,0x9e3779b9) + (seed|0);
        const turn = (hash(k)-hash(0))*2*Math.PI/4294967296;
        const y = 0.64*Math.sin((hash(k^8401)-hash(8401))*2*Math.PI/4294967296);
        const c=Math.cos(turn), s=Math.sin(turn), h=Math.sqrt(1-y*y);
        const up: Vec3=[h*c,y,h*s], north: Vec3=[-y*c,h,-y*s], east: Vec3=[-s,0,c];
        const base = up.map(v=>6371000*v) as Vec3;
        const anchor = base.map(v=>Math.round(v*256)) as Vec3;
        // The centre must be below the uplift transition and the entire
        // root fan on the basin side of its halfway contour.
        let worst=wave(base,27,8417)+0.16*wave(base,24,8419)+0.15;
        for (const d of [north,east]) for (const offset of [-52000,52000]) {
            const p=base.map((v,j)=>v+offset*d[j]!) as Vec3;
            worst=Math.max(worst,wave(p,27,8417)+0.16*wave(p,24,8419));
        }
        if (worst<least) { least=worst; best={up,north,east,anchor}; }
        if (worst < -0.02) break;
    }
    return best!;
}

const query = typeof location === 'undefined' ? null : new URLSearchParams(location.search);
export const worldTree = query?.get('worldTree') !== '0';
export const site = worldTree ? siteFor(Number(query?.get('seed')??0)) :
    { up:[1,0,0], north:[0,1,0], east:[0,0,1], anchor:[1630976000,0,0] } as Site;
export function treeLocal(p: Vec3): Vec3 {
    return [site.up,site.north,site.east].map(v=>p[0]*v[0]+p[1]*v[1]+p[2]*v[2]) as Vec3;
}
export function onPlanet(p: Vec3): Vec3 {
    return site.up.map((v,i)=>v*p[0]+site.north[i]!*p[1]+site.east[i]!*p[2]) as Vec3;
}
