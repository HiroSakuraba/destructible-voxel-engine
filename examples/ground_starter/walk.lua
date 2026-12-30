world.ground_patch(0,0,0,24)
world.ground_weather(1,0,10,0)
local checked=false
local elapsed=0
local i=-4
world.on_tick(function(dt)
    elapsed=elapsed+dt
    while i<=4 and elapsed>=(i+4)*0.45 do
        local z=i*0.4
        local x=-0.6+(i%2)*0.24
        local hit=world.ground_step(x,0,z,0,1,110,1.3,0.32,0.14)
        assert(hit and hit.traffic>0 and hit.kind==9)
        i=i+1
    end
    if not checked and elapsed>2 then
        checked=true
        local pool=world.ground_at(1.05,-0.1,0.45)
        assert(pool and pool.puddle>0)
    end
end)
