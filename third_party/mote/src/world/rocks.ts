/**
 * WHY: the kinds of rock, as figures. What a hillside, a cliff and the stones at their foot look like follows from what they are made
 * of, and this is the one place that says so: colour, grain, how a rock splits, how it wears, what grows on it. All of it was chosen by
 * eye beside photographs. `rocks.wgsl` says what is made of each figure, `mote.rocks(...)` turns them while the page runs.
 */
import { constant, Records, structLayout } from '../gpu/layout.ts';
import { shaderText } from '../gpu/programs.ts';

type Rgb = readonly [number, number, number];
type Range = readonly [number, number];
export interface Rock {
    readonly id: number;
    readonly form?: 0 | 1 | 2 | 3 | 4 | 5;
    /** Hard beds and cap strength from 0 to 1, gully depth and pier width as multiples of the usual. */
    readonly strata: readonly [resistance: number, gullies: number, pierWidth: number, cap: number];
    /** Differential erosion on exposed mineral bands, 0 for none, 1 for the strongest. */
    readonly erosion?: number;
    readonly pattern: 'granite' | 'gneiss' | 'slate' | 'limestone' | 'sandstone' | 'basalt' | 'veined' | 'laminated' | 'ferric' | 'rilled' | 'porous';
    /** Of its light and its dark parts, and where it has weathered. Linear light, as all colours here. */
    readonly light: Rgb; readonly dark: Rgb; readonly stain: Rgb;
    /** How much of the light and dark lies in grains; in beds, bands or whatever marks this rock has; and how far it is stained. */
    readonly speckle: number; readonly marks: number; readonly stained: number;
    /** What grows on it, 0 to 1: map lichen, pale crusts, orange ones. */
    readonly crust: Rgb;
    /** Colour of the thin cover left on shelves, and how far it replaces turf on exposed rock. */
    readonly turf: readonly [number, number, number, number];
    /** How dark its joints are. */
    readonly joints: number;
    /** Of a loose stone, from the most worn to the freshest: 2 is as round as an egg, 5 a worn block, 18 one with sharp edges and no more. */
    readonly edges: Range;
    /** How thick and how broad it is, of its length. */
    readonly thin: Range; readonly broad: Range;
    /** How deep broken faces cut into it, 0 to 1: from the most worn to the freshest. */
    readonly cut: Range;
    /** How far out of the level it may lie: 1 is 45 degrees. */
    readonly tilt: number;
    /** How many small stones it breaks into, and how many large ones, of the most there may be. */
    readonly small: number; readonly large: number;
    /** How the ground breaks where it is of this rock. */
    readonly breaks: Shape;
}
/** The pieces that broken rock is made of: `Shape`, blocks.wgsl. */
export interface Shape {
    /** How wide a mean piece is, in cells of its size: along the two families of joints that stand upright, and along the one that lies level. */
    readonly wide: Rgb;
    /** How far that one leans, along the other two, and how much each size of piece differs in it: 1 is 45 degrees. */
    readonly lean: Rgb;
    /** How many of the large blocks have fallen out of a face or stand out of it, 0 to 1, and how far each leans its own way: 0 as if laid by a mason, 0.6 as frost leaves them. */
    readonly gone: number; readonly fold: number;
    /** How far the face of a splinter stands out or lies back, in the same cells, and how far it leans at random. */
    readonly out: number; readonly tilt: number;
    /** How sharp its edges come out at the finer levels, 0 to 1; how many joints stand open; and how much of the rock is whole, more than 0, or less, less than 0. */
    readonly sharp: number; readonly crack: number; readonly calm: number;
    /** How much of it stands in columns a metre across, as thick lava does that has cooled slowly, 0 to 1. */
    readonly columns: number;
}

