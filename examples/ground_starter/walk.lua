-- Soil is a sloping triangle mesh. Sand is the destructible voxel scene beneath it.
local soil = assert(world.spawn_asset("Soil.dmesh",0,0.003,0,false,false))
world.ground_patch(1.15,0,0,24)
world.ground_patch(-1.15,0.08,0,24)
world.ground_blend(0.70,0,0,0,0.75)
world.ground_preset("rain")

local left = assert(world.ground_at(-0.55,0.1,0))
local right = assert(world.ground_at(0.55,0,0))
assert(left.id == soil and right.id ~= soil, "expected mesh and voxel ground")
assert(left.film > 0 and right.film > 0, "rain should reach both surfaces")
assert(world.ground_at(1.05,-0.1,0.45).puddle > 0, "no water in the sand basin")

local options = {seed=82, count=70, radius=2.24, spacing=0.25, slope=30, water=0}
local rocks = world.ground_scatter(options)
local repeatable = world.ground_scatter(options)
assert(#rocks == #repeatable and #rocks > 20)
local on_mesh, on_sand = 0, 0
for i,hit in ipairs(rocks) do
    local p = hit.position
    assert(p.x == repeatable[i].position.x and p.z == repeatable[i].position.z)
    for j=1,i-1 do
        local q = rocks[j].position
        assert((p.x-q.x)^2+(p.z-q.z)^2 >= 0.06249)
    end
    -- Leave an open diagonal path and keep the drainage test clear.
    if math.abs(p.x-0.47*p.z+0.2)>0.42 and (p.x-1.05)^2+(p.z-0.45)^2>0.46 then
        local id = assert(world.spawn_asset("Stone.dmesh",p.x,p.y,p.z,false,false))
        world.set_rotation(id,0,hit.yaw,0)
        if hit.id == soil then on_mesh=on_mesh+1 else on_sand=on_sand+1 end
    end
end
assert(on_mesh>0 and on_sand>0)
local elapsed,i=0,-4
local modes={"dry","rain","storm","snow","thaw","mix"}
local held={}
local mixed=true
world.on_tick(function(dt)
    for _,mode in ipairs(modes) do
        local down=world.is_action_pressed("ground_"..mode)
        if down and not held[mode] then
            if mode=="mix" then
                mixed=not mixed
                world.ground_blend(mixed and 0.70 or 0,0,0,0,0.75)
            else
                world.ground_preset(mode)
            end
        end
        held[mode]=down
    end
    elapsed=elapsed+dt
    while i<=4 and elapsed>=(i+4)*0.45 do
        local z=i*0.4
        local x=0.47*z-0.31+(i%2)*0.22
        local hit=world.ground_step(x,0.1,z,0.47,1,110,1.3,0.32,0.14)
        assert(hit and hit.traffic>0, "missing foot contact")
        i=i+1
    end
end)
