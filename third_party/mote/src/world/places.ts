/**
 * WHY: starting positions for different climates and rock types. Use ?at=granite or mote.go("granite").
 */
import { site, onPlanet, worldTree } from './tree-site.ts';
import type { Fall } from './tree-fall.ts';
import type { Vec3 } from '../camera.ts';

/** `at`: as a direction from the middle of the world. `look`: the compass bearing one faces there, degrees. */
export interface Place { readonly at: Vec3; readonly look?: number; readonly hours?: number; readonly survey?: { ground?: number; above: number; pitch: number } }

export const PLACES = {
    start: { at: [0.2, 0.6, -0.8] },
    valley: { at: [0.20238846, 0.58954248, -0.78197095], look: -74 },
    cliff: { at: [-0.60213249, -0.27416419, -0.74984696], look: 200 },
    lowland: { at: [0.03669054, -0.5839467, -0.81096242], look: 170 },
    dry: { at: [-0.13512302, 0.59875745, 0.78944999], look: -52 },
    rainforest: { at: [-0.84649404, 0.03150679, -0.53146511], look: 5 },
    desert: { at: [-0.76021058, 0.32751266, -0.56108406], look: 100 },
    alps: { at: [0.01790111, 0.70770679, -0.70627945], look: 135 },
    // Surveyed around 64 nearby spots, ordered by stable ID. See mote.relocate().
    granite: { survey: { ground: 6372197.496998787, above: 0, pitch: -0.15 }, at: [0.9928522706031799, 0.0992809534072876, -0.06623847037553787], look: 134, hours: 16.2 },
    gneiss: { survey: { ground: 6372596.869480132, above: 26, pitch: -0.45 }, at: [0.3150303363800049, 0.186448335647583, 0.9305872917175293], look: 86, hours: 16.2 },
    slate: { survey: { ground: 6371524.963665009, above: 0, pitch: -0.15 }, at: [0.33828598260879517, 0.3272618055343628, -0.8823050260543823], look: 54, hours: 15.8 },
    limestone: { survey: { ground: 6372264.796367644, above: 0, pitch: -0.15 }, at: [0.9456245303153992, -0.28511786460876465, 0.1565311700105667], look: 104, hours: 15.8 },
    sandstone: { survey: { ground: 6371000.018743515, above: 0, pitch: -0.15 }, at: [-0.21522393822669983, -0.35234880447387695, -0.9107847809791565], look: 179, hours: 15.8 },
    basalt: { survey: { ground: 6372585.151029587, above: 0, pitch: -0.15 }, at: [0.6203383207321167, 0.607410192489624, -0.49621886014938354], look: -176, hours: 8.6 },
    syenite: { survey: { ground: 6372153.2612810135, above: 0, pitch: -0.15 }, at: [0.8809196352958679, 0.3220090866088867, -0.3468293845653534], look: 91, hours: 16.2 },
    serpentinite: { survey: { ground: 6371499.441438674, above: 0, pitch: -0.15 }, at: [-0.9334561228752136, 0.2891641855239868, -0.21223518252372742], look: -169, hours: 8.3 },
    shale: { survey: { ground: 6371608.800008773, above: 0, pitch: -0.15 }, at: [0.47417739033699036, 0.3146566152572632, 0.8222814798355103], look: -116, hours: 8.3 },
    dolomite: { survey: { ground: 6372109.75373459, above: 0, pitch: -0.15 }, at: [-0.9075577259063721, -0.41287827491760254, 0.07661948353052139], look: -122, hours: 8.3 },
    redbeds: { survey: { ground: 6372848.143606186, above: 225, pitch: -0.32 }, at: [0.8997342586517334, 0.43004870414733887, 0.0744071826338768], look: -26, hours: 8.6 },
    andesite: { survey: { ground: 6372353.448732375, above: 0, pitch: -0.15 }, at: [-0.8596793413162231, 0.5000678300857544, 0.10432443767786026], look: 24, hours: 15.8 },
    organpipe: { survey: { ground: 6372040.967739105, above: 26, pitch: -0.162 }, at: [-0.7572317123413086, -0.17748524248600006, 0.6285690069198608], look: 131, hours: 16 },
    marl: { survey: { ground: 6373190.703992845, above: 27, pitch: -0.13 }, at: [-0.7033020853996277, -0.42928609251976013, -0.5666387677192688], look: 162, hours: 16 },
    ironstone: { survey: { ground: 6371141.270216942, above: 48, pitch: -0.29 }, at: [0.9769731063276232, 0.052381822848218317, 0.20683252681252162], look: 67, hours: 16 },
    travertine: { survey: { ground: 6373151.110332489, above: 36, pitch: -0.19 }, at: [-0.20222825980505352, 0.28798844196852735, 0.9360375997943459], look: 223, hours: 8.5 },
    oldiron: { at: [0.9691723585128784, 0.0015445947647094727, 0.2463785856962204], look: 233, hours: 8.2 },
    hatch: { at: [0.992869192974565, 0.0972693481519082, -0.06891617772438495], look: 90.33931746133203, hours: 16.200000000000003 },
    contact: { at: [-0.8983997702598572, -0.37955331802368164, -0.2209457904100418], look: 34, hours: 13 },
    folds: { at: [0.8994103670120239, -0.40999770164489746, 0.15153492987155914], look: 34, hours: 13 },
    /** Granite boulders with caps of snow, 3,360 m up. */
    snowfield: { at: [-0.54391, -0.68065, 0.49078], look: 60 },
} satisfies Record<string, Place>;

