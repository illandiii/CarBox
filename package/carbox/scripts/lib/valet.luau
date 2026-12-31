-- Brings a car to the player: parks it at the side of a road nearby where nobody is looking,
-- or, where there is no such place, right in front of them.
--
-- There is one car of each model at most. Called again it is the same one that comes, repaired
-- and in the colour that was picked. If the player sits in it or stands next to it, it is
-- repaired on the spot. The game never lets go of a car that a mod has made (measured: every way
-- to delete it is refused, and it is still there after a while far away). So the cars that were
-- called before stay where they are, and the same few cars are used again and again.
--
-- Use: V.call(card, look, hooks), V.tick(ped, dt) on every tick. hooks.done(what, card) is called
-- once for every call: "near", "fixed", "noRoom" or "failed".
local Core=require("@/core")
local Pin=require("@/pin")
local call,say,log,finite=Core.call,Core.say,Core.log,Core.finite
local V={}
-- Metres. HERE: a car this close is repaired where it is.
local HERE,NEAREST,BEST,FARTHEST=25,9,24,90
local PAINT=0xFDB508CB -- PAINT1_COLOUR
local out={} -- by model: the car that is out there
local job=nil
local function exists(e) return e~=nil and vise.native.handle_valid(e) and call("ENTITY::DOES_ENTITY_EXIST","h->b",e) end
local function where(e) return call("ENTITY::GET_ENTITY_COORDS","h,b->v3",e,true) end
local function apart(a,b,c,x,y,z) return math.sqrt((a-x)^2+(b-y)^2+(c-z)^2) end
-- The distance to the first solid thing on a line. The second value says whether the game answered.
local function ray(x,y,z,tx,ty,tz,skip,cars)
    local id=call("SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE","v3,v3,i32,h,i32->i32",x,y,z,tx,ty,tz,if cars then 83 else 81,skip,4)
    local hit,at,normal,other=buffer.create(16),buffer.create(32),buffer.create(32),buffer.create(32)
    if call("SHAPETEST::GET_SHAPE_TEST_RESULT","i32,buf,buf,buf,buf,b->i32",id,hit,at,normal,other,false)~=2 then return nil,false end
    if buffer.readu8(hit,0)==0 then return nil,true end
    local a,b,c=buffer.readf32(at,0),buffer.readf32(at,4),buffer.readf32(at,8)
    if not (finite(a) and finite(b) and finite(c)) then return nil,false end
    return apart(a,b,c,x,y,z),true
end
local function ground(x,y,z)
    local o,normal=buffer.create(16),buffer.create(32)
    if not call("MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD","v3,buf,buf->b",x,y,z,o,normal) then return nil end
    local g=buffer.readf32(o,0)
    return if finite(g) then g else nil
end
local function size(hash)
    local lo,hi=buffer.create(32),buffer.create(32)
    call("MISC::GET_MODEL_DIMENSIONS","u64,buf,buf->",hash,lo,hi)
    local x=math.max(-buffer.readf32(lo,0),buffer.readf32(hi,0))
    local y=math.max(-buffer.readf32(lo,4),buffer.readf32(hi,4))
    if not (finite(x) and finite(y)) or x<.5 or x>2 or y<1 or y>5 then return 1.05,2.6 end
    return x,y
end
local function driving(e,ped)
    return ped and call("PED::IS_PED_IN_ANY_VEHICLE","h,b,b,b->b",ped,false,false,false) and call("PED::GET_VEHICLE_PED_IS_USING","h,b->h",ped,false)==e
end

-- The nearest road to a point: its place and the way it runs. Radians.
local function road(x,y,z)
    local p,h=buffer.create(16),buffer.create(16)
    if not call("PATH::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING","v3,buf,buf,i32->b",x,y,z,p,h,1) then return nil end
    local a,b,c,turn=buffer.readf32(p,0),buffer.readf32(p,4),buffer.readf32(p,8),buffer.readf32(h,0)
    if not (finite(a) and finite(b) and finite(c) and finite(turn)) then return nil end
    return a,b,c,turn
