-- Doors that hang on the roof open and close by themselves: nobody could reach up and pull such a door shut. The player
-- gets in and out the game's own way, only the door is ours: it opens as soon as they mean to get in or out, stays open
-- while they do, and closes when they are done. It opens while they walk up to it: only opened when they stood at it, the
-- Terzo Millennio's stopped at 43% until they sat (29 Dec). The door is led all the way, angle by angle: with somebody in the car
-- the game's own "shut" lets go of it at three quarters, and without anybody it slams.
-- The game has its own hour for shutting: when the player reaches for a door that is not there any more. It pulls ours down
-- then, whatever it is told, and led up again at once the door went up and down twice. So from there on the game has it.
-- If something is in its way it goes up again and tries once more a little later, as an electric door does. It is only put
-- into the lock when it is down: forced shut with somebody under it, the door threw the whole car into the air (28 Dec).
-- The windows of such a door stay up while the player is in the car. The game winds them along the way of its own car,
-- in the door's own directions: on a door whose hinge lies flat they would slide out sideways.
-- doors_data.luau is written when the package is made: false, or { left, right }, the numbers of the two doors. With { hand } the
-- game's own way is used, in which the player pushes the door up: only the windows are ours.
local Core=require("@/core")
local call=Core.call
local M={}
M.rise=.6     -- seconds from shut to open
M.fall=1.0    -- and back
M.near=3.5    -- metres from the middle of the car at which it opens for somebody who is on their way to it
M.still=.35   -- so long after getting in the door starts to close
M.clear=1.5   -- metres from the middle of the car at which it closes behind somebody who got out
M.wait=2      -- and after this many seconds in any case
M.stuck=.12   -- so far behind where it is led, something holds it
M.again=1.5   -- seconds until the next try
M.tries=4     -- then it is left to the game
M.pulled=.8   -- open all the way and yet below this: the game is shutting it
M.yield=1.2   -- so long it is left to that
M.stay=6      -- seconds after which it closes again on somebody who began to get out and did not

local function plain(h) return (string.gsub(string.gsub(string.lower(tostring(h)),"^0x",""),"^0+","")) end
local function alive(e) return e and vise.native.handle_valid(e) end
-- How far along its gentle way (see lead) a door is that stands at this angle.
local function along(is) return .5-math.sin(math.asin(1-2*math.clamp(is,0,1))/3) end

local function apart(a,b)
    local x,y=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",a,true) local u,v=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",b,true)
    return math.sqrt((x-u)^2+(y-v)^2)
end