// Preserve the reference directions above for the renderer checks and benchmark.
// The picker and terrain checks below share the new overlooks. Without a ground radius, above is measured from sea level.
export const LANDMARKS = {
    rim: ['Alpine wall', 'Mountain ranges'],
    scarps: ['Broken ridges', 'Mountain ranges'],
    icefall: ['High pass', 'Mountain ranges'],
    rift: ['Rift', 'Mountain ranges'],
    horseshoe: ['Twisted ridge', 'Mountain ranges'],
    drain8: ['Side valleys', 'Mountain ranges'],
    drain4: ['Headwaters', 'Mountain ranges'],
    drain1: ['River plain', 'Mountain ranges'],
    arch: ['Syenite arch', 'Stone arches'],
    span: ['Red rock span', 'Stone arches'],
    gate: ['Basalt gate', 'Stone arches'],
    bridge: ['High bridge', 'Stone arches'],
    ledge: ['Basalt · upper bank', 'Stone arches'],
    deeps: ['Deep basin', 'Ocean beds'],
    tors: ['Rocky hills', 'Landscapes'],
    bank: ['Outer shelf', 'Coasts and dunes'],
    green: ['Rolling plain', 'Landscapes'],
    snowledge: ['Snow ledges', 'Mountain ranges'],
    alps: ['Alps', 'Mountain ranges'],
    buttress: ['Syenite · lower bank', 'Stone arches'],
    trench: ['Trench bend', 'Ocean beds'],
    canyon: ['Long trench', 'Ocean beds'],
    scarp: ['Trench wall', 'Ocean beds'],
    scree: ['Broken beds', 'Ocean beds'],
    boulders: ['Boulder field', 'Ocean beds'],
    rubble: ['Deep gravel', 'Ocean beds'],
    strand: ['Shoreline', 'Coasts and dunes'],
    headland: ['Exposed headland', 'Coasts and dunes'],
    dunes: ['Dune crests', 'Coasts and dunes'],
    drift: ['Windward sands', 'Coasts and dunes'],
    pasture: ['Boulder pasture', 'Mountain ranges'],
    meadows: ['Alpine meadows', 'Mountain ranges'],
    highlands: ['Rolling highlands', 'Mountain ranges'],
    treeline: ['Upper valley', 'Mountain ranges'],
    divide: ['Snow basin', 'Mountain ranges'],
    causeway: ['Column valley', 'Landscapes'],
    alcove: ['Cliff dwellings', 'Stone arches'],
    collapse: ['Valley rockfall', 'Caves and cliffs'],
    vault: ['Organ pipe vault', 'Caves and cliffs'],
    window: ['Red rock window', 'Caves and cliffs'],
    shelter: ['Basalt shelter', 'Caves and cliffs'],
    ribs: ['Folded ribs', 'Caves and cliffs'],
    fissure: ['Glacial cleft', 'Caves and cliffs'],
    worldtree: ['The petrified tree', 'World tree'],
    cloister: ['Travertine cloister', 'World tree'],
    alcoves: ['The inner doorways', 'World tree'],
    coral: ['Granite crags', 'World tree'],
    tor: ['Among granite tors', 'World tree'],
    pipes: ['The fluted crown', 'World tree'],
    marlspur: ['The hanging spur', 'World tree'],
    ore: ['The iron finger', 'World tree'],
    deadwood: ['The granite fan', 'World tree'],
    breakage: ['The shattered limb', 'World tree'],
    rimnear: ['Branch shadows', 'World tree'],
    east: ['Along the root', 'World tree'],
    newtop: ['The high bark', 'World tree'],
    roots: ['The buried feet', 'World tree'],
    footwall: ['Root valley', 'World tree'],
    portals: ['The great mouths', 'World tree'],
    heart: ['Heartwood', 'World tree'],
    sanctum: ['The inner vault', 'World tree'],
    bough: ['Under the broken arm', 'World tree'],
    spire: ['The broken tip', 'World tree'],
    zenith: ['Above the air', 'World tree'],
    limb: ['Across the horizon', 'World tree'],
    orbit: ['The limb of the planet', 'World tree'],
    gallery: ['The hanging gallery', 'World tree'],
    nave: ['The great hall', 'World tree'],
    archlight: ['Between the ribs', 'World tree'],
    knot: ['Amber burl', 'World tree'],
    talon: ['From the scree', 'World tree'],
    shaft: ['Above the abyss', 'World tree'],
    plain: ['Looking up from the basin', 'World tree'],
    porch: ['Before the first door', 'World tree'],
    courtyard: ['At the sunk arcade', 'World tree'],
    sill: ['The deep arch', 'World tree'],
    below: ['Across the dry lake', 'World tree'],
    underarm: ['The east shoulder', 'World tree'],
    cinder: ['Shadow on the basin', 'World tree'],
    globe: ['One planet', 'World tree'],
    farshore: ['The distant limb', 'World tree'],
    sunrise: ['First light over the basin', 'World tree'],
    summit: ['The last branch', 'World tree'],
    hook: ['The highest spur', 'World tree'],
    returning: ['Back across the ribs', 'World tree'],
    eclipse: ['Twilight on the crown', 'World tree'],
    basinwall: ['Under the roots', 'World tree'],
    floor: ['First hall floor', 'World tree'],
    landing: ['The long threshold', 'World tree'],
    dais: ['Across the great room', 'World tree'],
    trail: ['Right buttress', 'World tree'],
    shadow: ['Sun on the sill', 'World tree'],
    rootwalk: ['The low path', 'World tree'],
    perch: ['A step above space', 'World tree'],
    pinch: ['The high fork', 'World tree'],
    backlit: ['Three windows', 'World tree'],
    rootbank: ['Where roots meet sand', 'World tree'],
    airway: ['Between the branches', 'World tree'],
    channel: ['Through the cloister', 'World tree'],
    longshadow: ['Long evening shadow', 'World tree'],
    highorbit: ['Shadow from orbit', 'World tree'],
    flyby: ['Along the outer bough', 'World tree'],
    canopy: ['The open crown', 'World tree'],
    curl: ['The basalt curl', 'World tree'],
    crown: ['Forks of mineral ivy', 'World tree'],
    sawcut: ['Petrified growth rings', 'World tree'],
    fallen: ['The fallen limb', 'World tree'],
    sap: ['Beneath the bark', 'World tree'],
    years: ['Inside the growth rings', 'World tree'],
} as const;