const ORIGINAL = {
    /** Grey to pinkish, speckled; rounded blocks that have come out of their joints, and few small stones. */
    granite: {
        id: 0, erosion: 0.63, turf: [0.157, 0.17, 0.105, 0.5], strata: [0.39, 0.81, 1.28, 0], pattern: 'granite',
        light: [0.395, 0.366, 0.336], dark: [0.150, 0.143, 0.139], stain: [0.320, 0.230, 0.165], speckle: 0.54, marks: 0.50, stained: 0.19,
        crust: [0.36, 0.59, 0.04], joints: 0.62, edges: [3.2, 13.0], thin: [0.62, 0.92], broad: [0.72, 0.98], cut: [0.30, 0.80], tilt: 0.45, small: 0.65, large: 1.0,
        breaks: { wide: [5.6, 4.8, 3.8], lean: [0.10, 0.06, 0.12], gone: 0.25, fold: 0.55, out: 0.80, tilt: 0.10, sharp: 0.94, crack: 0.22, calm: 0.02, columns: 0 },
    },
    /** Black and white bands, folded. */
    gneiss: {
        id: 1, erosion: 1, turf: [0.104, 0.134, 0.081, 0.63], strata: [0.58, 1.1, 0.86, 0], pattern: 'gneiss',
        light: [0.400, 0.388, 0.365], dark: [0.080, 0.080, 0.086], stain: [0.300, 0.200, 0.110], speckle: 0.39, marks: 1.06, stained: 0.25,
        crust: [0.55, 0.60, 0.05], joints: 0.50, edges: [4.0, 16.0], thin: [0.42, 0.72], broad: [0.62, 0.95], cut: [0.40, 0.90], tilt: 0.55, small: 0.8, large: 0.9,
        breaks: { wide: [5.6, 4.4, 2.4], lean: [0.45, 0.20, 0.12], gone: 0.25, fold: 0.55, out: 0.75, tilt: 0.10, sharp: 1.00, crack: 0.15, calm: 0.0, columns: 0 },
    },
    /** Thin plates, silvery grey to rusty, that lie every way. */
    slate: {
        id: 2, erosion: 0.91, turf: [0.1, 0.129, 0.112, 0.72], strata: [0.42, 1.22, 0.74, 0], pattern: 'slate',
        light: [0.225, 0.238, 0.262], dark: [0.080, 0.085, 0.095], stain: [0.250, 0.155, 0.085], speckle: 0.10, marks: 0.82, stained: 0.45,
        crust: [0.45, 0.45, 0.05], joints: 0.45, edges: [8.0, 18.0], thin: [0.14, 0.30], broad: [0.50, 0.90], cut: [0.50, 0.95], tilt: 0.95, small: 1.0, large: 0.6,
        breaks: { wide: [8.0, 6.5, 2.0], lean: [1.55, 0.50, 0.05], gone: 0.25, fold: 0.35, out: 0.95, tilt: 0.03, sharp: 0.94, crack: 0.10, calm: -0.05, columns: 0 },
    },
    /** Pale, in clean beds, furrowed by rain. */
    limestone: {
        id: 3, erosion: 0.53, turf: [0.28, 0.255, 0.157, 0.62], strata: [0.62, 1.11, 1.08, 0.11], pattern: 'limestone',
        light: [0.540, 0.535, 0.505], dark: [0.270, 0.272, 0.265], stain: [0.390, 0.320, 0.215], speckle: 0.13, marks: 0.70, stained: 0.22,
        crust: [0.0, 0.60, 0.36], joints: 0.50, edges: [5.0, 18.0], thin: [0.50, 0.85], broad: [0.62, 0.95], cut: [0.50, 0.95], tilt: 0.60, small: 1.0, large: 0.7,
        breaks: { wide: [5.0, 4.2, 2.8], lean: [0.05, 0.03, 0.04], gone: 0.25, fold: 0.40, out: 0.80, tilt: 0.08, sharp: 1.00, crack: 0.20, calm: 0.0, columns: 0 },
    },
    /** Warm, in slanting layers as thin as a finger; slabs with worn edges. */
    sandstone: {
        id: 4, erosion: 0.77, turf: [0.282, 0.167, 0.078, 0.79], strata: [0.51, 1.03, 1.13, 0], pattern: 'sandstone',
        light: [0.500, 0.355, 0.225], dark: [0.300, 0.165, 0.098], stain: [0.430, 0.290, 0.140], speckle: 0.14, marks: 0.78, stained: 0.35,
        crust: [0.25, 0.40, 0.20], joints: 0.50, edges: [3.4, 13.0], thin: [0.30, 0.62], broad: [0.66, 0.98], cut: [0.30, 0.80], tilt: 0.40, small: 0.7, large: 0.85,
        breaks: { wide: [7.0, 6.0, 2.6], lean: [0.06, -0.04, 0.05], gone: 0.20, fold: 0.40, out: 0.90, tilt: 0.06, sharp: 0.54, crack: 0.12, calm: 0.03, columns: 0 },
    },
    /** Dark; broken columns and sharp rubble. */
    basalt: {
        id: 5, erosion: 0.26, turf: [0.079, 0.099, 0.049, 0.65], strata: [0.52, 0.86, 0.94, 0], pattern: 'basalt',
        light: [0.125, 0.117, 0.110], dark: [0.038, 0.036, 0.037], stain: [0.175, 0.105, 0.062], speckle: 0.19, marks: 0.62, stained: 0.30,
        crust: [0.55, 0.45, 0.10], joints: 0.75, edges: [6.0, 18.0], thin: [0.55, 0.92], broad: [0.55, 0.95], cut: [0.50, 0.95], tilt: 0.85, small: 1.0, large: 0.9,
        breaks: { wide: [4.4, 4.0, 3.2], lean: [0.10, 0.08, 0.05], gone: 0.35, fold: 0.60, out: 0.80, tilt: 0.08, sharp: 1.00, crack: 0.30, calm: 0.0, columns: 0.36 },
    },
} as const satisfies Record<string, Rock>;
// Patterns describe a surface independently of shape. IDs live in stone records, so don't recycle them.
const EXTRA = {
    // Long lava colonnades, staggered caps and warm oxidised rims.
    organpipe: {
        ...ORIGINAL.basalt, id: 12, erosion: 0.18, turf: [0.237, 0.141, 0.067, 0.87], strata: [0.66, 0.71, 0.67, 0], form: 1, light: [0.28, 0.25, 0.222], dark: [0.053, 0.049, 0.058], stain: [0.49, 0.265, 0.10],
        crust: [0.35, 0.27, 0.58], joints: 0.85, speckle: 0.24, large: 0.48, small: 0.53, stained: 0.56,
        breaks: { ...ORIGINAL.basalt.breaks, wide: [4.0, 4.0, 7.0], lean: [0.0, 0.0, 0.01], gone: 0.08, sharp: 1.0, calm: 0.16, crack: 0.24, columns: 1 },
    },
    // Friable, fluted clay slopes. Only a few loose pebbles.
    marl: {
        ...ORIGINAL.sandstone, id: 13, erosion: 0.38, turf: [0.425, 0.343, 0.254, 0.98], strata: [0.27, 1.43, 0.82, 0], form: 2, pattern: 'rilled', light: [0.66, 0.601, 0.501], dark: [0.35, 0.274, 0.219], stain: [0.393, 0.224, 0.114],
        crust: [0.08, 0.13, 0.01], joints: 0.23, speckle: 0.055, marks: 0.55, stained: 0.31, small: 0.12, large: 0.08,
        breaks: { ...ORIGINAL.sandstone.breaks, wide: [5.5, 4.0, 2.6], gone: 0.02, sharp: 0.24, crack: 0.015, calm: 0.25, out: 0.33, tilt: 0.038 },
    },
    // Stylised tilted pavement. Preserve the original relief and stones. Cool fresh seams under brown iron oxides.
    ironstone: {
        ...ORIGINAL.slate, id: 14, erosion: 0.49, turf: [0.238, 0.103, 0.063, 1], strata: [0.50, 1, 1, 0], form: 3, pattern: 'ferric',
        light: [0.352, 0.187, 0.132], dark: [0.091, 0.052, 0.043], stain: [0.312, 0.099, 0.055],
        speckle: 0.30, marks: 0.79, stained: 0.48, crust: [0, 0, 0], joints: 0.69, tilt: 0.81, small: 0.78, large: 0.54,
        breaks: { ...ORIGINAL.slate.breaks, wide: [3.1, 5.7, 7.0], lean: [0.47, 0.20, 0.04], gone: 0.28, fold: 0.28, sharp: 1.0, crack: 0.35, calm: 0.09 },
    },
    // Pale steps with mineral staining along the rims.
    travertine: {
        ...ORIGINAL.limestone, id: 15, erosion: 0.37, turf: [0.316, 0.297, 0.198, 0.88], strata: [0.60, 1.13, 1.20, 0.07], form: 4, pattern: 'porous', light: [0.672, 0.650, 0.517], dark: [0.231, 0.235, 0.185], stain: [0.595, 0.296, 0.09],
        crust: [0.21, 0.33, 0.18], joints: 0.38, speckle: 0.28, marks: 0.70, stained: 0.36, large: 0.42, small: 0.51,
        breaks: { ...ORIGINAL.limestone.breaks, wide: [6.8, 6.1, 1.85], lean: [0.035, 0.02, 0.01], gone: 0.09, fold: 0.17, crack: 0.10, calm: 0.06 },
    },
    // Pink potassium feldspar, sparse dark grains and iron staining on broad exfoliating faces.
    syenite: {
        ...ORIGINAL.granite, id: 6, erosion: 0.45, form: 5, turf: [0.205, 0.133, 0.105, 0.68], strata: [0.46, 0.7, 1.36, 0], light: [0.494, 0.338, 0.271], dark: [0.135, 0.091, 0.087], stain: [0.40, 0.166, 0.071],
        speckle: 0.61, marks: 0.23, crust: [0.26, 0.50, 0.19], edges: [3.2, 10], thin: [0.42, 0.78],
        breaks: { ...ORIGINAL.granite.breaks, wide: [6.6, 5.7, 3.2], lean: [0.14, -0.12, 0.1], sharp: 0.78, crack: 0.18 },
    },
    // Green serpentine and pale veins, slick, steeply tilted lenses.
    serpentinite: {
        ...ORIGINAL.gneiss, id: 7, erosion: 0.79, turf: [0.119, 0.141, 0.123, 0.74], pattern: 'veined', strata: [0.41, 1.12, 0.9, 0], light: [0.249, 0.300, 0.255], dark: [0.060, 0.083, 0.073], stain: [0.189, 0.186, 0.160],
        marks: 0.66, stained: 0.54, crust: [0.20, 0.38, 0.08], thin: [0.31, 0.71], cut: [0.31, 0.72],
        breaks: { ...ORIGINAL.gneiss.breaks, wide: [5.0, 4.8, 2.1], lean: [0.81, -0.37, 0.18], fold: 0.58, crack: 0.21 },
    },
    // Smoky brown, crumbling, small fissile plates.
    shale: {
        ...ORIGINAL.slate, id: 8, erosion: 0.88, turf: [0.177, 0.127, 0.094, 0.79], pattern: 'laminated', strata: [0.36, 1.25, 0.88, 0.07], light: [0.197, 0.177, 0.163], dark: [0.060, 0.055, 0.054], stain: [0.33, 0.139, 0.066],
        speckle: 0.07, marks: 0.69, edges: [4, 11], large: 0.32, tilt: 0.41, thin: [0.12, 0.23],
        breaks: { ...ORIGINAL.slate.breaks, wide: [5.4, 4.1, 1.8], lean: [0.35, 0.16, 0.08], sharp: 0.68, crack: 0.26, gone: 0.34 },
    },
    // Cream-grey, with pale broken faces and ochre weathering.
    dolomite: {
        ...ORIGINAL.limestone, id: 9, erosion: 0.63, turf: [0.308, 0.243, 0.154, 0.7], strata: [0.66, 1.05, 1.13, 0.18], light: [0.58, 0.494, 0.37], dark: [0.23, 0.196, 0.165], stain: [0.440, 0.276, 0.113],
        speckle: 0.42, marks: 0.40, stained: 0.41, crust: [0.21, 0.49, 0.45], thin: [0.49, 0.89], large: 0.91,
        breaks: { ...ORIGINAL.limestone.breaks, wide: [5.8, 5.1, 3.6], lean: [0.18, -0.10, 0.05], crack: 0.24, fold: 0.29 },
    },
    // Red beds with dark oxide bands. Thin, broad slabs.
    redbeds: {
        ...ORIGINAL.sandstone, id: 10, erosion: 0.72, turf: [0.243, 0.149, 0.099, 0.77], strata: [0.61, 1.05, 1.26, 0.64], light: [0.413, 0.255, 0.18], dark: [0.169, 0.085, 0.061], stain: [0.313, 0.150, 0.089],
        marks: 0.94, stained: 0.21, thin: [0.20, 0.50], edges: [4.2, 15.0], crust: [0.10, 0.15, 0.20],
        breaks: { ...ORIGINAL.sandstone.breaks, wide: [7.6, 5.3, 2.3], lean: [0.14, 0.07, 0.035], sharp: 0.79, fold: 0.27 },
    },
    // Blue-grey lava, a little paler than basalt, blocky with occasional columns.
    andesite: {
        ...ORIGINAL.basalt, id: 11, erosion: 0.31, form: 5, turf: [0.1, 0.104, 0.082, 0.73], strata: [0.54, 1.03, 1.05, 0], light: [0.265, 0.28, 0.297], dark: [0.064, 0.066, 0.079], stain: [0.232, 0.15, 0.105],
        speckle: 0.55, joints: 0.65, crust: [0.69, 0.28, 0.21], edges: [4.5, 16.0], small: 0.84,
        breaks: { ...ORIGINAL.basalt.breaks, wide: [4.8, 4.7, 3.5], lean: [-0.08, 0.09, 0.07], columns: 0.14, crack: 0.17, gone: 0.26 },
    },
} as const satisfies Record<string, Rock>;