-- A function for vise.on_tick, or nil for a car with ordinary doors.
function M.new(model,data)
    if not data then return nil end
    local want=plain(vise.mm3_64(model))
    local open={}  -- door number: { car, seconds, how }
    local seat={[-1]=data.left,[0]=data.right}
    local sits=nil -- { car, door } while the player sits by one of these doors
    local off=false
    local function ours(car) return alive(car) and plain(call("ENTITY::GET_ENTITY_MODEL","h->u64",car))==want end
    local function whole(car,d) return not call("VEHICLE::_IS_VEHICLE_DOOR_BROKEN","h,i32->b",car,d) end
    local function raise(car,d,how)
        local now=open[d]
        if now and now.car==car then
            if now.yield and now.how==how then return end
            if now.how~=how or now.goal==0 then now.how,now.t,now.goal,now.sat,now.gone,now.yield,now.done=how,0,1,nil,nil,nil,nil end
            return
        end
        if whole(car,d) then open[d]={car=car,t=0,how=how,at=along(call("VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO","h,i32->f32",car,d)),goal=1} end
    end
    local function lower(d) local now=open[d] if now.goal==1 and (now.rest or 0)<=0 then now.goal,now.held,now.low=0,0,2 end end
    -- One step of the way. It starts and ends gently.
    local function lead(d,now,dt)
        if not whole(now.car,d) then open[d]=nil return end
        local is=call("VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO","h,i32->f32",now.car,d)
        if now.goal==1 and now.at==1 and (now.top or 0)>.9 and is<M.pulled then now.goal,now.held,now.low,now.yield=0,0,2,M.yield end
        now.top=if now.goal==1 and now.at==1 then math.max(now.top or 0,is) else 0
        if (now.yield or 0)>0 then
            now.yield=math.max(0,now.yield-dt)
            if is<.05 then
                if not now.done then now.done=true call("VEHICLE::SET_VEHICLE_DOOR_SHUT","h,i32,b->",now.car,d,true) end
                now.yield=M.yield -- until nobody is getting in any more, or it would open once again
                return true
            end
            now.at=along(is)
            return
        end
        if now.goal==1 then now.at=math.min(1,now.at+dt/M.rise) else now.at=math.max(0,now.at-dt/M.fall) end
        now.rest=math.max(0,(now.rest or 0)-dt)
        local want=now.at*now.at*(3-2*now.at)
        if now.goal==0 then
            if is<now.low-.01 then now.low,now.held=is,0 else now.held+=dt end -- behind, but still on its way: it is only heavy
            if now.held>.25 and is-want>M.stuck then
                now.tries=(now.tries or 0)+1
                if now.tries>=M.tries then open[d]=nil return end
                now.goal,now.rest,want=1,M.again,math.clamp(is,0,1)
                now.at=along(is) -- from where it really is
            elseif now.at==0 and is<.05 then
                open[d]=nil
                call("VEHICLE::SET_VEHICLE_DOOR_SHUT","h,i32,b->",now.car,d,true) -- into the lock
                return
            end
        end
        call("VEHICLE::SET_VEHICLE_DOOR_CONTROL","h,i32,i32,f32->",now.car,d,5,want)
    end
    local function windows(car)
        call("PAD::DISABLE_CONTROL_ACTION","i32,u32,b->",0,vise.joaat("INPUT_VEH_ROOF"),true)
        for w=0,2 do call("VEHICLE::ROLL_UP_WINDOW","h,i32->",car,w) end -- as with the doors, 2 is the passenger's
    end
    local function step(dt)
        local ped=call("PLAYER::PLAYER_PED_ID","->h")
        if not alive(ped) then return end
        if data.hand then
            local is=call("PED::GET_VEHICLE_PED_IS_USING","h,b->h",ped,false)
            if ours(is) then windows(is) end
            return
        end
        local into=call("PED::GET_VEHICLE_PED_IS_ENTERING","h,b->h",ped,false)
        if not alive(into) then
            local soon=call("PED::GET_VEHICLE_PED_IS_ENTERING","h,b->h",ped,true) -- also while they are still walking there
            if ours(soon) and apart(ped,soon)<M.near then into=soon end
        end
        -- Once they are inside it is no longer raised. The game counts them as getting in for another 1.3 s, and led up again and again
        -- the door was still open when they sat: then they bent far out of the seat for a handle that hung over them (29 Dec).
        if ours(into) and not call("PED::IS_PED_IN_VEHICLE","h,h,b->b",ped,into,false) then
            local d=seat[call("PED::GET_SEAT_PED_IS_TRYING_TO_ENTER","h->i32",ped)]
            if d then raise(into,d,"in") end
        end
        local is=call("PED::GET_VEHICLE_PED_IS_USING","h,b->h",ped,false)
        if not (alive(is) and call("PED::IS_PED_IN_VEHICLE","h,h,b->b",ped,is,false)) then is=nil end
        if ours(is) then
            windows(is)
            if call("PED::IS_PED_SITTING_IN_VEHICLE","h,h->b",ped,is) then
                for s,d in pairs(seat) do if call("VEHICLE::GET_PED_IN_VEHICLE_SEAT","h,i32->h",is,s)==ped then sits={car=is,door=d} end end
            elseif sits and sits.car==is then raise(is,sits.door,"out") sits=nil end -- in the car but no longer sitting: getting out
        elseif not alive(is) then sits=nil end
        for d,now in pairs(open) do
            now.t+=dt
            if not alive(now.car) then open[d]=nil continue end
            if now.goal==0 then -- on its way down
            elseif now.how=="in" then
                if is==now.car then now.sat=(now.sat or 0)+dt if now.sat>=M.still then lower(d) end
                elseif into~=now.car and now.t>.6 then lower(d) end -- changed their mind
            elseif is~=now.car then
                now.gone=(now.gone or 0)+dt
                if now.gone>=M.wait or (now.gone>.5 and apart(ped,now.car)>M.clear) then lower(d) end
            elseif now.t>M.stay then lower(d) end -- stayed inside
            if lead(d,now,dt) and into~=now.car then open[d]=nil end
        end
    end
    return function(dt)
        if off or not vise.native.available() then return end
        local ok,why=pcall(step,dt)
        if not ok then off=true vise.log("["..model.."] doors are the game's again: "..tostring(why)) end
    end
end
return M