export const VISITS = {
    ...PLACES,
    granite: { survey: { ground: 6371707.74, above: 28.91056, pitch: -0.22 }, at: [-0.5151982811155078,0.4375091920892349,0.7369914775443819], look: 322, hours: 8.7 },
    gneiss: { survey: { ground: 6372753.31, above: 32.5726, pitch: -0.17 }, at: [-0.509182870388031,0.05013924837112427,0.859196662902832], look: 299, hours: 9.85 },
    slate: { survey: { ground: 6373434.11, above: 20.92775, pitch: -0.15 }, at: [0.9948604702949524,0.0665765330195427,-0.07628905773162842], look: 196, hours: 14.6 },
    limestone: { survey: { ground: 6372638.98, above: 21, pitch: -0.22 }, at: [-0.9827431440353394,0.17547643184661865,0.05851272866129875], look: 11, hours: 15.65 },
    sandstone: { survey: { ground: 6373609.95, above: 37.85483, pitch: -0.17 }, at: [-0.9481198787689209,0.010494392365217209,-0.31773969531059265], look: 22, hours: 14.45 },
    basalt: { survey: { ground: 6374041.47, above: 465.86876, pitch: 0.01 }, at: [-0.9143523074964788,0.1457435869565217,-0.3777812391277674], look: 270, hours: 9.9 },
    syenite: { survey: { ground: 6372550.01, above: 53.18696, pitch: -0.27 }, at: [-0.7043688725173931,0.4304463230798119,0.5644293174310197], look: 106, hours: 15.3 },
    serpentinite: { survey: { ground: 6373142.2, above: 151.05953, pitch: -0.24 }, at: [0.194878950715065,-0.23174715042114258,-0.9530558586120605], look: 305, hours: 9.45 },
    shale: { survey: { ground: 6371176.24, above: 37.42602, pitch: -0.2 }, at: [-0.31608062982559204,-0.501104474067688,0.8055974245071411], look: 291, hours: 9 },
    dolomite: { survey: { ground: 6372361.53, above: 25.06584, pitch: -0.18 }, at: [-0.7089846730232239,0.34158700704574585,-0.6169756650924683], look: 68, hours: 15.6 },
    redbeds: { survey: { ground: 6373712.47, above: 61.22869, pitch: -0.17 }, at: [0.3971063494682312,0.302962064743042,0.866325855255127], look: 92, hours: 14.45 },
    andesite: { survey: { ground: 6372602.32, above: 159.82712, pitch: -0.17 }, at: [-0.45822247862815857,0.15553289651870728,0.8751237392425537], look: 112, hours: 14.45 },
    organpipe: { survey: { ground: 6373367.96, above: 44.7659, pitch: -0.22 }, at: [-0.699068546295166,0.054237913340330124,0.7129945755004883], look: 68, hours: 15.3 },
    marl: { survey: { ground: 6373188.24, above: 55, pitch: -0.19 }, at: [-0.13572511076927185,-0.5379164218902588,-0.8320003151893616], look: 73, hours: 16 },
    ironstone: { survey: { ground: 6371755.2, above: 69.20984, pitch: -0.32 }, at: [0.8459523212007461,-0.4923063586956522,-0.20493686696857982], look: 124, hours: 15.4 },
    travertine: { survey: { ground: 6373687.92, above: 40.42829, pitch: -0.19 }, at: [0.8422170087408092,0.22813815217391303,0.48849103749235384], look: 270, hours: 9.9 },
    rim: { survey: { above: 7782.808029514737, pitch: -0.05317864335336802 }, at: [-0.8494693007154945,-0.08001302392085174,-0.5215360228641639], look: -15.076322493801367, hours: 8.5 },
    scarps: { survey: { above: 9601.98129716143, pitch: -0.21009832359162064 }, at: [-0.9074452816755634,0.2572957118214502,0.3321776293537099], look: 142.40175923175374, hours: 16 },
    icefall: { survey: { above: 9746.370768135414, pitch: -0.21009826684714275 }, at: [0.9233540858861652,-0.38307890340840506,0.02584155259921685], look: -127.62230986839536, hours: 8.5 },
    rift: { survey: { above: 38690, pitch: -0.4908209577979376 }, at: [0.892098181706709,-0.2277143291687323,-0.39026531806812903], look: 28.07805210594966, hours: 16.35 },
    horseshoe: { survey: { above: 25550.00000000068, pitch: -0.3126105654516927 }, at: [-0.31294083355433283,0.13420698029141748,0.9402427990340465], look: 108.92045205602507, hours: 16.75 },
    drain8: { survey: { above: 14700, pitch: -0.98 }, at: [-0.9774500398861694,0.20478057861328125,-0.05153963668222387], look: 157, hours: 8.8 },
    drain4: { survey: { above: 8820, pitch: -0.55 }, at: [-0.246583446203731,0.07735443115234375,-0.9660294488468708], look: 89, hours: 8.8 },
    drain1: { survey: { above: 8820, pitch: -0.55 }, at: [0.8215628160814943,0.04589080810546875,0.5682680467558173], look: 38, hours: 15.85 },
    arch: { survey: { above: 2224.1303697591648, pitch: -0.01806170342693294 }, at: [0.4761234065585823,-0.1733956805794318,-0.8621139366020285], look: 48.98088870774768, hours: 15.4 },
    span: { survey: { above: 2779.5775348907337, pitch: -0.017965154062543624 }, at: [0.1031269507752522,-0.36581516417157056,0.9249562679856415], look: 89.14733214704843, hours: 15.4 },
    gate: { survey: { above: 2217.111688445322, pitch: -0.018065276973099082 }, at: [-0.6682363513356595,0.49854177197172417,-0.5521922494502242], look: -122.26711020545464, hours: 8.75 },
    bridge: { survey: { above: 2463.562563332729, pitch: -0.01805368050229081 }, at: [0.903392083410336,0.3806776769533643,-0.19740124087989605], look: 57.573756762450294, hours: 15.4 },
    ledge: { survey: { above: 2217.285617882386, pitch: -0.018151595513786378 }, at: [-0.668215215534998,0.4981255266497375,-0.5525933273461033], look: 10.063398335042018, hours: 15.4 },
    deeps: { survey: { ground: 6367419.07, above: 1370.50428, pitch: -0.34 }, at: [-0.5932745854329999,-0.46005555555555555,-0.6605862185072977], look: 89, hours: 15.85 },
    tors: { survey: { ground: 6371424.27, above: 196.0304, pitch: -0.52 }, at: [-0.839305920795823,-0.44072222222222224,-0.31832294004137035], look: 41, hours: 15.85 },
    bank: { survey: { ground: 6370624.13, above: 395.03918, pitch: -0.49 }, at: [-0.9370651481663477,-0.31477777777777777,0.15107567212911785], look: 114, hours: 15.85 },
    green: { survey: { ground: 6371262.86, above: 235.97061, pitch: -0.3 }, at: [0.9879679267347237,-0.14941517190470466,-0.0399309672832904], look: 70, hours: 15.85 },
    snowledge: { survey: { ground: 6377013.77, above: 713.72756, pitch: -0.17 }, at: [0.595451507730103,-0.5592133547387133,-0.5768170644353557], look: 27, hours: 15.85 },
    alps: { survey: { above: 9858.916674328968, pitch: -0.2100982226188275 }, at: [-0.8495664346671854,-0.08135506932401265,-0.5211700545716073], look: -15.078004783363623, hours: 8.5 },
    buttress: { survey: { above: 2224.2696390608326, pitch: -0.018130820654142912 }, at: [0.47595201915564245,-0.172880004091257,-0.8623121126640132], look: -178.6805108609874, hours: 8.75 },
    trench: { survey: { above: 1202.6568526504561, pitch: -0.5419447163997614 }, at: [-0.9144553231377245,-0.40345894820157746,0.03150141427233255], look: -61.98604709972117, hours: 8.3 },
    canyon: { survey: { above: 1202.6568526523188, pitch: -0.5419447163998127 }, at: [0.7677422692543417,-0.2997559933899933,-0.5663198322741065], look: 113.24182838615897, hours: 15.9 },
    scarp: { survey: { ground: 6366873.94, above: 218.63772, pitch: -0.16 }, at: [-0.9146958780437401,-0.4029733502868557,0.030723438095026357], look: -84.68611905353129, hours: 8.6 },
    scree: { survey: { ground: 6366873.86, above: 4.3017, pitch: -0.21 }, at: [-0.91469587804374,-0.40297335028685566,0.030723438095026357], look: -84.68611905353129, hours: 8.6 },
    boulders: { survey: { ground: 6367770.3, above: 5.18183, pitch: -0.28 }, at: [0.5860609737372364,-0.3622666666666666,0.7247726521360919], look: 42, hours: 15.65 },
    rubble: { survey: { ground: 6368004.73, above: 5.20233, pitch: -0.28 }, at: [-0.06709113727997294,-0.36373333333333335,-0.9290838721669331], look: 160, hours: 15.65 },
    strand: { survey: { above: 14643.097554445267, pitch: -0.4630938813514815 }, at: [-0.6042904517417993,0.7510767670578995,-0.2659261926165709], look: -12.977749872537537, hours: 15.8 },
    headland: { survey: { ground: 6370923.48, above: 224.21952, pitch: -0.38 }, at: [-0.606689744775517,-0.4822916666666667,-0.631919537479343], look: 283, hours: 7.95 },
    dunes: { survey: { ground: 6371037.22, above: 45.00289, pitch: -0.33 }, at: [0.7249452870452973,-0.43929166666666664,0.5305442134148987], look: 130, hours: 16.55 },
    drift: { survey: { ground: 6371075.76, above: 44.99609, pitch: -0.33 }, at: [0.7419293972344595,-0.43780833333333335,0.507803734510884], look: 290, hours: 7.95 },
    pasture: { survey: { ground: 6372241.44, above: 29.5422, pitch: 0.036 }, at: [0.5583555024543592,-0.18559310801976886,-0.8085754950123721], look: -12.753435980647977, hours: 8.7 },
    meadows: { survey: { ground: 6372020.13, above: 12.72865, pitch: 0.036 }, at: [0.4262082947874388,-0.22255922368036696,0.8768203244731363], look: -162.75561791091437, hours: 8.7 },
    highlands: { survey: { ground: 6372804.18, above: 174.63601, pitch: -0.109 }, at: [0.8192690733120019,0.25716336019536024,0.5125087235233418], look: -12.745127924100302, hours: 8.7 },
    treeline: { survey: { ground: 6371956.1, above: 9.43896, pitch: 0.036 }, at: [0.677111277827646,0.4789638945512394,0.5586715539160031], look: 47.2168205237187, hours: 15.6 },
    divide: { survey: { ground: 6372432.27, above: 26.53745, pitch: 0.036 }, at: [0.49733290569702493,-0.3506582702369344,0.7935356062744728], look: -57.77617344810321, hours: 8.7 },
    causeway: { survey: { ground: 6371942.65, above: 70.35666, pitch: -0.32 }, at: [-0.7376218487022523,-0.4032167934782609,0.5415996914457957], look: 124, hours: 15.4 },
    alcove: { survey: { ground: 6373280.46, above: 412.15553, pitch: -0.12 }, at: [0.14694635687304047,0.15561893885710185,0.9768262455886056], look: 225, hours: 9.9 },
    collapse: { survey: { above: 1718.1793684214354, pitch: 0.29748936241776314 }, at: [0.4259679089935778,-0.22292176791978305,0.8768450409822466], look: -150.02436414819817, hours: 7.8 },
    vault: { survey: { above: 2172.926933599636, pitch: -0.4606595277750853 }, at: [-0.699041959269471,0.0542974201858896,0.7130162195503382], look: 33.429525342947535, hours: 16.3 },
    window: { survey: { above: 3216.6062986431643, pitch: 0.07982832926936083 }, at: [0.5186923848630528,0.26701526669152315,0.812195208825276], look: 64.78256365904289, hours: 7.9 },
    shelter: { survey: { above: 3550.5852309279144, pitch: 0.17809375518413004 }, at: [-0.9143450545605544,0.1457185368612368,-0.3778084557228397], look: -132.20097068565846, hours: 7.9 },
    ribs: { survey: { above: 3513.2088005438745, pitch: -0.034 }, at: [-0.6172241436309218,0.4910274999999999,-0.614757147793196], look: 0, hours: 14.2 },
    rings: { survey: { above: 1754.698936461471, pitch: -0.27121003530854565 }, at: [0.7206045814706793,0.5137988579807773,0.46555318783262195], look: -41.62431711243973, hours: 7.8 },
    snowline: { survey: { above: 34570.62691529468, pitch: -0.8210120728479399 }, at: [0.6760887880621123,0.47615868518103055,0.562296058303254], look: 47.10957918334353, hours: 12 },
    fissure: { survey: { above: 4098.737965345383, pitch: -0.4356685495024125 }, at: [0.5543022088722086,0.4043409519709639,0.7275008287270917], look: -4.14448988699462, hours: 7.9 },
    worldtree: {"survey":{"above":75220.59814896435,"pitch":-0.055817712359807675},"at":[0.9996555193674876,-0.003102593169979788,0.02606178262783022],"look":90.00993282880266,"hours":15.6},
    cloister: {"survey":{"above":9102.259533150122,"pitch":0.023877077208798614},"at":[0.9999965111008814,0.00022883645756907232,0.0026316192620443315],"look":131.9775437272172,"hours":17.26},
    alcoves: {"survey":{"above":8894.712940019555,"pitch":0.08909797924160918},"at":[0.9999976938584912,0.00014577043068026308,0.002142668588601286],"look":149.62029319088373,"hours":16.9},
    coral: {"survey":{"above":51061.11774093937,"pitch":-0.4364752894379421},"at":[0.9999904831580051,0.004359970963628799,0.0001557132487010285],"look":41.10576503457864,"hours":15.4},
    tor: {"survey":{"above":51066.72341544554,"pitch":-0.6247839528444189},"at":[0.9999896102892856,0.004515680270692818,-0.0006228524511300439],"look":-13.965736150300545,"hours":14.1},
    pipes: {"survey":{"above":57824.46486136317,"pitch":-0.1506215829167456},"at":[0.9998717549583334,-0.015866042160197574,0.0021776920612035884],"look":98.88653336743683,"hours":14.8},
    marlspur: {"survey":{"above":94049.26508684922,"pitch":0.08041256539658326},"at":[0.9999923797816801,0.003248235108339564,0.002165490072226376],"look":80.55407740932608,"hours":15.1},
    ore: {"survey":{"above":47593.45962960925,"pitch":-0.1920515924094869},"at":[0.9999075405486666,-0.013554371459603302,0.0010905816116922199],"look":101.4614450834507,"hours":13.8},
    deadwood: {"survey":{"above":44397.571468194015,"pitch":-0.010386655666653286},"at":[0.9999380285533727,0.007793749248272585,0.007949624233238037],"look":113.33107367544046,"hours":14.9},
    breakage: {"survey":{"above":31248.745558079332,"pitch":0.2297192215218228},"at":[0.9999611471581369,0.007653560795180992,0.004373463311531995],"look":129.1362856302558,"hours":15.7},
    rimnear: {"survey":{"above":826035.5702886451,"pitch":-1.2326211208315265},"at":[0.9988834888739722,0,0.04724167286370156],"look":90,"hours":8.9},
    east: {"survey":{"above":8740.127152515575,"pitch":-0.1078408769199686},"at":[0.9999937102214641,0.0025079391450293,0.0025079391450293],"look":97.11150396989497,"hours":15.3},
    newtop: {"survey":{"above":985,"pitch":-0.53,"ground":6508063.150107597},"at":[0.999986816751045,-0.005124671286532945,0.0003225962140803113],"look":-34,"hours":14.7},
    roots: {"survey":{"above":9173.19514133595,"pitch":0.06154794677299015},"at":[0.9999728541630394,0.0029779755844980796,0.006739628954390391],"look":113.02530835747073,"hours":15.9},
    footwall: {"survey":{"above":4552.858380204067,"pitch":0.4351110285278149},"at":[0.9999917092083811,0.0010979439988171387,0.003921228567204066],"look":98.54412651235486,"hours":16.45},
    portals: {"survey":{"above":22734.79978642706,"pitch":-0.046934668448660684},"at":[0.9999945572052146,-0.0003128062177472245,0.0032844652863458575],"look":86.42397372625422,"hours":15.8},
    heart: {"survey":{"above":21801.148948714137,"pitch":0.010254184262839847},"at":[0.9999998202746045,-0.000156425951112909,0.0005787760191177633],"look":-95.54525778869883,"hours":16.5},
    sanctum: {"survey":{"above":22003.748630216345,"pitch":-0.19952212280732637},"at":[0.999999413635536,-0.00020334729199533816,0.001063662758129461],"look":74.84499315871696,"hours":15.4},
    bough: {"survey":{"above":25109.83332838025,"pitch":0.7220714710294202},"at":[0.9999828281047008,0.004064970845954068,0.004221315878490763],"look":77.44293512049981,"hours":14.8},
    spire: {"survey":{"above":132134.24434710573,"pitch":-0.3011274931081422},"at":[0.9999793569774109,-0.0023065800945196316,0.005997108245751042],"look":113.63233658199823,"hours":15.5},
    zenith: {"survey":{"above":138075.2799456846,"pitch":-0.442562465407256},"at":[0.999988434617446,-0.004301686306543016,0.002150843153271508],"look":118.43157459019272,"hours":14.7},
    limb: {"survey":{"above":25907.534113652073,"pitch":-0.00534665676713566},"at":[0.9928234801161601,0,0.11958903515806368],"look":90,"hours":15},
    orbit: {"survey":{"above":463338.7390441811,"pitch":-1.116722819294982},"at":[0.9995114759201051,0.010973995124287496,0.02926398699809999],"look":110.5468423526264,"hours":15.7},
    gallery: {"survey":{"above":9453.06933606416,"pitch":0.024446177157063487},"at":[0.999991682512905,0.00017240155017932978,0.00407494573151143],"look":92.99838479719689,"hours":15.7},
    nave: {"survey":{"above":9602.803027313203,"pitch":0.0006977515367721546},"at":[0.9999995606955332,-0.00032912250845698203,0.000877660022551952],"look":-68.66311992182847,"hours":16.8},
    archlight: {"survey":{"above":21701.31712721195,"pitch":0.15258526862344549},"at":[0.9999997939639056,-0.00046928518183110687,0.0004379995030423664],"look":-72.11618208604965,"hours":17.25},
    knot: {"survey":{"above":16028.182183010504,"pitch":-0.013700639806985373},"at":[0.999995587590628,0.0009394040277976778,0.0028182120833930334],"look":104.93121424144641,"hours":16.3},
    talon: {"survey":{"above":1152.6190134529024,"pitch":0.39261034755848073},"at":[0.9999760490649585,0.0037663881320714066,0.005806515036943419],"look":126.85800747229412,"hours":16.6},
    shaft: {"survey":{"above":78011.86229332443,"pitch":-0.1879682629601496},"at":[0.9998430980877488,0.006977813184545394,0.016281564097272584],"look":117.67784390498626,"hours":14.8},
    plain: {"survey":{"above":-2547.2923166016117,"pitch":0.6936627340341334},"at":[0.9999760212267551,0.0037685763091314987,0.005809888476577727],"look":121.70813359284445,"hours":16.5},
    porch: {"survey":{"above":8932.768454538658,"pitch":0.0175416646942347},"at":[0.9999948638244746,0.00021943804908450986,0.003197525858088572],"look":95.1584560470859,"hours":16.6},
    courtyard: {"survey":{"above":320,"pitch":0.25,"ground":6376922.461193305},"at":[0.9999965111008814,0.00022883645756907232,0.0026316192620443315],"look":131.9775437272172,"hours":17.1},
    sill: {"survey":{"above":19803.129497888498,"pitch":0.1978209528343418},"at":[0.9999995103122683,-0.0003129497121838481,0.0009388491365515443],"look":-85.91003158880338,"hours":16.75},
    below: {"survey":{"above":5519.505184627138,"pitch":0.555743941138036},"at":[0.9999185284097062,0.0023523804777518184,0.012546029214676364],"look":100.61880975322265,"hours":16.4},
    underarm: {"survey":{"above":44165.62529760506,"pitch":0.4462960290722078},"at":[0.9999741822257944,0.0054558217268749504,0.0046764186230356716],"look":110.41877063795467,"hours":16.1},
    cinder: {"survey":{"above":21325.39847589284,"pitch":-0.7595435065505235},"at":[0.999949095445615,-0.001251500745238567,-0.010012005961908536],"look":-101.48301505151423,"hours":14.5},
    globe: {"survey":{"above":8390043.628415981,"pitch":-1.5627693023230937},"at":[0.4337769172142953,0,0.901020302819011],"look":90,"hours":10.55},
    farshore: {"survey":{"above":682715.0495324098,"pitch":-0.4334154078106488},"at":[0.898250064754177,0,0.4394847223386914],"look":90,"hours":13.3},
    sunrise: {"survey":{"above":78085.59409781825,"pitch":-0.07417455471469005},"at":[0.9996766062308544,0,0.025429961753041744],"look":90,"hours":18.34},
    summit: {"survey":{"above":138685.81880876888,"pitch":-0.7801818473461801},"at":[0.999986816751045,-0.005124671286532945,0.0003225962140803113],"look":-125.64358473842161,"hours":14.7},
    hook: {"survey":{"above":140077.56058856938,"pitch":-0.5997291611675235},"at":[0.9999880879028321,-0.004761116683303301,0.0010750908639717133],"look":121.14571569994816,"hours":13.8},
    returning: {"survey":{"above":23303.718936096877,"pitch":-0.17092447335090788},"at":[0.9999994183985841,-0.000531723257050058,0.0009383351595001024],"look":59.03599334151011,"hours":17.2},
    eclipse: {"survey":{"above":78680.37967773993,"pitch":-0.04999153100721293},"at":[0.9997394631084301,0.0012403715423181516,0.022791827090096035],"look":93.11425476836234,"hours":7.1},
    basinwall: {"survey":{"above":4.5,"pitch":0.67,"ground":6368311.430400684},"at":[0.9999760212267551,0.0037685763091314987,0.005809888476577727],"look":121.70813359284445,"hours":16.5},
    floor: {"survey":{"above":11,"pitch":0.35,"ground":6376789.738726776},"at":[0.9999995606955332,-0.00032912250845698203,0.000877660022551952],"look":-68.66311992182847,"hours":16.8},
    landing: {"survey":{"above":137,"pitch":0.27,"ground":6390108.09293783},"at":[0.9999995103122683,-0.0003129497121838481,0.0009388491365515443],"look":-85.91003158880338,"hours":16.75},
    dais: {"survey":{"above":16,"pitch":0.42,"ground":6376922.461193305},"at":[0.9999965111008814,0.00022883645756907232,0.0026316192620443315],"look":131.9775437272172,"hours":17.18},
    trail: {"survey":{"above":14,"pitch":0.5,"ground":6368269.536461374},"at":[0.9999728541630394,0.0029779755844980796,0.006739628954390391],"look":113.02530835747073,"hours":15.9},
    shadow: {"survey":{"above":113,"pitch":0.19,"ground":6377030.684958444},"at":[0.9999948638244746,0.00021943804908450986,0.003197525858088572],"look":95.1584560470859,"hours":17.12},
    rootwalk: {"survey":{"above":92,"pitch":0.64,"ground":6368311.430400684},"at":[0.9999760212267551,0.0037685763091314987,0.005809888476577727],"look":121.70813359284445,"hours":16.5},
    perch: {"survey":{"above":9,"pitch":-0.17,"ground":6508533.599681071},"at":[0.9999862044438741,-0.005245093836808939,0.0002826881271156546],"look":-84,"hours":14.7},
    pinch: {"survey":{"above":56482.21658339538,"pitch":0.2864822876401907},"at":[0.9999980260360505,0.0012300882375495077,0.0015603867886484915],"look":126.76359964319765,"hours":15.6},
    backlit: {"survey":{"above":7803.050622807816,"pitch":-0.10201771235980918},"at":[0.999998663440233,0.00004193688936051925,0.0016344292719214116],"look":-13.651435222952784,"hours":15.6},
    rootbank: {"survey":{"above":6155.949167309329,"pitch":-0.1936051392792078},"at":[0.9999755456556884,0.002352145708771417,0.006586007984559968],"look":118.18958647297288,"hours":15.3},
    airway: {"survey":{"above":74062.0633163806,"pitch":-0.022043283266014575},"at":[0.9999903704082643,-0.0031031508779154828,0.0031031508779154828],"look":101.3145662287327,"hours":15.6},
    longshadow: {"survey":{"above":602644.4023193493,"pitch":-0.66923281342245},"at":[0.9924509482729231,-0.03233603364189339,-0.11830256210448802],"look":-74.82262907901573,"hours":16.85},
    highorbit: {"survey":{"above":1111813.7087595593,"pitch":-1.2527009043047885},"at":[0.9984212210514167,-0.03822091677428794,0.041160987295387017],"look":47.1662341539257,"hours":14.5},
    canopy: {"survey":{"above":82958.01039951015,"pitch":-0.018339621744395154},"at":[0.9998515623439188,-0.0034087609439898054,0.016888861040676762],"look":88.42344994481627,"hours":15.6},
    curl: {"survey":{"above":62753.88090032525,"pitch":-0.29111336614270406},"at":[0.9998828241001628,-0.01492130438576335,0.003419465588404101],"look":87.13759477388825,"hours":14.5},
    sawcut: {"survey":{"above":60200,"pitch":-0.45},"at":[0.999985783299805,0.004353713448873389,0.003078697367417611],"look":132,"hours":15.6},
    fallen: {at:[1,0,0],look:0,hours:15.6} as Place,
    sap: {at:[1,0,0],look:0,hours:15.8} as Place,
    years: {"at":[0.999994435174787,0.003051592465771403,0.0013481108564817087],"look":112.47943439710343,"hours":15.1,"survey":{"above":53095.477583062835,"pitch":-0.34653790490937975}},
    crown: {"survey":{"above":112366.64087416884,"pitch":-0.12233212954369722},"at":[0.9999434489988801,-0.003547539615451834,0.010025655434972575],"look":87.35745470593527,"hours":15.6},
    flyby: {"survey":{"above":61341.564313884825,"pitch":0.009693734849596914},"at":[0.999946898915353,-0.010105184768267715,0.002021036953653543],"look":171.46884812905097,"hours":15.6},
    channel: {"survey":{"above":9265.914717035368,"pitch":0.014864587416883781},"at":[0.999997505634209,0.00018807993523154278,0.0022256125669065895],"look":90.48983837529119,"hours":17},
} satisfies Record<string, Place>;

