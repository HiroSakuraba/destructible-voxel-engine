# Scripts: display, sound, levels, voxel shapes, landscapes

What a game script can do besides moving objects. Everything is in the table `world`.

## Display

Sizes are in units of a picture 1080 units high, whatever the window. `x` and `y` move an element from its anchor:
`x` to the right and `y` **down**, except from a right anchor, where `x` goes left, and from a bottom anchor, where `y` goes up
(both inwards from the edge). From `center`, a negative `y` is above the middle. An element keeps
what a later call leaves out, so `world.hud_text("score", {text = "120"})` changes the text alone.

| Call | Options |
| --- | --- |
| `hud_text(id, {...})` | `text`, `size`, `font`, `weight` (bolder, -0.05 to 0.06), `spacing` |
| `hud_bar(id, {...})` | `width`, `height`, `value` 0..1, `back` (colour of the empty part) |
| `hud_panel(id, {...})` | `width`, `height` |
| all of them | `anchor`, `x`, `y`, `color`, `color2` (runs from `color` to it), `border`, `border_color`, `radius`, `shadow`, `shadow_color`, `opacity`, `layer` |
| `hud_remove(id)`, `hud_clear()` | |
| `hud_font(name, path)` | a TrueType font of the content; without one plain built-in letters are used |

Anchors: `top-left`, `top`, `top-right`, `left`, `center`, `right`, `bottom-left`, `bottom`, `bottom-right`. A colour is `"#rrggbb"`,
`"#rrggbbaa"` or `{r, g, b, a}`.

## Sound

`play_sound(name, {volume, pitch, strength, delay, bus, position = {x=, y=, z=}, dials = {...}})` plays a preset of the sound maker or
a sound file and gives back a number. `play_tone(hertz, {to, seconds, bell, volume, delay})` plays a note, sliding to `to`.
`set_sound(sound, {volume, position, dials})`, `strike_sound(sound)`, `stop_sound(sound, fade)`, `stop_sounds()`, `set_volume(bus, 0..1)`.
Buses: `music`, `voice`, `ambience`, `interface`, `effects`, and `all`.

## Levels and what stays between them

`load_level(scene, value)` leaves for another scene once the tick is over (a startup script may ask for the next level at once); its script finds the value in `level_data()` and the scene's
name in `level_name()`. A failed load leaves the running level alone. `store_data(name, value)` and `stored_data(name)` keep tables,
numbers, texts and booleans in the save folder. A save keeps the level's value and the script's globals, but not the display, the landscape or the voxel shapes: the startup script makes those again when a save is loaded, as it does for a level. `quit()` ends the game. `run_file(path)` runs another script once and gives back what
it returns.

## Voxel shapes

    world.make_voxels("slab", {size = {8, 2, 4}, voxel = 0.25,
        materials = {{color = "#ff0000", roughness = 0.2}, {color = "#ffffff", glow = 2}},
        fill = function(x, y, z) return x < 4 and 1 or 2 end})     -- 0 is air
    local id = world.spawn_voxels("slab", x, y, z)                 -- the place of its corner

Material options: `color`, `glow`, `glow_color`, `roughness`, `metallic`, `specular`, `clear_coat`, `clear_coat_roughness`,
`iridescence`, `iridescence_nm`, `density`, `name`, and for glass
and gems `transmission`, `ior`, `tint` and `depth` (the metres after which light has taken on the tint). A copy can be moved and turned and `damage_sphere` carves it. Nothing collides
with it unless the last argument is `{solid = true}` (it then stays where it is) or `{dynamic = true}`.
Copies that nothing has touched share one mesh on the graphics card, so many of them cost little memory.

## Landscapes

`set_land("plants/meadow.veg")` grows a landscape (`VEGETATION.md`) around the scene; `set_land()` takes it away. Each file grows once.

## Test runs

`--set name=number` gives scripts a number (`world.get_global`) before they run, `--shots folder` writes the pictures that
`world.take_picture(name)` takes, and `--frame-times file.csv` writes a line for every frame.

## Shattering

`world.shatter(id, x, y, z, radius, {pieces=, speed=, up=, life=, gravity=, jagged=, seed=, near_fade=})` breaks a voxel object like
`world.damage_sphere`, and what broke off flies away as long angular pieces in the same materials, tumbles, falls and is
gone after `life` seconds. The pieces hit nothing. Things without collision also break with a jagged edge (`jagged`,
radii further out). In C++: `GameWorld::shatter`.

The pieces shrink away as the camera nears them (`near_fade`, 5 m; 0 keeps them whole). `world.set_near_fade(id, meters)`
gives any voxel object the same: full size from `meters` away, gone nearer than a third of that. It is cosmetic and not
saved: set it again after a load (a startup script does).

## Turning things about their middle

`set_position` and `set_rotation` work from an object's origin, so a thing turned that way swings about its corner.
`world.set_middle(id, x, y, z [, rx, ry, rz])` places it by the middle of its shape instead, turning it there if angles
(degrees) are given: a rolling ball is one call a frame. `world.get_middle(id)` returns `{x=, y=, z=}`, or nil.

## Testing and recording without editing the game

`dve_player --script probe.lua` runs that file after the game's own scripts, in every level. It shares their globals and
can add its own listeners:

```lua
local frame = 0
world.on_tick(function(dt)
    frame = frame + 1
    if frame == 600 then world.take_picture("ten-seconds"); world.quit() end   -- pictures go to --shots <folder>
end)
```

`dve_player --record ride.mp4` records every frame with ffmpeg, which must be on the PATH. Each frame is one fixed step
(`--fixed-dt`, default 1/60 s), so the video plays at game speed however long the frames took; while recording, a
window may run slower than real time. Sound is not recorded.