end
-- Whether a point is in the picture right now, with nothing solid in front of it.
local function visible(x,y,z,ped)
    local a,b=buffer.create(8),buffer.create(8)
    if not call("GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD","v3,buf,buf->b",x,y,z,a,b) then return false end
    local u,w=buffer.readf32(a,0),buffer.readf32(b,0)
    if not (finite(u) and finite(w)) or u<-.05 or u>1.05 or w<-.05 or w>1.05 then return false end
    local cx,cy,cz=call("CAMERA::GET_GAMEPLAY_CAM_COORD","->v3")
    local far=ray(cx,cy,cz,x,y,z,ped,false)
    return not far or far>apart(cx,cy,cz,x,y,z)-1
end
local function seen(p,j,ped)
    local fx,fy=-math.sin(p.h),math.cos(p.h)
    for _,c in ipairs({{0,0},{j.long,j.wide},{j.long,-j.wide},{-j.long,j.wide},{-j.long,-j.wide}}) do
        if visible(p.x+fx*c[1]+fy*c[2],p.y+fy*c[1]-fx*c[2],p.z+.9,ped) then return true end
    end
    return false
end
-- Even ground and nothing in the way, over the whole car. Returns the height to stand at.
local function free(x,y,z,h,j,ped)
    local fx,fy=-math.sin(h),math.cos(h)
    local l,s=j.long+.2,j.wide+.15
    local function at(a,b) return x+fx*a+fy*b,y+fy*a-fx*b end
    local lo,hi,sum=1e9,-1e9,0
    for _,c in ipairs({{0,0},{l,s},{l,-s},{-l,s},{-l,-s}}) do
        local a,b=at(c[1],c[2])
        local g=ground(a,b,z+1.4)
        if not g or math.abs(g-z)>1.2 then return nil,"no ground" end
        lo,hi,sum=math.min(lo,g),math.max(hi,g),sum+g
    end
    if hi-lo>.55 then return nil,"slope" end
    if vise.native.handle_valid(call("VEHICLE::GET_CLOSEST_VEHICLE","v3,f32,u64,i32->h",x,y,sum/5+.6,l+1.2,0,70)) then return nil,"another car" end
    local function shut(a,b,u,c,d,w)
        local x1,y1=at(a,b)
        local x2,y2=at(c,d)
        local far,valid=ray(x1,y1,hi+u,x2,y2,hi+w,ped,true)
        return far~=nil or not valid
    end
    for _,a in ipairs({-l,0,l}) do for _,b in ipairs({-s,s}) do if shut(a,b,2.4,a,b,.3) then return nil,"covered" end end end
    for _,u in ipairs({.45,1.1}) do
        for _,b in ipairs({-s,0,s}) do if shut(-l,b,u,l,b,u) or shut(l,b,u,-l,b,u) then return nil,"not free" end end
        for _,a in ipairs({-l,-l/2,0,l/2,l}) do if shut(a,-s,u,a,s,u) then return nil,"not free" end end
    end
    return sum/5
end
-- From the middle of the lane to the right until the road ends: a kerb, a step or grass.
local function side(x,y,z,h)
    local rx,ry=math.cos(h),math.sin(h)
    local last=ground(x,y,z+1.2)
    if not last then return nil end
    for i=1,18 do
        local a,b=x+rx*i*.5,y+ry*i*.5
        local g=ground(a,b,last+1.2)
        if not g or math.abs(g-last)>.09 or not call("PATH::IS_POINT_ON_ROAD","v3->b",a,b,g) then return i*.5-.25 end
        last=g
    end
    return 9