// The surveys are stored in the tree frame. Rotate both eye and bearing,
// since north on the new planet need not point along the branch.
if (site.up[0] !== 1) {
    for (const [key, [,group]] of Object.entries(LANDMARKS)) {
        if (group!=='World tree') continue;
        const place = (VISITS as Record<string,Place>)[key]!;
        const at = onPlanet(place.at);
        const aim = onPlanet(gaze(place));
        const project = (degrees: number): number => bearing(at,degrees).reduce((sum,v,i)=>sum+v*aim[i]!,0);
        Object.assign(place,{at,look:Math.atan2(project(90),project(0))*180/Math.PI});
    }
}

// Surveyed only after the ground shader chooses a site for the fallen fork.
export function positionFall({base:[x,y,z],axis:[u,,v]}: Fall): void {
    const view=(place:Place,back:number,side:number,lift:number,along:number,across:number,pitch:number)=>{
        const eye=onPlanet([6371000+(y+lift)*1000,(x+back*u+side*v)*1000,(z+back*v-side*u)*1000]);
        const radius=Math.hypot(...eye);
        const at=eye.map(a=>a/radius) as Vec3;
        const ahead=onPlanet([-lift,-along*u-across*v,-along*v+across*u]);
        const project=(degrees:number)=>bearing(at,degrees).reduce((sum,a,i)=>sum+a*ahead[i]!,0);
        const look=Math.atan2(project(90),project(0))*180/Math.PI;
        Object.assign(place,{at,look,survey:{above:radius-6371000,pitch}});
    };
    view(VISITS.fallen,9,16.1,7.3,15,15.7,-.335);
    view(VISITS.sap,1.8,6.9,-1.7,4.4,5.8,.034);
}

