// Preset library. Each entry lists only what differs from its model's defaults. `gain` trims are
// written by `dve_sound calibrate`, so presets sit at a similar loudness.

#include <iterator>

#include "dve/audio/procedural_sound.hpp"

namespace dve::audio {
namespace {

using enum ProceduralModel;

constexpr ProceduralPresetInfo kPresets[] = {
    // 0-11: engines
    {"Cross-Plane Muscle V8", "Engines", Engine,
     "gain=2.6 cylinders=8 banks=2 idle_rpm=680 redline_rpm=6200 lope=0.35 roughness=0.42 header_length=0.55 header_spread=0.22 pipe_length=2.6 pipe_diameter=64 muffler=0.3 rasp=0.35 turbulence=0.35 pops=0.35 intake_level=0.45 bass=5 treble=-7"},
    {"Flat-Plane Exotic V8", "Engines", Engine,
     "gain=-0.7 cylinders=8 banks=1 idle_rpm=950 redline_rpm=8800 lope=0.08 roughness=0.2 inertia=0.12 header_length=0.45 header_spread=0.06 pipe_length=1.7 pipe_diameter=58 muffler=0.18 rasp=0.6 pulse_sharpness=0.7 turbulence=0.3 pops=0.4 intake_level=0.6 intake_length=0.22 bass=2 treble=-3"},
    {"Exotic V10", "Engines", Engine,
     "gain=-0.4 cylinders=10 banks=1 idle_rpm=1000 redline_rpm=9000 lope=0.05 roughness=0.18 inertia=0.1 header_length=0.42 header_spread=0.1 pipe_length=1.5 pipe_diameter=60 muffler=0.12 rasp=0.7 pulse_sharpness=0.75 pops=0.35 intake_level=0.65 intake_length=0.2 bass=2 treble=-3"},
    {"Grand Tourer V12", "Engines", Engine,
     "gain=2.6 cylinders=12 banks=1 idle_rpm=850 redline_rpm=8200 lope=0.03 roughness=0.12 inertia=0.2 header_length=0.5 header_spread=0.04 pipe_length=2.2 pipe_diameter=62 muffler=0.35 rasp=0.4 pulse_sharpness=0.55 turbulence=0.22 pops=0.15 intake_level=0.55 intake_length=0.28 bass=3 treble=-4"},
    {"Boxer Four Turbo", "Engines", Engine,
     "gain=1.9 cylinders=4 banks=1 idle_rpm=780 redline_rpm=7000 header_length=0.8 header_spread=0.85 pipe_length=2.6 pipe_diameter=66 muffler=0.32 rasp=0.35 roughness=0.35 lope=0.15 turbo_level=0.45 turbo_hz=7500 turbo_lag=0.6 blow_off=0.7 pops=0.35 bass=4 treble=-6"},
    {"Rally Inline-5", "Engines", Engine,
     "gain=0.4 cylinders=5 banks=0 idle_rpm=950 redline_rpm=7800 header_length=0.6 header_spread=0.1 pipe_length=2 pipe_diameter=68 muffler=0.12 rasp=0.55 roughness=0.35 inertia=0.12 turbo_level=0.5 turbo_hz=9000 turbo_lag=0.35 blow_off=0.9 pops=0.9 pulse_sharpness=0.65 bass=3 treble=-4"},
    {"Twin-Rotor Wankel Rotary", "Engines", Engine,
     "gain=-3.4 cylinders=2 two_stroke=1 banks=0 idle_rpm=1000 redline_rpm=9200 lope=0.55 roughness=0.45 inertia=0.12 header_length=0.35 pipe_length=2.3 pipe_diameter=70 muffler=0.15 rasp=0.75 pulse_sharpness=0.9 turbulence=0.4 pops=0.6 mechanical_level=0.15"},
    {"Semi-Truck Inline-6 Diesel", "Engines", Engine,
     "gain=-2.5 cylinders=6 banks=0 idle_rpm=600 redline_rpm=2100 inertia=0.9 roughness=0.3 lope=0.04 load=0.8 header_length=0.5 pipe_length=3.8 pipe_diameter=125 muffler=0.45 rasp=0.2 turbulence=0.4 pops=0 knock=0.65 mechanical_level=0.8 block_hz=1500 turbo_level=0.5 turbo_hz=6000 turbo_lag=1.1 blow_off=0.1 bass=5 treble=-7"},
    {"Two-Stroke Dirt Bike", "Engines", Engine,
     "gain=-7.2 cylinders=1 two_stroke=1 banks=0 idle_rpm=1500 redline_rpm=10500 inertia=0.05 roughness=0.6 lope=0.2 header_length=0.3 pipe_length=0.85 pipe_diameter=34 muffler=0.15 muffler_length=0.25 rasp=0.75 pulse_sharpness=0.85 turbulence=0.35 pops=0.15 intake_level=0.5 intake_length=0.12 mechanical_level=0.5 block_hz=2600"},
    {"9-Cylinder Radial Aircraft", "Engines", Engine,
     "gain=-4.1 cylinders=9 banks=0 idle_rpm=450 redline_rpm=2600 inertia=0.9 roughness=0.5 lope=0.15 header_length=0.4 header_spread=0.5 pipe_length=0.7 pipe_diameter=90 muffler=0 rasp=0.4 turbulence=0.4 pops=0.35 mechanical_level=0.5 block_hz=900 prop_blades=3 prop_ratio=0.67 prop_level=1 bass=4 treble=-5"},
    {"Cruiser 45-deg V-Twin", "Engines", Engine,
     "gain=1.0 cylinders=2 banks=0 fire_offset=45 idle_rpm=780 redline_rpm=5400 inertia=0.22 roughness=0.45 lope=0.3 header_length=0.65 header_spread=0.3 pipe_length=1.3 pipe_diameter=48 muffler=0.15 rasp=0.4 pulse_sharpness=0.65 pops=0.5 mechanical_level=0.5 block_hz=1700 bass=4 treble=-5"},
    {"Two-Stroke Chainsaw", "Engines", Engine,
     "gain=-14.3 cylinders=1 two_stroke=1 banks=0 idle_rpm=2800 redline_rpm=13000 speed=0.7 throttle=0.9 inertia=0.05 roughness=0.55 lope=0.1 header_length=0.12 pipe_length=0.16 pipe_diameter=22 muffler=0.25 muffler_length=0.12 rasp=0.7 pulse_sharpness=0.9 turbulence=0.5 pops=0 mechanical_level=0.9 block_hz=3200 intake_level=0.5 intake_length=0.08"},

    // 12-21: machinery
    {"Turbofan Jet Engine", "Machines", Machine,
     "gain=-13.0 inertia=2.5 wobble=0.08 shaft_low=18 shaft_high=80 blades=24 blade_width=0.12 blade_level=0.4 unevenness=0.6 chop=0.05 tail_level=0.2 tail_ratio=2.7 whine_hz=5200 whine_track=0.75 whine_level=0.22 whine_harmonics=0.25 noise_level=1 noise_hz=420 noise_width=0.95 rumble=0.8 hiss=0.35 crackle=0.05 surge=0.2"},
    {"Helicopter Rotor & Turboshaft", "Machines", Machine,
     "gain=-7.0 inertia=2 wobble=0.12 shaft_low=2 shaft_high=5.6 blades=2 blade_width=0.05 blade_level=0.9 unevenness=0.18 slap=0.6 chop=0.75 tail_level=0.3 tail_ratio=5.4 whine_hz=6200 whine_track=0.4 whine_level=0.12 noise_level=0.7 noise_hz=650 noise_width=0.8 rumble=0.4 hiss=0.15 speed=0.85"},
    {"Electric Vehicle (EV) Motor", "Machines", Machine,
     "gain=-3.4 inertia=0.15 wobble=0.02 shaft_low=4 shaft_high=230 blades=8 blade_width=0.3 blade_level=0.35 unevenness=0.05 chop=0 tail_level=0.18 tail_ratio=4.5 whine_hz=5200 whine_track=1 whine_level=0.3 whine_harmonics=0.35 carrier_hz=9000 carrier_level=0.12 noise_level=0.25 noise_hz=700 noise_width=0.8 rumble=0.25 hiss=0.05"},
    {"Steam Locomotive & Whistle", "Machines", Machine,
     "gain=-16.0 inertia=2.5 wobble=0.1 shaft_low=0.4 shaft_high=4 blades=4 blade_width=0.22 blade_level=0.25 unevenness=0.45 chop=1 whine_level=0 noise_level=1.3 noise_hz=420 noise_width=0.85 rumble=0.7 hiss=0.25 surge=0.15 whistle_level=0.3 whistle_hz=390"},
    {"Liquid-Fuel Rocket Thruster", "Machines", Machine,
     "gain=-23.2 power=1 inertia=0.4 wobble=0.1 blade_level=0 chop=0 whine_level=0.02 whine_hz=7000 noise_level=1.3 noise_hz=170 noise_width=1 rumble=1.7 hiss=0.25 crackle=0.8 surge=0.3"},
    {"Turboprop Aircraft", "Machines", Machine,
     "gain=-8.2 inertia=1.5 wobble=0.08 shaft_low=8 shaft_high=18 blades=6 blade_width=0.06 blade_level=1 unevenness=0.15 chop=0.4 whine_hz=7600 whine_track=0.5 whine_level=0.16 noise_level=0.6 noise_hz=550 noise_width=0.9 rumble=0.5 hiss=0.2 speed=0.75"},
    {"Industrial Hydraulic Press", "Machines", Machine,
     "gain=-10.0 inertia=0.4 wobble=0.15 shaft_low=24 shaft_high=30 blades=9 blade_width=0.09 blade_level=0.65 unevenness=0.3 chop=0.4 whine_hz=1450 whine_track=0.5 whine_level=0.25 whine_harmonics=0.6 noise_level=0.5 noise_hz=1800 noise_width=0.35 rumble=0.6 hiss=0.3 surge=0.5"},
    {"Pneumatic Air Brake Release", "Machines", Machine,
     "gain=-6.4 power=1 inertia=0.02 decay=0.55 blade_level=0 chop=0 whine_level=0.03 whine_hz=2600 noise_level=1.2 noise_hz=3200 noise_width=0.7 rumble=0.25 hiss=0.9 surge=0.15"},
    {"Clockwork Ratchet Mechanism", "Mechanical", Friction,
     "gain=18.4 motion=0.5 pressure=0.7 unsteady=0.15 stick=1 slip_low=6 slip_high=16 slip_jitter=0.05 slip_sharpness=1 grit=0.05 scrape_level=0.05 shape=1 size=0.05 thickness=0.06 sound_speed=5000 damping=0.02 damping_tilt=0.3 support=60 irregularity=0.08 brightness=1"},
    {"Ion / Plasma Thruster", "Machines", Machine,
     "gain=-10.6 inertia=0.5 wobble=0.1 shaft_low=60 shaft_high=110 blades=1 blade_width=0.3 blade_level=0.6 chop=0.3 whine_hz=420 whine_track=0.4 whine_level=0.6 whine_harmonics=0.4 fm=2.6 noise_level=0.4 noise_hz=2600 noise_width=0.6 rumble=0.4 hiss=0.3 arc=0.35 surge=0.35"},

    // 22-33: destruction
    {"Fissile Shale / Slate Clink", "Destruction", Impact,
     "gain=3.6 shape=1 size=0.28 thickness=0.045 sound_speed=4300 damping=0.007 damping_tilt=0.15 brightness=4 support=14 irregularity=0.08 hardness=0.9 click=0.4 crack=0.25 crack_time=0.015 crack_density=2500 crack_hz=4500 shards=14 shard_hz=3600 shard_range=2 shard_ring=0.06 shard_bounce=0.45 shard_time=0.45 shard_level=0.5 thump=0.15 dust=0.12 dust_hz=3500"},
    {"Granite Boulder Impact", "Destruction", Impact,
     "gain=1.2 shape=2 size=1.3 thickness=0.4 sound_speed=3800 damping=0.035 damping_tilt=0.35 support=30 irregularity=0.14 brightness=1.5 hardness=0.72 click=0.45 crack=0.35 crack_time=0.03 crack_density=1200 crack_hz=1700 shards=35 shard_hz=1500 shard_range=3 shard_ring=0.018 shard_bounce=0.4 shard_time=0.9 shard_level=0.55 thump=1 thump_hz=52 thump_time=0.2 dust=0.5 dust_time=0.6 dust_hz=1100"},
    {"Crystal / Quartz Shatter", "Destruction", Impact,
     "gain=-1.6 shape=1 size=0.22 thickness=0.025 sound_speed=5600 damping=0.0016 damping_tilt=0.1 support=10 irregularity=0.05 hardness=0.95 click=0.35 crack=0.7 crack_time=0.03 crack_density=6000 crack_hz=7000 shards=130 shard_hz=5200 shard_range=2.2 shard_ring=0.2 shard_bounce=0.5 shard_time=1 shard_level=0.8 thump=0.05 dust=0.12 dust_hz=7500 dust_time=0.3 body_level=0.6"},
    {"Wood Crack & Splinter", "Destruction", Impact,
     "gain=4.7 shape=0 size=0.9 thickness=0.07 sound_speed=3600 damping=0.035 damping_tilt=0.25 support=18 irregularity=0.09 hardness=0.6 click=0.3 crack=1.3 crack_time=0.24 crack_density=140 crack_hz=1700 shards=18 shard_hz=1500 shard_range=2 shard_ring=0.022 shard_bounce=0.4 shard_time=0.8 shard_level=0.45 thump=0.3 thump_hz=95 dust=0.15 dust_hz=2600"},
    {"Concrete Collapse & Rubble", "Destruction", Impact,
     "gain=-2.7 shape=2 size=3 thickness=0.25 sound_speed=3300 damping=0.07 damping_tilt=0.4 support=40 irregularity=0.18 hardness=0.55 click=0.3 body_level=0.8 crack=0.9 crack_time=0.5 crack_density=600 crack_hz=1200 shards=220 shard_hz=850 shard_range=4 shard_ring=0.014 shard_bounce=0.35 shard_time=3 shard_level=2 thump=0.4 thump_hz=38 thump_time=0.7 dust=1.4 dust_time=2.4 dust_hz=750 space=0.2 space_size=25 falls=11"},
    {"Sheet Steel Plate Clang", "Destruction", Impact,
     "gain=-0.9 shape=1 size=1.1 thickness=0.006 sound_speed=5200 damping=0.0009 damping_tilt=0.1 support=2 irregularity=0.03 brightness=6 modes=32 hardness=0.92 click=0.3 thump=0.12 dust=0"},
    {"Copper / Bronze Ore Chime", "Destruction", Impact,
     "gain=-5.5 shape=3 size=0.3 thickness=0.09 sound_speed=3700 damping=0.0006 damping_tilt=0.15 support=0.5 irregularity=0.015 hardness=0.75 click=0.15 thump=0.05 dust=0"},
    {"Ceramic / Brick Smash", "Destruction", Impact,
     "gain=6.1 shape=2 size=0.24 thickness=0.3 sound_speed=3000 damping=0.02 damping_tilt=0.2 support=25 irregularity=0.12 hardness=0.85 click=0.45 crack=0.8 crack_time=0.035 crack_density=2200 crack_hz=2800 shards=55 shard_hz=2200 shard_range=2.6 shard_ring=0.03 shard_bounce=0.42 shard_time=0.8 shard_level=0.8 thump=0.4 thump_hz=85 dust=0.35 dust_time=0.45 dust_hz=2200"},
    {"Ice Sheet Crack & Fracture", "Destruction", Impact,
     "gain=-3.9 shape=0 size=5 thickness=0.03 sound_speed=3200 damping=0.006 damping_tilt=0.1 support=4 irregularity=0.02 brightness=4 modes=32 hardness=0.95 click=0.45 crack=0.8 crack_time=0.35 crack_density=320 crack_hz=3200 shards=20 shard_hz=3600 shard_range=2 shard_ring=0.05 shard_bounce=0.3 shard_time=0.8 shard_level=0.3 thump=0.6 thump_hz=60 thump_time=0.3 dust=0.05 space=0.3 space_size=45"},
    {"Wet Mud / Soil Splat", "Destruction", Impact,
     "gain=9.2 shape=2 size=0.35 thickness=0.4 sound_speed=300 damping=0.22 damping_tilt=0.6 support=70 irregularity=0.2 hardness=0.12 click=0.12 body_level=0.7 crack=0.25 crack_time=0.06 crack_density=350 crack_hz=700 shards=30 shard_hz=600 shard_range=2.4 shard_ring=0.012 shard_bounce=0.05 shard_time=0.5 shard_level=0.7 thump=1.1 thump_hz=75 thump_time=0.09 dust=0.7 dust_time=0.12 dust_hz=950 variation=0.9"},
    {"Heavy Iron Gate Creak", "Friction", Friction,
     "gain=-3.4 motion=0.35 pressure=0.8 unsteady=0.6 stroke=2.6 stick=0.92 slip_low=25 slip_high=190 slip_jitter=0.18 slip_sharpness=0.75 grit=0.2 grit_hz=2200 scrape_level=0.12 shape=0 size=2.2 thickness=0.03 sound_speed=5000 damping=0.004 damping_tilt=0.2 support=6 irregularity=0.05 brightness=2 modes=28 space=0.2 space_size=14"},
    {"Voxel Blast Explosion", "Explosions", Blast,
     "gain=-8.4 energy=0.85 shock_time=7 boom=1 boom_hz=46 boom_time=0.8 roar=0.9 roar_hz=750 roar_time=1 debris=140 debris_hz=1300 debris_ring=0.022 debris_delay=0.35 debris_time=2.2 debris_level=0.6 echoes=16 echo_time=1.6 echo_level=0.45"},

    // 34-41: ground
    {"Dry Quartz Sand Footstep", "Ground", Surface,
     "gain=2.5 pace=108 step_time=0.33 heel=0.45 scuff=0.35 grain_rate=9000 grain_hz=5200 grain_spread=1.6 grain_ring=0.6 grain_level=0.9 hiss_level=0.6 hiss_hz=5600 thud_level=0.35 thud_hz=70 thud_ring=0.05"},
    {"Wet Swash Sand Squelch", "Ground", Surface,
     "gain=3.9 pace=100 step_time=0.38 heel=0.6 scuff=0.15 grain_rate=3500 grain_hz=1900 grain_spread=1.6 grain_ring=1.2 grain_level=0.55 hiss_level=0.35 hiss_hz=1700 thud_level=0.7 thud_hz=78 thud_ring=0.06 wet=0.8"},
    {"Singing Sand Dune Boom", "Ground", Surface,
     "gain=-5.1 pace=0 flow=0.7 flow_surge=0.5 grain_rate=8000 grain_hz=2600 grain_spread=1.8 grain_ring=0.7 grain_level=0.35 hiss_level=0.35 hiss_hz=2400 thud_level=0 squeak=1.3 squeak_hz=98 squeak_roughness=0.3"},
    {"Coarse Shell / Coral Gravel", "Ground", Surface,
     "gain=0.2 pace=104 step_time=0.35 heel=0.6 scuff=0.3 grain_rate=700 grain_hz=3600 grain_spread=1.8 grain_ring=8 grain_level=0.9 chunk_rate=70 chunk_hz=1900 chunk_ring=18 chunk_level=0.7 hiss_level=0.12 thud_level=0.4 thud_hz=80"},
    {"Rock Scree / Talus Avalanche", "Ground", Surface,
     "gain=-15.9 pace=0 flow=0.85 flow_surge=0.7 grain_rate=900 grain_hz=1700 grain_spread=2.4 grain_ring=5 grain_level=0.9 chunk_rate=60 chunk_hz=420 chunk_ring=30 chunk_level=1.3 hiss_level=0.35 hiss_hz=1200 thud_level=0 bass=5 space=0.2 space_size=35"},
    {"Powder Snow Footstep Squeak", "Ground", Surface,
     "gain=4.6 pace=96 step_time=0.42 heel=0.55 scuff=0.1 grain_rate=5000 grain_hz=3000 grain_spread=1.4 grain_ring=0.8 grain_level=0.7 hiss_level=0.5 hiss_hz=2300 thud_level=0.35 thud_hz=65 squeak=0.45 squeak_hz=1950 squeak_roughness=0.75"},
    {"Dry Forest Leaves Crackle", "Ground", Surface,
     "gain=-3.5 pace=100 step_time=0.39 heel=0.4 scuff=0.6 grain_rate=1100 grain_hz=4600 grain_spread=1.9 grain_ring=1.6 grain_level=1.1 chunk_rate=9 chunk_hz=1400 chunk_ring=10 chunk_level=0.9 hiss_level=0.35 hiss_hz=6500 thud_level=0.3 thud_hz=72"},
    {"Rock-on-Rock Grind Scrape", "Friction", Friction,
     "gain=-4.4 motion=0.5 pressure=0.8 unsteady=0.7 stick=0.25 slip_low=18 slip_high=70 slip_jitter=0.6 slip_sharpness=0.7 grit=1.2 grit_rate=1400 grit_hz=1500 scrape_level=0.5 shape=2 size=0.7 thickness=0.4 sound_speed=3800 damping=0.04 damping_tilt=0.3 support=40 irregularity=0.15 bass=3"},

    // 42-51: nature
    {"Ocean Surf & Breaking Waves", "Water", Water,
     "gain=-24.5 amount=0.7 wash_level=0.12 wash_hz=2200 wave_level=1.2 wave_period=8 wave_irregularity=0.7 wave_plunge=0.55 backwash=0.5"},
    {"Minnaert Babbling Brook", "Water", Water,
     "gain=-4.0 amount=0.6 unrest=0.5 bubble_rate=420 bubble_small=0.5 bubble_large=4.5 bubble_rise=0.45 bubble_level=1 wash_level=0.12 wash_hz=2600 plunge_level=0.08 plunge_hz=260"},
    {"Rain on Stone & Foliage", "Water", Water,
     "gain=-4.9 amount=0.6 unrest=0.4 drop_rate=2200 drop_hz=4300 drop_ring=0.9 drop_level=1 drop_plink=0.06 bubble_small=0.8 bubble_large=2.5 wash_level=0.45 wash_hz=5200 plunge_level=0.05"},
    {"Rain on Metal Tin Roof", "Water", Water,
     "gain=-10.8 amount=0.6 unrest=0.4 drop_rate=900 drop_hz=3600 drop_ring=1 drop_level=0.9 panel_level=0.6 panel_size=0.8 panel_damping=0.02 panel_stiffness=0.0025 wash_level=0.25 wash_hz=3800"},
    {"Canyon Aeolian Wind", "Wind", Wind,
     "gain=-23.0 wind_speed=0.62 gustiness=0.7 gust_rate=0.13 air_level=0.5 air_hz=300 low_level=0.7 howl_level=1.1 howl_hz=310 howl_focus=20 howl_glide=0.6 whistle_level=0.05 space=0.35 space_size=70"},
    {"Forest Canopy Wind Rustle", "Wind", Wind,
     "gain=-15.7 wind_speed=0.55 gustiness=0.65 gust_rate=0.16 air_level=0.35 air_hz=420 low_level=0.3 howl_level=0.05 leaf_level=1.1 leaf_hz=4300 leaf_density=4500 leaf_crispness=0.35 creaks=0.25"},
    {"Crackling Campfire", "Fire", Fire,
     "gain=-5.5 heat=0.5 fire_size=0.7 roar_level=0.1 roar_hz=190 flutter=0.6 hiss_level=0.08 crackle_rate=24 crackle_hz=3000 crackle_cluster=0.65 pop_rate=1.2 pop_level=1.2 crackle_level=1.4"},
    {"Wildfire Crown Firestorm", "Fire", Fire,
     "gain=-31.0 heat=0.95 fire_size=22 fire_wind=0.8 roar_level=1.4 roar_hz=170 flutter=0.75 hiss_level=0.45 hiss_hz=3800 crackle_rate=130 crackle_hz=2300 crackle_spread=2.6 crackle_cluster=0.5 crackle_level=0.7 pop_rate=5 pop_hz=300 pop_level=0.8 bass=4"},
    {"Close Lightning & Thunder", "Explosions", Blast,
     "gain=-9.1 energy=1 shock=1.2 shock_time=5 boom=0.5 boom_hz=38 boom_time=3.5 roar=0.35 roar_hz=260 roar_time=4 channel=5 channel_near=0.15 tortuosity=0.75 strokes=3 echoes=30 echo_time=5 echo_level=0.6 ground_delay=0"},
    {"Plunging Waterfall Cascade", "Water", Water,
     "gain=-13.7 amount=0.8 unrest=0.25 bubble_rate=700 bubble_small=1.5 bubble_large=22 bubble_level=0.5 wash_level=0.7 wash_hz=2100 plunge_level=0.9 plunge_hz=170 drop_rate=800 drop_level=0.25"},

    // 52-59: creatures and signals
    {"Songbird Syrinx Chirp", "Creatures", Creature,
     "gain=-6.0 pitch=3300 pitch_start=-0.35 pitch_middle=0.35 pitch_end=-0.15 pitch_spread=0.35 syllable=0.09 syllable_gap=0.05 syllables=6 phrase_gap=1.8 timing=0.5 harmonics=0.08 trill_rate=32 trill_pitch=0.06 roughness=0.03 breath=0.02 formant_mix=0 space=0.3 space_size=30"},
    {"Cicada / Cricket Chorus", "Creatures", Creature,
     "gain=-6.0 pitch=4700 pitch_start=0 pitch_middle=0 pitch_end=0 pitch_spread=0 syllable=0.55 syllable_gap=0.35 syllables=4 phrase_gap=0.6 timing=0.35 animals=9 harmonics=0.2 trill_rate=55 trill_pitch=0.01 trill_level=0.95 roughness=0.1 breath=0.12 formant_1=4700 formant_2=7600 formant_mix=0.4 mouth_open=0 space=0.2 space_size=30"},
    {"Frog Buccal Croak", "Creatures", Creature,
     "gain=-1.3 pitch=135 pitch_start=-0.15 pitch_middle=0.15 pitch_end=0.05 pitch_spread=0.08 syllable=0.24 syllable_gap=0.14 syllables=3 phrase_gap=1.6 timing=0.5 harmonics=0.93 trill_rate=42 trill_level=0.5 trill_pitch=0.02 roughness=0.3 breath=0.05 formant_1=720 formant_2=1700 formant_focus=6 formant_mix=0.9 mouth_open=0.35 space=0.2 space_size=20"},
    {"Deep Whale Harmonic Song", "Creatures", Creature,
     "gain=-7.7 pitch=190 pitch_start=-0.5 pitch_middle=0.6 pitch_end=-0.3 pitch_spread=0.8 syllable=2.6 syllable_gap=0.6 syllables=4 phrase_gap=2.5 timing=0.4 harmonics=0.55 trill_rate=5.5 trill_pitch=0.02 roughness=0.12 breath=0.04 formant_1=420 formant_2=1100 formant_focus=3 formant_mix=0.6 mouth_open=0.7 space=0.8 space_size=80 high_cut=5000"},
    {"Brass Ship Foghorn", "Signals", Signal,
     "gain=-10.2 pitch_low=98 pitch_high=98 partner=0.7 partner_ratio=1.26 brass=0.85 flutter=0.3 horn_hz=420 horn_amount=0.45 breath=0.06 on_time=3.5 off_time=2.5 attack=0.35 release=0.6 space=0.6 space_size=80"},
    {"Fire-Truck Dual-Tone Siren", "Signals", Signal,
     "gain=-9.4 pitch_low=620 pitch_high=1500 sweep_time=3.6 sweep_shape=0 brass=0.65 flutter=0.03 horn_hz=1400 horn_amount=0.65 breath=0 space=0.35 space_size=30"},
    {"Geiger Counter & RF Static", "Signals", Signal,
     "gain=0.3 tone_level=0 click_rate=22 click_hz=2700 click_level=1.2 static_level=0.035 space=0.08 space_size=2"},
    {"Seismic / Heartbeat Sub-Pulse", "Signals", Signal,
     "gain=-5.9 tone_level=0 beat_rate=64 beat_hz=46 beat_ring=0.14 beat_second=0.7 beat_level=1.4 space=0"},

    // 60+: new in this library
    {"Economy Inline-4", "Engines", Engine,
     "gain=4.0 cylinders=4 banks=0 idle_rpm=800 redline_rpm=6500 roughness=0.2 lope=0.05 header_length=0.4 pipe_length=3 pipe_diameter=45 muffler=0.65 muffler_length=0.6 rasp=0.15 turbulence=0.25 pops=0 mechanical_level=0.6 intake_level=0.45 bass=3 treble=-8"},
    {"Superbike Inline-4", "Engines", Engine,
     "gain=-4.6 cylinders=4 banks=0 idle_rpm=1200 redline_rpm=14500 inertia=0.06 roughness=0.2 lope=0.05 header_length=0.4 pipe_length=1.1 pipe_diameter=50 muffler=0.15 muffler_length=0.35 rasp=0.75 pulse_sharpness=0.75 pops=0.4 intake_level=0.8 intake_length=0.14 mechanical_level=0.4 block_hz=2600"},
    {"Small Outboard Motor", "Engines", Engine,
     "gain=-0.2 cylinders=2 two_stroke=1 banks=0 idle_rpm=750 redline_rpm=5200 roughness=0.5 lope=0.25 header_length=0.2 pipe_length=0.6 pipe_diameter=40 muffler=0.8 muffler_length=0.3 rasp=0.2 turbulence=0.6 pops=0 mechanical_level=0.7 high_cut=6500"},
    {"Farm Tractor", "Engines", Engine,
     "gain=-0.4 cylinders=3 banks=0 idle_rpm=550 redline_rpm=2300 inertia=0.8 roughness=0.45 lope=0.12 header_length=0.35 pipe_length=1.2 pipe_diameter=65 muffler=0.25 rasp=0.2 pops=0 knock=0.7 mechanical_level=0.8 block_hz=1100 bass=3 treble=-5"},
    {"Fighter Jet Afterburner", "Machines", Machine,
     "gain=-23.6 power=1 speed=1 inertia=1 shaft_low=60 shaft_high=160 blades=20 blade_width=0.1 blade_level=0.15 unevenness=0.5 chop=0 whine_level=0.08 whine_hz=6500 noise_level=1.4 noise_hz=300 noise_width=1 rumble=1.2 hiss=0.5 crackle=0.75 surge=0.25"},
    {"Quadcopter Drone", "Machines", Machine,
     "gain=-4.9 speed=0.6 inertia=0.08 wobble=0.35 shaft_low=60 shaft_high=170 blades=2 blade_width=0.08 blade_level=0.8 unevenness=0.25 chop=0.4 tail_level=0.55 tail_ratio=1.04 whine_hz=4200 whine_track=0.9 whine_level=0.18 noise_level=0.5 noise_hz=3200 noise_width=0.7 rumble=0 hiss=0.2 low_cut=90"},
    {"Server Room Fans", "Machines", Machine,
     "gain=-9.4 speed=0.7 inertia=2 wobble=0.03 shaft_low=20 shaft_high=60 blades=7 blade_width=0.2 blade_level=0.2 unevenness=0.2 chop=0.05 whine_level=0.05 whine_hz=1900 carrier_level=0.02 carrier_hz=9500 noise_level=0.8 noise_hz=700 noise_width=0.9 rumble=0.4 hiss=0.15 surge=0.05"},
    {"Glass Bottle Smash", "Destruction", Impact,
     "gain=0.9 shape=4 size=0.25 thickness=0.03 sound_speed=5400 damping=0.003 support=12 irregularity=0.06 hardness=0.9 click=0.4 body_level=0.5 crack=0.9 crack_time=0.018 crack_density=5000 crack_hz=5000 shards=70 shard_hz=4300 shard_range=2 shard_ring=0.1 shard_bounce=0.5 shard_time=0.7 shard_level=0.9 thump=0.12 dust=0.08 dust_hz=6500"},
    {"Window Pane Break", "Destruction", Impact,
     "gain=-0.5 shape=1 size=1.2 thickness=0.004 sound_speed=5400 damping=0.01 support=20 irregularity=0.05 hardness=0.85 click=0.35 body_level=0.6 brightness=3 crack=1 crack_time=0.05 crack_density=4000 crack_hz=4200 shards=170 shard_hz=3800 shard_range=2.6 shard_ring=0.12 shard_bounce=0.45 shard_time=1.4 shard_level=0.9 thump=0.25 thump_hz=90 dust=0.15 dust_hz=6000"},
    {"Stone Chip", "Destruction", Impact,
     "gain=9.5 shape=2 size=0.12 thickness=0.4 sound_speed=4000 damping=0.03 support=40 irregularity=0.15 hardness=0.9 click=0.6 crack=0.4 crack_time=0.01 crack_density=3000 crack_hz=3000 shards=9 shard_hz=2600 shard_range=2 shard_ring=0.018 shard_bounce=0.45 shard_time=0.35 shard_level=0.7 thump=0.1 dust=0.2 dust_time=0.15 dust_hz=2800"},
    {"Hollow Metal Barrel", "Destruction", Impact,
     "gain=-4.2 shape=4 size=0.9 thickness=0.004 sound_speed=5200 damping=0.006 damping_tilt=0.3 support=7 irregularity=0.05 brightness=2 hardness=0.75 click=0.3 thump=0.7 thump_hz=95 thump_time=0.25 dust=0"},
    {"Wooden Crate Hit", "Destruction", Impact,
     "gain=5.7 shape=1 size=0.6 thickness=0.03 sound_speed=3400 damping=0.045 damping_tilt=0.3 support=22 irregularity=0.1 hardness=0.5 click=0.3 crack=0.3 crack_time=0.05 crack_density=200 crack_hz=1500 shards=5 shard_hz=1200 shard_ring=0.02 thump=0.8 thump_hz=110 thump_time=0.1 dust=0.1"},
    {"Coin Drop", "Destruction", Impact,
     "gain=23.5 strength=0.5 shape=1 size=0.025 thickness=0.07 sound_speed=3900 damping=0.0025 support=12 irregularity=0.03 hardness=0.95 click=0.3 repeats=8 repeat_gap=0.24 thump=0 dust=0"},
    {"Tree Fall", "Destruction", Impact,
     "gain=-2.8 shape=0 size=5 thickness=0.06 sound_speed=3500 damping=0.06 damping_tilt=0.4 support=30 irregularity=0.12 hardness=0.4 crack=1.5 crack_time=1.6 crack_density=60 crack_hz=1100 shards=90 shard_hz=2200 shard_range=3 shard_ring=0.012 shard_bounce=0.25 shard_time=1.8 shard_level=0.7 thump=0.8 thump_hz=42 thump_time=0.4 dust=0.9 dust_time=1.4 dust_hz=3000 falls=3"},
    {"Grenade", "Explosions", Blast,
     "gain=-0.3 energy=0.6 shock=1.3 shock_time=2.5 boom=0.6 boom_hz=70 boom_time=0.35 roar=0.6 roar_hz=1200 roar_time=0.45 debris=60 debris_hz=2200 debris_delay=0.25 debris_time=1.2 debris_level=0.4 echoes=18 echo_time=1.4 echo_level=0.55"},
    {"Rifle Shot", "Explosions", Blast,
     "gain=3.3 energy=0.5 shock=1.6 shock_time=0.6 boom=0.3 boom_hz=110 boom_time=0.12 roar=0.5 roar_hz=2200 roar_time=0.12 ground_delay=4 debris=0 echoes=26 echo_time=1.8 echo_level=0.55"},
    {"Cannon", "Explosions", Blast,
     "gain=-6.2 energy=0.9 shock=1.1 shock_time=9 boom=1.3 boom_hz=40 boom_time=0.7 roar=0.7 roar_hz=600 roar_time=0.6 debris=0 echoes=20 echo_time=3 echo_level=0.5"},
    {"Distant Artillery", "Explosions", Blast,
     "gain=-9.7 energy=0.9 shock=0.5 shock_time=22 boom=1.4 boom_hz=30 boom_time=1.4 roar=0.5 roar_hz=300 roar_time=1.6 debris=0 echoes=30 echo_time=5 echo_level=0.8 distance=2500"},
    {"Distant Rolling Thunder", "Explosions", Blast,
     "gain=1.7 energy=0.8 shock=0.9 shock_time=16 boom=0.25 boom_hz=32 boom_time=2.5 roar=0.12 roar_hz=220 roar_time=3 channel=6 channel_near=3 tortuosity=0.7 strokes=2 echoes=40 echo_time=7 echo_level=0.9 distance=2000 ground_delay=0"},
    {"Concrete Footsteps", "Ground", Surface,
     "gain=-0.2 pace=112 step_time=0.22 heel=0.85 scuff=0.12 grain_rate=1200 grain_hz=3400 grain_spread=1.4 grain_ring=0.7 grain_level=0.35 chunk_rate=30 chunk_hz=1500 chunk_ring=5 chunk_level=0.35 hiss_level=0.12 hiss_hz=4500 thud_level=1.1 thud_hz=130 thud_ring=0.05 space=0.25 space_size=10"},
    {"Wooden Floor Footsteps", "Ground", Surface,
     "gain=-6.0 pace=106 step_time=0.26 heel=0.8 scuff=0.08 grain_rate=300 grain_hz=2300 grain_ring=1.5 grain_level=0.25 chunk_rate=22 chunk_hz=520 chunk_ring=22 chunk_level=0.7 hiss_level=0.05 thud_level=1.4 thud_hz=115 thud_ring=0.16 space=0.25 space_size=5"},
    {"Gravel Path Footsteps", "Ground", Surface,
     "gain=-0.5 pace=108 step_time=0.33 heel=0.6 scuff=0.35 grain_rate=1300 grain_hz=2700 grain_spread=1.8 grain_ring=2.6 grain_level=1 chunk_rate=90 chunk_hz=1300 chunk_ring=7 chunk_level=0.7 hiss_level=0.3 hiss_hz=3000 thud_level=0.5 thud_hz=80"},
    {"Grass Footsteps", "Ground", Surface,
     "gain=6.7 pace=104 step_time=0.38 heel=0.45 scuff=0.45 grain_rate=2600 grain_hz=3800 grain_spread=1.4 grain_ring=0.5 grain_level=0.4 hiss_level=0.7 hiss_hz=3600 thud_level=0.6 thud_hz=66 thud_ring=0.06"},
    {"Tire Skid", "Friction", Friction,
     "gain=-12.1 motion=0.8 pressure=0.8 unsteady=0.35 stick=0.75 slip_low=420 slip_high=920 slip_jitter=0.35 slip_sharpness=0.35 grit=0.25 grit_rate=6000 grit_hz=2000 scrape_level=0.6 shape=2 size=0.5 thickness=0.3 sound_speed=900 damping=0.09 support=40 irregularity=0.1 brightness=2"},
    {"Wooden Door Creak", "Friction", Friction,
     "gain=0.8 motion=0.3 pressure=0.7 unsteady=0.65 stroke=1.8 stick=0.95 slip_low=16 slip_high=150 slip_jitter=0.22 slip_sharpness=0.85 grit=0.05 scrape_level=0.04 shape=1 size=1.6 thickness=0.025 sound_speed=3500 damping=0.03 damping_tilt=0.2 support=14 irregularity=0.08 brightness=2 space=0.25 space_size=6"},
    {"Metal Scrape", "Friction", Friction,
     "gain=-10.5 motion=0.6 pressure=0.7 unsteady=0.6 stick=0.45 slip_low=300 slip_high=1400 slip_jitter=0.5 slip_sharpness=0.6 grit=0.7 grit_rate=2500 grit_hz=4200 scrape_level=0.4 shape=1 size=0.9 thickness=0.008 sound_speed=5200 damping=0.006 support=14 irregularity=0.05 brightness=3"},
    {"Slow Dripping Cave", "Water", Water,
     "gain=11.1 amount=0.5 unrest=0.8 drop_rate=2.4 drop_hz=2600 drop_ring=2 drop_level=0.4 drop_plink=1 bubble_small=1.6 bubble_large=5 bubble_rise=0.7 bubble_level=1.6 wash_level=0.01 space=0.9 space_size=60"},
    {"Heavy Downpour", "Water", Water,
     "gain=-11.7 amount=0.95 unrest=0.45 drop_rate=5000 drop_hz=3300 drop_ring=0.8 drop_plink=0.1 bubble_small=0.8 bubble_large=3 wash_level=1 wash_hz=3000 plunge_level=0.25 plunge_hz=320"},
    {"Blizzard", "Wind", Wind,
     "gain=-30.7 wind_speed=0.92 gustiness=0.6 gust_rate=0.3 air_level=1 air_hz=520 low_level=0.9 howl_level=0.7 howl_hz=520 howl_focus=11 howl_glide=0.7 whistle_level=0.12 whistle_hz=2100"},
    {"Flag in Strong Wind", "Wind", Wind,
     "gain=-16.8 wind_speed=0.7 gustiness=0.55 gust_rate=0.4 air_level=0.35 low_level=0.3 howl_level=0 flap_level=1.4 flap_hz=7"},
    {"Torch Flame", "Fire", Fire,
     "gain=-15.7 heat=0.55 fire_size=0.12 fire_wind=0.55 roar_level=0.6 roar_hz=420 flutter=0.95 hiss_level=0.12 crackle_rate=4 crackle_hz=3600 crackle_level=0.5 pop_rate=0.1"},
    {"Large Beast Growl", "Creatures", Creature,
     "gain=-11.7 effort=0.8 pitch=58 pitch_start=-0.3 pitch_middle=0.35 pitch_end=-0.5 pitch_spread=0.25 syllable=1.7 syllable_gap=0.7 syllables=1 phrase_gap=1.4 harmonics=0.94 trill_rate=23 trill_pitch=0.04 trill_level=0.45 roughness=0.85 breath=0.4 formant_1=330 formant_2=980 formant_focus=3 formant_mix=0.9 mouth_open=0.7 bass=4 space=0.25 space_size=18"},
    {"Owl Hoot", "Creatures", Creature,
     "gain=-6.0 pitch=360 pitch_start=-0.08 pitch_middle=0.06 pitch_end=-0.1 pitch_spread=0.04 syllable=0.32 syllable_gap=0.22 syllables=4 phrase_gap=5 timing=0.45 harmonics=0.12 trill_rate=8 trill_pitch=0.01 roughness=0.04 breath=0.06 formant_mix=0.1 space=0.5 space_size=50"},
    {"Single Cricket", "Creatures", Creature,
     "gain=4.1 pitch=4400 pitch_start=0.01 pitch_middle=0 pitch_end=-0.02 pitch_spread=0 syllable=0.11 syllable_gap=0.32 syllables=12 phrase_gap=0.5 timing=0.08 animals=1 harmonics=0.12 trill_rate=30 trill_pitch=0 trill_level=1 roughness=0.02 breath=0.02 formant_mix=0"},
    {"Air Raid Siren", "Signals", Signal,
     "gain=-10.1 pitch_low=190 pitch_high=460 sweep_time=9 sweep_shape=1 partner=0.6 partner_ratio=1.2 brass=0.8 flutter=0.12 horn_hz=700 horn_amount=0.5 breath=0.08 distance=300 space=0.6 space_size=80"},
    {"Reversing Beeper", "Signals", Signal,
     "gain=-8.4 pitch_low=1250 pitch_high=1250 brass=0.45 flutter=0 horn_hz=1500 horn_amount=0.6 breath=0 on_time=0.5 off_time=0.5 attack=0.004 release=0.02"},

    // 96-99: footsteps through damaged buildings and their surroundings
    {"Broken Glass Footsteps", "Ground", Surface,
     "gain=-0.8 pace=94 step_time=0.35 heel=0.65 scuff=0.38 grain_rate=1450 grain_hz=6100 grain_spread=1.6 grain_ring=4 grain_level=0.7 chunk_rate=95 chunk_hz=3800 chunk_ring=38 chunk_level=0.85 hiss_level=0.12 hiss_hz=6600 thud_level=0.7 thud_hz=115 thud_ring=0.055"},
    {"Metal Catwalk Footsteps", "Ground", Surface,
     "gain=-9.7 pace=112 step_time=0.21 heel=0.95 scuff=0.1 grain_rate=450 grain_hz=4200 grain_ring=2 grain_level=0.3 chunk_rate=44 chunk_hz=980 chunk_ring=96 chunk_level=0.85 hiss_level=0.08 thud_level=1.5 thud_hz=185 thud_ring=0.31 space=0.32 space_size=14"},
    {"Deep Mud Footsteps", "Ground", Surface,
     "gain=3.7 pace=78 step_time=0.56 heel=0.35 scuff=0.58 grain_rate=850 grain_hz=620 grain_ring=0.6 grain_level=0.3 chunk_rate=28 chunk_hz=210 chunk_ring=8 chunk_level=0.4 hiss_level=0.25 hiss_hz=1200 thud_level=0.85 thud_hz=62 thud_ring=0.07 wet=1.6"},
    {"Carpet Footsteps", "Ground", Surface,
     "gain=2.7 pace=100 step_time=0.32 heel=0.48 scuff=0.32 grain_rate=3200 grain_hz=1800 grain_ring=0.35 grain_level=0.14 chunk_level=0 hiss_level=0.38 hiss_hz=2100 thud_level=0.9 thud_hz=86 thud_ring=0.075 high_cut=3600"},
};
static_assert(std::size(kPresets) >= 60U);

} // namespace

std::span<const ProceduralPresetInfo> procedural_presets() noexcept { return kPresets; }

std::size_t find_procedural_preset(std::string_view name) noexcept {
    for (std::size_t i = 0; i < std::size(kPresets); ++i) if (kPresets[i].name == name) return i;
    return kProceduralNotFound;
}

ProceduralPatch procedural_preset_patch(std::size_t index) {
    const ProceduralPresetInfo& preset = kPresets[index < std::size(kPresets) ? index : 0U];
    ProceduralPatch patch = ProceduralPatch::make_default(preset.model);
    patch.name = preset.name;
    (void)patch.apply(preset.settings); // checked for every preset by dve_procedural_sound_tests
    return patch;
}

std::optional<ProceduralPatch> procedural_preset_patch(std::string_view name) {
    const std::size_t index = find_procedural_preset(name);
    if (index == kProceduralNotFound) return std::nullopt;
    return procedural_preset_patch(index);
}

} // namespace dve::audio
