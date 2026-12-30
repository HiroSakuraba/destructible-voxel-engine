-- Soil is a sloping triangle mesh. Sand is the destructible voxel scene beneath it.
local soil = assert(world.spawn_asset("Soil.dmesh",0,0.003,0,false,false))
-- DVE Ground Studio begin
local groundStudioStrength=0.65
do
    local x,y,z,r = 0.0,0.0,0.0,2.3
    world.ground_area(x,y,z,r+0.05,0.6)
    world.ground_preset("rain")
    local lane=x-math.min(1.35,r*0.65)
    world.ground_blend(groundStudioStrength)
    world.ground_clear()
    local sites = world.ground_scatter{x=x,y=y,z=z,radius=r,probe=8,count=195,seed=82,spacing=0.21,slope=35,water=0.005}
    local placed=0
    for _,hit in ipairs(sites) do
        local p=hit.position
        local side=p.x-x-0.47*(p.z-z)
        if math.abs(side+0.20)>0.42 then
            placed=placed+1
            local rock = (placed*75) % 195 < 75
            local file = rock and "Stone.dmesh" or "Grass.dmesh"
            assert(world.ground_instance(file,p.x,p.y,p.z,hit.yaw,hit.scale))
        end
    end
end
-- DVE Ground Studio end
local elapsed,i=0,-4
local modes={"dry","rain","storm","snow","thaw","mix","timing"}
local held={}
local mixed=true
local gradual=true
world.on_save("ground_demo",function()
    return {elapsed=elapsed,step=i,mixed=mixed,gradual=gradual}
end)
world.on_load("ground_demo",function(saved)
    elapsed,i,mixed,gradual=saved.elapsed,saved.step,saved.mixed,saved.gradual
end)
world.on_tick(function(dt)
    for _,mode in ipairs(modes) do
        local down=world.is_action_pressed("ground_"..mode)
        if down and not held[mode] then
            if mode=="timing" then
                gradual=not gradual
                world.log(gradual and "Weather fades over six seconds" or "Instant weather preview")
            elseif mode=="mix" then
                mixed=not mixed
                world.ground_blend(mixed and groundStudioStrength or 0)
            elseif gradual then
                world.ground_transition(mode,6)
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