/** By name; or any direction, as three numbers. */
export function placeOf(name: string): Place | undefined {
    const named = (VISITS as Record<string, Place>)[name];
    if (Object.hasOwn(VISITS, name)) {
        if (!worldTree && LANDMARKS[name as keyof typeof LANDMARKS]?.[1]==='World tree') return undefined;
        return named;
    }
    const at = name.split(',').map(Number);
    return at.length === 3 && at.every(Number.isFinite) && Math.hypot(...at) > 0 ? { at: at as unknown as Vec3 } : undefined;
}

/**
 * Where one looks first at a place: to its bearing, or as at the start. There it is along one line, a little below the horizon; anywhere else that same line points up into the sky or
 * down at the feet, so it is laid down on the ground and lowered by as much as there.
 */
export function gaze({ at, look }: Place): Vec3 {
    if (look !== undefined) return bearing(at, look);
    const flat = (line: Vec3, place: Vec3): { along: Vec3; up: Vec3; level: number; rise: number } => {
        const l = Math.hypot(...place), up = place.map((v) => v / l) as Vec3, rise = line[0] * up[0] + line[1] * up[1] + line[2] * up[2], way = line.map((v, k) => v - up[k]! * rise) as Vec3;
        return { along: way, up, level: Math.hypot(...way), rise };
    };
    const start = flat([30, 8, 20], PLACES.start.at as unknown as Vec3), here = flat([30, 8, 20], at), { along, up, level } = here.level > 5 ? here : flat([20, 8, -30], at);
    return along.map((v, k) => v / level * start.level + up[k]! * start.rise) as Vec3;
}

/** 100 m level over the ground there, towards a compass bearing. North is the axis of the world, y. */
export function bearing(at: Vec3, degrees: number): Vec3 {
    const long = Math.hypot(...at), [x, y, z] = at.map((v) => v / long) as [number, number, number], side = Math.hypot(x, z) || 1, a = degrees * Math.PI / 180;
    const east: Vec3 = [z / side, 0, -x / side], north: Vec3 = [-y * x / side, side, -y * z / side];
    return east.map((v, k) => 100 * (v * Math.sin(a) + north[k]! * Math.cos(a))) as Vec3;
}
