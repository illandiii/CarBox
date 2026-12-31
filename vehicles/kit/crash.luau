-- A bumper that comes off at the first hard blow. The game only bends it loose: however hard the blow, one side stays on
-- until the next one, on its own cars too. So this feels the blow, and breaks the bumper on that side at its joint.
-- Giving the part full damage does the same, but not when many broken pieces lie about: then the game does nothing.
--
-- And a front wing that was torn open does not stay hanging in the air: it falls off. After a blow at 130 km/h the game
-- leaves it swung forward like an open door. The headlight on it tells: on a dented wing it moves up to 10 cm, on one that
-- hangs open 25 to 80. crash_data.luau is written when the package is made: false, or the places of the two headlights in
-- the whole car, { l = {x, y, z}, r = {x, y, z} }, for cars whose headlights hang on the wings.
-- The mirror on that side goes too: such a blow bends the door away under it, and it stayed in the air above its foot.
local Core=require("@/core")
local call=Core.call
local M={}
M.hard=18   -- m/s lost or gained along the car (65 km/h). Softer blows stay the game's own: bent, or hanging.
M.again=.25  -- seconds until it is looked whether the bumper really went; with many loose pieces about the game may refuse.
M.tries=12
M.open=.2    -- metres the headlight may move before its wing counts as torn open
M.window=.12 -- seconds in which that has to happen. The best brakes take off 1.5 m/s in this time.

local function plain(h) return (string.gsub(string.gsub(string.lower(tostring(h)),"^0x",""),"^0+","")) end
local function alive(e) return e and vise.native.handle_valid(e) end

function M.new(model,lamps)
    local want=plain(vise.mm3_64(model))
    local car,joints=nil,{}
    local past={}            -- {time, velocity, place}, the oldest first
    local now,look,rest=0,0,0
    local off=false
    local due={}             -- parts asked to go: {car, joint, seconds left, tries, name}
    local wings={}           -- {joint of the wing, joint of its headlight, place of that, side, times seen open, joint of the mirror}
    local function ask(joint,name,why)
        for _,d in ipairs(due) do if d[2]==joint and d[1]==car then return end end -- already asked for
        call("ENTITY::_BREAK_ENTITY_FRAGMENT_AT_BONE","h,i32,b->",car,joint,false)
        table.insert(due,{car,joint,M.again,1,name})
        if Core.debug then vise.log(string.format("[%s] %s off, %s",model,name,why)) end
    end
    local function hanging()
        for _,w in ipairs(wings) do
            local x,y,z=call("ENTITY::_GET_LAST_DRAWN_POSITION_OF_ENTITY_BONE","h,i32->v3",car,w[2]) -- in the car's own measures
            local far=math.sqrt((x-w[3][1])^2+(y-w[3][2])^2+(z-w[3][3])^2)
            -- Nothing drawn yet gives 0, 0, 0. Seen twice: not in the middle of the blow.
            local open=far>M.open and far<1.5 and (x~=0 or y~=0 or z~=0) and not call("ENTITY::_IS_FRAGMENT_BONE_BROKEN","h,i32->b",car,w[1])
            w[5]=if open then w[5]+1 else 0
            if w[5]==2 then
                ask(w[1],w[4].." wing",string.format("torn open by %.0f cm",far*100))
                if w[6] and w[6]>=0 and not call("ENTITY::_IS_FRAGMENT_BONE_BROKEN","h,i32->b",car,w[6]) then ask(w[6],w[4].." mirror","with its wing") end
            end
        end
    end
    local function step(dt)
        now+=dt
        for i=#due,1,-1 do
            local d=due[i]
            d[3]-=dt
            if d[3]<=0 then
                local gone=not alive(d[1]) or call("ENTITY::_IS_FRAGMENT_BONE_BROKEN","h,i32->b",d[1],d[2])
                if gone or d[4]>=M.tries then
                    if Core.debug then vise.log(string.format("[%s] %s %s after %d tries",model,d[5],if gone then "gone" else "still on",d[4])) end
                    table.remove(due,i)
                else
                    d[3],d[4]=M.again,d[4]+1
                    call("ENTITY::_BREAK_ENTITY_FRAGMENT_AT_BONE","h,i32,b->",d[1],d[2],false)
                end
            end
        end
        look-=dt
        if look<=0 then
            look=.25
            local ped=call("PLAYER::PLAYER_PED_ID","->h")
            local is=ped and call("PED::GET_VEHICLE_PED_IS_USING","h,b->h",ped,false)
            if not (alive(is) and plain(call("ENTITY::GET_ENTITY_MODEL","h->u64",is))==want) then car=nil return end
            if is~=car then
                car,past=is,{}
                local function find(name) return call("ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME","h,u32->i32",car,vise.joaat(name)) end
                for way,name in pairs({[1]="bumper_f",[-1]="bumper_r"}) do joints[way]=find(name) end
                wings={}
                for side,name in pairs(if lamps then {l="left",r="right"} else {}) do
                    local wing,lamp=find("wing_"..side.."f"),find("headlight_"..side)
                    if wing and wing>=0 and lamp and lamp>=0 then table.insert(wings,{wing,lamp,lamps[side],name,0,find("mirror_"..side)}) end
                end
            end
            hanging()
        end
        if not car then return end
        if not alive(car) then car=nil return end
        local vx,vy,vz=call("ENTITY::GET_ENTITY_VELOCITY","h->v3",car)
        local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",car,true)
        local last=past[#past]
        if last then
            -- Put somewhere else by a mission or a garage: not a blow.
            local far=math.sqrt((x-last[5])^2+(y-last[6])^2+(z-last[7])^2)
            if far>2+2*dt*math.max(math.sqrt(vx*vx+vy*vy+vz*vz),math.sqrt(last[2]^2+last[3]^2+last[4]^2)) then past={} end
        end
        table.insert(past,{now,vx,vy,vz,x,y,z})
        while #past>2 and now-past[2][1]>=M.window do table.remove(past,1) end
        rest-=dt
        local a=past[1]
        local dx,dy,dz=vx-a[2],vy-a[3],vz-a[4]
        if rest>0 or dx*dx+dy*dy+dz*dz<M.hard*M.hard then return end
        local fx,fy,fz=call("ENTITY::GET_ENTITY_FORWARD_VECTOR","h->v3",car)
        local along=dx*fx+dy*fy+dz*fz
        if math.abs(along)<M.hard or not call("ENTITY::HAS_ENTITY_COLLIDED_WITH_ANYTHING","h->b",car) then return end
        past,rest={},.5
        local way=if along<0 then 1 else -1
        local joint=joints[way]
        if not joint or joint<0 or call("ENTITY::_IS_FRAGMENT_BONE_BROKEN","h,i32->b",car,joint) then return end
        ask(joint,if way>0 then "front bumper" else "rear bumper",string.format("a blow of %.0f km/h",math.abs(along)*3.6))
    end
    return function(dt)
        if off or not vise.native.available() then return end
        local ok,why=pcall(step,dt)
        if not ok then off=true vise.log("["..model.."] bumpers and wings stay as the game has them: "..tostring(why)) end
    end
end
return M