end
-- Every place worth a look, the best first.
local function places(j,ped)
    local px,py,pz=where(ped)
    local list,known={},{}
    for _,far in ipairs({12,26,44,66}) do for k=0,11 do
        local a=k*math.pi/6+far
        local x,y,z,h=road(px+math.cos(a)*far,py+math.sin(a)*far,pz)
        if x then
            local key=string.format("%.0f,%.0f",x,y)
            local d=math.sqrt((x-px)^2+(y-py)^2)
            -- A bridge above or a road below is close and still nowhere near.
            if not known[key] and d>=NEAREST and d<=FARTHEST and math.abs(z-pz)<5 then
                local edge=side(x,y,z,h)
                if edge and edge>j.wide+.4 then
                    local o=edge-j.wide-.35
                    local p={x=x+math.cos(h)*o,y=y+math.sin(h)*o,z=z,h=h}
                    p.score=math.abs(d-BEST)+3*math.abs(z-pz)+(if seen(p,j,ped) then 1000 else 0)
                    table.insert(list,p)
                end
            end
            known[key]=true
        end
    end end
    table.sort(list,function(a,b) return a.score<b.score end)
    -- Last of all right here: in front of the player first, then round them. Not inside a house.
    if call("INTERIOR::GET_INTERIOR_FROM_ENTITY","h->i32",ped)~=0 then return list end
    local turn=call("ENTITY::GET_ENTITY_HEADING","h->f32",ped)
    for _,far in ipairs({6.5,9,12}) do for _,a in ipairs({0,.5,-.5,1,-1,1.6,-1.6,2.3,-2.3,3.1}) do
        local h=turn+a
        table.insert(list,{x=px-math.sin(h)*far,y=py+math.cos(h)*far,z=pz-1,h=h+math.pi/2,score=2000})
    end end
    return list
end

-- The colour that was picked. `items` are paints and parts of the game itself. A mod that
-- colours its car in its own way listens for the events.
local function paint(e,card,look)
    if not look then return end
    for _,item in ipairs(look.items or {}) do
        local ok,why=pcall(call,"VEHICLE::_ADD_MOD_ITEM_TO_VEHICLE","h,u32,b->",e,item,false)
        if not ok then say("paint not applied: "..tostring(why)) break end
    end
    pcall(vise.events.emit,"carbox:look",{model=card.model,look=look.id,car=(string.gsub(e,".",function(c) return string.format("%02x",string.byte(c)) end))})
    local ok,n=pcall(call,"VEHICLE::_GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE","h,u32->u32",e,PAINT)
    n=if ok and type(n)=="number" then n%0x100000000 else 0
    pcall(vise.events.emit,"carbox:painted",{model=card.model,look=look.id,item=if n==0xFFFFFFFF then 0 else n})
    log("colour "..look.id)
end
local function finish(what)
    local j=job
    job=nil
    if j.asked then pcall(call,"STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED","u64->",j.hash) end
    log(j.card.model.." "..what)
    j.hooks.done(what,j.card)
end
-- The car stands: everything that is left to do on it.
local function settle(e)
    local j=job
    pcall(call,"VEHICLE::SET_VEHICLE_FIXED","h->",e)
    pcall(call,"VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY","h,b,i32,b->b",e,false,0,false)
    pcall(call,"VEHICLE::SET_VEHICLE_DOORS_LOCKED","h,i32->",e,1)
    paint(e,j.card,j.look)
    Pin.set({j.p.x,j.p.y,j.p.z},j.card.name,e)
    finish("near")
end

local steps={}
function steps.start(j,ped)
    local e=out[j.card.model]
    if e and not (exists(e) and call("ENTITY::GET_ENTITY_MODEL","h->u64",e)==j.hash and not call("ENTITY::IS_ENTITY_DEAD","h->b",e)) then
        -- Gone or burnt out: a new one.
        e=nil out[j.card.model]=nil
    end
    if e then
        local x,y,z=where(e)
        local a,b,c=where(ped)
        if driving(e,ped) or apart(x,y,z,a,b,c)<HERE then
            pcall(call,"VEHICLE::SET_VEHICLE_FIXED","h->",e)
            paint(e,j.card,j.look)
            return finish("fixed")
        end
        j.car=e
    end
    j.step="load"
