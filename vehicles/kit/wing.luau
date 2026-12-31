-- A rear wing that rises at speed. The game itself tips it up under braking, as it does with
-- the wings of its Thrax, Emerus and Furia. It has no way of raising one, so the engine plugin
-- sets the height (adapter/engine/aero.hpp). All cars of the model share that height.
-- wing_data.luau is written when the package is made: false, or { turns, carries, stays, rest, up }, and
-- { back, behind } for a wing that also moves backwards. A McLaren W1's stands on brackets that swing back about a pin:
-- { swing, ahead, above, behind }, the angle and where the wing sits on the bracket, seen from the pin.
local Core=require("@/core")
local call=Core.call
local M={}
-- Up from this speed on, and down again below the other one, in m/s. The game lets go of the
-- brake position at about 70 km/h: only after that may the wing go down.
M.fast,M.slow=110/3.6,65/3.6
M.seconds=.7

local function hex(s) return (string.gsub(s,".",function(c) return string.format("%02x",string.byte(c)) end)) end
local function micro(v) return string.format("%08X",math.floor(v*1e6+.5)%4294967296) end
-- Model numbers come as text. One and the same may be written in two ways.
local function plain(h) return (string.gsub(string.gsub(string.lower(tostring(h)),"^0x",""),"^0+","")) end
local function alive(e) return e and vise.native.handle_valid(e) end

-- A function for vise.on_tick, or nil for a car whose wing does not move.
function M.new(model,data)
    if not data then return nil end
    local want=plain(vise.mm3_64(model))
    local car,id=nil,nil        -- the last of these cars the player sat in
    local now,goal,sent=0,0,nil -- how far up: 0 to 1
    local look,again=0,0
    local off=false
    local function send(part)
        local up,back,swing=(data.up or 0)*part,data.back and data.back*part,nil
        if data.swing then
            swing=data.swing*part
            local s,c=math.sin(swing),math.cos(swing)
            up,back=data.ahead*s+data.above*c-data.above,data.ahead-(data.ahead*c-data.above*s)
        end
        local order={car=id,turns=string.format("%08X",data.turns),carries=string.format("%08X",data.carries),stays=string.format("%08X",data.stays),rest=micro(data.rest),up=micro(up)}
        if back then order.back,order.behind=micro(back),micro(data.behind) end
        if swing then order.swing=micro(swing) end
        vise.events.emit("cadillac_engine:wing",order)
        sent,again=part,1
    end
    local function step(dt)
        look-=dt
        if look<=0 then
            look=.25
            local ped=call("PLAYER::PLAYER_PED_ID","->h")
            local is=ped and call("PED::GET_VEHICLE_PED_IS_USING","h,b->h",ped,false)
            if alive(is) and plain(call("ENTITY::GET_ENTITY_MODEL","h->u64",is))==want then
                if is~=car then
                    -- It may have been left up by another car of the model.
                    car,id,now,goal,sent=is,hex(is),0,0,nil
                end
            elseif car and now==0 and sent==0 then car=nil end -- left, and the wing is down
        end
        if not car then return end
        if not alive(car) then car=nil return end
        local v=call("ENTITY::GET_ENTITY_SPEED","h->f32",car)
        if v>=M.fast then goal=1 elseif v<=M.slow then goal=0 end
        now=if goal>now then math.min(goal,now+dt/M.seconds) else math.max(goal,now-dt/M.seconds)
        local part=now*now*(3-2*now)
        again-=dt
        -- Always while it is up, because the plugin follows the tilt. And once in a while when it is
        -- down: the game may have read the car's file again.
        if part>0 or part~=sent or again<=0 then send(part) end
    end
    return function(dt)
        if off or not vise.native.available() then return end
        local ok,why=pcall(step,dt)
        if not ok then off=true vise.log("["..model.."] wing stays down: "..tostring(why)) end
    end
end
return M
