# Rigged models

A rigged model is a glTF file with a skeleton, moving parts and named clips, cooked into one `.dverig` file.
In the game its bones can be turned, slid and stretched one by one, clips can play on top of each other, and a
raycast says which bone it hit. This suits machines, doors, switches, turrets and simple characters.

```sh
dve_cook_rig machine.glb --output scenes/machine.dverig                       # everything
dve_cook_rig machine.glb --output scenes/machine.dverig --separate M_Screen   # and M_Screen as its own part
```

| Option | Meaning |
|---|---|
| `--separate NAME` | Make a part of its own from the material or node NAME, so a script can change or hide it cheaply (repeatable). Materials that glow get one without being named, except with `--whole` |
| `--whole` | Keep a skinned character in one mesh: one draw per material and one copy of its textures. Materials that glow stay in it too, unless `--separate` names them. Without it, triangles that follow a single bone become a part of that bone with its own draw and textures, which suits machines |
| `--list` | Also print the bones, clips and parts |
| `--no-textures`, `--no-tangents` | Leave these out |

Glow above 1 comes from the glTF extension `KHR_materials_emissive_strength`, as Blender writes it.

## In a scene or script

Name the file in a scene object, as for `.dmesh`: `"file": "machine.dverig"` with
`"extensions": {"version": 1, "geometry": "polygon"}`. Or spawn it: `world.spawn_asset("scenes/machine.dverig", x, y, z, false)`.
Several scene objects can use the same file only through `spawn_asset`; the scene format allows each file once.

| Lua | Does |
|---|---|
| `world.rig_turn(id, bone, degrees [, axis])` | Turns a bone from where its clips put it. The axis is the bone's own `"x"`, `"y"` (default) or `"z"` |
| `world.rig_slide(id, bone, distance [, axis])` | Moves a bone along its own axis, in the file's units (metres, unless the skeleton is scaled) |
| `world.rig_scale(id, bone, x, y, z)` | Stretches a bone and everything below it |
| `world.rig_reset(id [, bone])` | Takes these changes off one bone, or all |
| `world.rig_play(id, clip [, {loop, speed, fade, weight, time}])` | Plays a clip. Clips that move different bones run together; where they share a bone, the later one wins |
| `world.rig_spring(id, bone [, {stiffness, damping, gravity, inherit, flutter, limit}])` | The bone and all that hangs on it swing by themselves (hair, tails, cloth strips): they lag as the object moves, stir with its speed and never turn more than `limit` degrees from the clip. `false` stills them. Cosmetic, not saved |
| `world.rig_clip_ground(id, clip)` | Metres to raise the object so that the clip's lowest moment stands no lower than the rest pose: add it to the height while the clip plays, and feet that a walk or gallop dips stay on the ground. One figure per clip, so leaps stay leaps. Worked out on first asking (a moment for a detailed model) and again after bone offsets or shown parts change, so ask once and keep it |
| `world.rig_stop(id [, clip [, fade]])` | Stops one clip, or all. Returns how many |
| `world.rig_clip(id, clip)` | `{time, duration, finished}`, or nil when it is not playing. A clip that does not loop holds its last pose |
| `world.rig_bone(id, bone)` | `{position, x_axis, y_axis, z_axis}` in the world, as posed now |
| `world.rig_material(id, material, {base_color, emissive, text, text_color})` | Changes a material on this copy only. `text` draws digits like a seven-segment display across the material's texture square |
| `world.rig_show(id, part, visible)` | Shows or hides a part |
| `world.rig_info(id)` | `{bones, clips = {name = seconds}, parts}` |
| `world.raycast(...)` | The result has `bone` when it hit a rigged model |

Each call replaces the last change of its kind: `rig_turn(id, "Lid", 30)` twice is 30 degrees, not 60. `rig_material` keeps the fields it is
not given. Functions return nil and a message when a name is wrong. An object attached to a rigged model (a scene's `attachment`, or
`GameWorld::attach_object`) can use any bone name as its socket.

Bindings `mouse:x` and `mouse:y` give scripts the pointer's place in the window (-1 to 1, y up), to click on parts.

In C++: `GameWorld::spawn_rigged_asset`, `GameWorld::rig(id)` and `RigInstance` in `dve/rigged_model.hpp`. The skeleton and clips are also bound to
`GameWorld::animation()`; its pose (animation controllers, control rigs, ragdolls) is what the rig's own clips and changes start from.

## How it is drawn

Triangles whose corners all follow the same bone become a rigid part: moving it only changes its transform, so it costs nothing extra in either
renderer. Triangles shared between bones are a smooth skin, bent on the CPU when the pose changes and sent to the GPU again. So is a part that is
stretched unevenly. Keep smooth skins small, or few.

## Limits

- Physics, overlap and character collision use the rest pose. Raycasts and drawing use the current pose.
- At most four bones per vertex. No morph targets. Cubic keys become short straight steps.
- Every part carries the materials and textures it uses, so a big texture shared by many parts is stored more than once.
- Saves keep changes, running clips, materials and hidden parts, but need the same `.dverig`: after cooking it again with other bones, an old save is refused.