export const ROCKS = { ...ORIGINAL, ...EXTRA, };
export type RockName = keyof typeof ROCKS;
// The six places in the old distribution. Their order also breaks ties and assigns the remaining stone probability.
export type Palette = readonly [RockName, RockName, RockName, RockName, RockName, RockName];
export const CLASSIC: Palette = ['granite', 'gneiss', 'slate', 'limestone', 'sandstone', 'basalt'];
export const SECOND: Palette = ['syenite', 'serpentinite', 'shale', 'dolomite', 'redbeds', 'andesite'];

/** Some of the figures of a kind, and of how it breaks. */
export type RockChange = Partial<Omit<Rock, 'breaks' | 'id'>> & { readonly breaks?: Partial<Shape> };

export const SUMMITS: Palette = ['ironstone','gneiss','slate','travertine','marl','organpipe'];
const classic = new URLSearchParams(globalThis.location?.search).has('classic');

/** What holds for all rocks. */
export interface RockRule {
    /** Disable mineral relief by zeroing the erosion strengths before upload. */
    readonly mineralRelief: boolean;
    readonly plains: Palette;
    readonly summits: Palette;
    readonly palette: Palette;
    /** Where one province ends and the next begins: volcanoes, old mountain roots, folded beds, flat-lying sand. In the noise that
     * lays them out, which seldom leaves -0.8 to 0.8. */
    readonly borders: Rgb;
    /** How much lichen there is, of what each rock bears. */
    readonly lichen: number;
    /** How much of the loose stones on gentle mountain ground came from afar, carried by ice. */
    readonly carried: number;
    /** How much soil and sand take on of the rock below. */
    readonly taint: number;
    /** How far things that share the ground lie apart, turf in tussocks and rock in pieces: 0 is an even veil. And how far lines between rocks are bent. */
    readonly frayed: number;
    /** How grey rock has gone where it lies open to the sky, 0 to 1. */
    readonly patina: number;
    /** How many of the large stones lie under the soil where the ground is neither rocky nor sandy, 0 to 1: in the meadows of the plains. */
    readonly buried: number;
    /** How far loose rock runs down slopes, in tongues over what lies below: 0 not at all. */
    readonly runs: number;
    /** How much of the ground at the foot of steep mountainsides, and in their gullies, is fans of rubble: 0 is none. */
    readonly fans: number;
    /** How far turf closes, and how many of the stones lie under the soil, where the land is gentle and moist: 0, a meadow there is as bare and as stony as any other ground. */
    readonly meadows: number;
    /** How much of flat desert is dried mud, cracked into plates: 1 is a fifth of it, 0 none. */
    readonly pans: number;
    /** How much shows of the broken pieces that lie between outcrops, 0 to 1: 0 is a smooth tint there. */
    readonly gravel: number;
    /** How far the blocks of broken rock stand out and lie back, and how deep the joints between them are: 1 as it is, 0 smooth. The ground is made again. */
    readonly breaks: number;
    /** The large shape of mountainsides, 1 as it is and 0 none: how far hard beds stand up as walls over the benches; how deep the gullies are that run down through them; and how far the piers of one wall stand forward and lie
     * back. The low walls of hills go with the first and the last. The ground is made again. */
    readonly bands: number; readonly gullies: number; readonly piers: number;
    /** How high the wind has piled its ripples in sand, 1 as it is, 0 not at all. The ground is made again. */
    readonly ripples: number;
}
export const ROCK_RULE: RockRule = { mineralRelief: true, palette: CLASSIC, plains: classic ? CLASSIC : SECOND, summits: classic ? CLASSIC : SUMMITS, borders: [-0.25, 0.02, 0.27], lichen: 1, carried: 0.35, taint: 0.45, frayed: 1, patina: 0.45, buried: 0.7, runs: 1, fans: 1, pans: 1, gravel: 1, breaks: 1, ripples: 1, meadows: 1, bands: 1, gullies: 1, piers: 1 };