end
function steps.load(j)
    if not j.asked then
        if not call("STREAMING::IS_MODEL_VALID","u64->b",j.hash) then return finish("failed") end
        call("STREAMING::REQUEST_MODEL","u64->",j.hash)
        j.asked=true
    end
    if call("STREAMING::HAS_MODEL_LOADED","u64->b",j.hash) then
        j.wide,j.long=size(j.hash)
        j.step,j.t="look",0
    elseif j.t>20 then finish("failed") end
end
function steps.look(j,ped)
    if not j.list then
        j.list,j.i=places(j,ped),0
        return
    end
    -- A few at a time: every one of them takes about forty lines through the world.
    for _=1,2 do
        j.i+=1
        local p=j.list[j.i]
        if not p then
            log(string.format("no place among %d, last: %s",#j.list,tostring(j.why)))
            return finish("noRoom")
        end
        local base,why=free(p.x,p.y,p.z,p.h,j,ped)
        j.why=why or j.why
        if base then
            p.z=base
            local x,y=where(ped)
            log(string.format("%s to %.1f,%.1f,%.1f, %.0f m away, try %d of %d, %s",j.card.model,p.x,p.y,p.z,math.sqrt((p.x-x)^2+(p.y-y)^2),j.i,#j.list,
                if p.score>=2000 then "in front" elseif p.score>=1000 then "in sight" else "out of sight"))
            j.p,j.t,j.step=p,0,if j.car then "move" else "make"
            return
        end
    end
end
function steps.move(j)
    local e,p=j.car,j.p
    if not exists(e) then out[j.card.model],j.car,j.step=nil,nil,"make" return end
    if not j.moved then
        j.moved=true
        call("ENTITY::SET_ENTITY_COORDS_NO_OFFSET","h,v3,b,b,b,f32->",e,p.x,p.y,p.z+j.card.rest+.15,false,false,false,-1)
        call("ENTITY::SET_ENTITY_ROTATION","h,v3,i32,b->",e,0,0,p.h,2,true)
        return
    end
    if j.t>.5 then settle(e) end
end
function steps.make(j)
    local p=j.p
    if not j.sent then
        if call("VISE::_CREATE_VEHICLE","u64,v3,f32->i32",j.hash,p.x,p.y,p.z+.65,p.h)==1 then
            j.sent,j.t=true,0
            pcall(vise.events.emit,"carbox:making",{}) -- Others leave "any car near here" alone for a moment.
        elseif j.t>8 then finish("failed") end
        return
    end
    local e=call("VEHICLE::GET_CLOSEST_VEHICLE","v3,f32,u64,i32->h",p.x,p.y,p.z+.6,3,j.hash,70)
    if exists(e) then
        out[j.card.model]=e
        pcall(call,"VEHICLE::SET_VEHICLE_ENGINE_ON","h,b,b,b->",e,false,true,true)
        j.car,j.moved,j.step,j.t=e,true,"move",0
    elseif j.t>8 then finish("failed") end
end

-- One at a time. False while another one is on its way.
function V.call(card,look,hooks)
    if job then return false end
    job={card=card,look=look,hooks=hooks,hash=vise.mm3_64(card.model),step="start",t=0}
    return true
end
-- The model that is on its way.
function V.busy() return if job then job.card.model else nil end
-- A car the player has registered belongs to the game's garage from then on. It is never
-- moved or painted from here again: the next call brings a new one.
function V.release(e)
    for model,car in out do if car==e then out[model]=nil log(model.." was registered, left to the game") end end
end
function V.tick(ped,dt)
    Pin.tick(ped,dt,driving)
    if not job or not ped then return end
    job.t+=dt
    steps[job.step](job,ped)
end
-- Another save: whatever was out there is gone.
function V.forget() job=nil table.clear(out) Pin.hide() end
function V.unload() job=nil Pin.unload() end
return V
