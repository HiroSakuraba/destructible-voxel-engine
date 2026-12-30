//! uses field curve forest stones blocks bands rocks
@group(0) @binding(4) var<uniform> F: Frame;
@group(0) @binding(0) var<storage, read> field: array<u32>;
@group(0) @binding(1) var<uniform> R: Rocks;
@group(0) @binding(2) var<storage, read_write> voxels: array<u32>;
struct RegionGrid {
    origin: vec3i, first: u32,
    dims: vec3u, level: u32,
    extent: vec3u, pad: u32,
    center: vec3f, pad2: u32,
    east: vec3f, pad3: u32,
    up: vec3f, pad4: u32,
    south: vec3f, pad5: u32,
}
@group(0) @binding(3) var<uniform> grid: RegionGrid;

@compute @workgroup_size(4,4,4)
fn main(@builtin(global_invocation_id) id: vec3u) {
    if (any(id >= grid.extent)) { return; }
    let q = vec3f(id) + 0.5 - vec3f(grid.extent)*0.5;
    let p = grid.center + grid.east*q.x + grid.up*q.y + grid.south*q.z;
    let b = vec3u(p / 16.0);
    let index = grid.first + b.x + grid.dims.x*(b.y + grid.dims.y*b.z);
    let sample = curve_at(index*STRIDE, p - vec3f(b)*16.0);
    if (sample.w > 0.0) { return; }

    let offset = p * cell_size(grid.level) * 256.0;
    let s = Spot(corner_of(grid.origin,grid.level) + vec3i(offset), fract(offset)*STEP);
    let high = altitude(s);
    let dry = arid_in(s);
    let kind = rock_at(s, high, relief_at(s), dry, 0.5);
    let tone = noise_in(s, 12u, 128u) + 0.35*noise_in(s, 10u, 129u);
    var material = 1u + 4u*kind + u32(clamp(2.0 + tone*3.0,0.0,3.0));
    if (sample.w > -1.4 && dot(sample.xyz,grid.up) > 0.52) {
        if (dry > 0.21) { material = 130u; }
        else if (dry < -0.08 && high < 1800.0) { material = 129u; }
        if (snow_on(grid.up, high) > 1.0) { material = 131u; }
    }
    voxels[id.x + grid.extent.x*(id.y + grid.extent.y*id.z)] = material;
}