const STEP_WIDE = 1.5;          // cells
/** All of it as rocks.wgsl's `Rocks` has it. */
export function rockFigures(rule: RockRule, rocks: Readonly<Record<string, Rock>>): Uint8Array<ArrayBuffer> {
    const blocks = shaderText('blocks'), materials = shaderText('rocks'), bands = shaderText('bands');
    const capacity = constant(blocks, 'ROCK_CAPACITY'), roles = constant(blocks, 'ROLES');
    const head = new Records(structLayout(blocks, 'RockRule')), shapes = new Records(structLayout(blocks, 'Shape'), capacity);
    const each = new Records(structLayout(materials, 'Rock'), capacity);
    const { palette, plains, summits, mineralRelief, ...common } = rule;
    if (capacity !== 32 || roles !== CLASSIC.length || palette.length !== roles || new Set(palette).size !== roles) throw Error('Expected six distinct rocks and 32 slots');
    const ids = new Set<number>();
    for (const { id } of Object.values(rocks)) {
        if (!Number.isInteger(id) || id < 0 || id >= capacity || ids.has(id)) throw Error('Bad or duplicate rock ID ' + id);
        ids.add(id);
    }
    const active = new Map<string, number>();
    for (const [key, names] of [['palette',palette], ['plains',plains], ['summits',summits]] as const) {
        if (names.length !== roles) throw Error('Expected six roles in ' + key);
        let order = 0;
        for (const [slot, name] of names.entries()) {
            if (!Object.hasOwn(rocks,name)) throw Error('Unknown rock ' + name);
            if (active.has(name) && active.get(name) !== slot) throw Error(name+' assigned to two different geological roles');
            active.set(name,slot);
            order |= rocks[name]!.id << (slot * 5);
        }
        head.set(key, order);
    }
    for (const [name, value] of Object.entries(common)) head.set(name, value as number | readonly number[]);
    for (const { id: i, pattern, form = 0, erosion = 0, strata, breaks, ...rock } of Object.values(rocks)) {
        // One spare word before piece. This is only unpacked at the three strata levels.
        if (strata.length !== 4) throw Error('Expected four strata values');
        const packed = strata.reduce((bits,v,j) => {
            const limit = (j === 1 || j === 2) ? 2 : 1;
            if (!(v >= 0 && v <= limit) || (j === 2 && v < 0.4)) throw Error('Invalid strata value for rock ' + i);
            return bits | (Math.min(255, Math.round((j === 3 ? 255 : 256) * v / limit)) << (j * 8));
        }, 0);
        shapes.set('strata', packed >>> 0, i);
        shapes.set('form', form, i);
        // The three grid axes use 24 bits. The high bytes let refinement
        // see the same pattern as emission and a per-rock erosion strength.
        const mode = constant(bands, pattern.toUpperCase());
        if (!(erosion >= 0 && erosion <= 1) || !(mode >= 0 && mode < 256)) throw Error('Invalid mineral erosion for rock ' + i);
        each.set('pattern', mode, i);
        for (const [name, value] of Object.entries(breaks)) shapes.set(name, value as number | readonly number[], i);
        // What follows from `wide`: the largest size has cells of 2^18 of the units that joints are counted in, and the grid of pieces is a little coarser than those, for where rock is whole few lines should cross it.
        const piece = breaks.wide.map((w) => 1.1 * w), bits = piece.map((w) => Math.ceil(Math.log2(w * 2 ** 18)));
        shapes.set('piece', piece, i); shapes.set('mean', Math.cbrt(piece[0]! * piece[1]! * piece[2]!), i);
        shapes.set('fit', piece.map((w, k) => 2 ** bits[k]! / (w * 2 ** 18)), i); shapes.set('bits', (bits[0]! | bits[1]! << 8 | bits[2]! << 16 | mode << 24) >>> 0, i);
        // Blocks: 1, 2 or 4 steps wide, each step a little more than a cell, for that is as far as one level can move the ground. Never less: the plates of slate were a cell thick, too thin to be held by the lattice from
        // one level to the next, and what had broken off hung in the air.
        const per = breaks.wide.map((w) => Math.max(Math.round(Math.log2(w / STEP_WIDE)), 0)), step = breaks.wide.map((w, k) => w / 2 ** per[k]!), stepBits = step.map((w) => Math.ceil(Math.log2(w * 2 ** 18)));
        shapes.set('step', step, i); shapes.set('step_fit', step.map((w, k) => 2 ** stepBits[k]! / (w * 2 ** 18)), i);
        shapes.set('step_bits', stepBits[0]! | stepBits[1]! << 8 | stepBits[2]! << 16, i); shapes.set('per', (per[0]! | per[1]! << 8 | per[2]! << 16 | Math.round(255 * (mineralRelief ? erosion : 0)) << 24) >>> 0, i);
        for (const [name, value] of Object.entries(rock)) each.set(name, value as number | readonly number[], i);
    }
    const parts = [head, shapes, each].map((r) => new Uint8Array(r.bytes)), bytes = new Uint8Array(parts.reduce((sum, p) => sum + p.length, 0));
    let at = 0;
    for (const p of parts) { bytes.set(p, at); at += p.length; }
    return bytes;
}
