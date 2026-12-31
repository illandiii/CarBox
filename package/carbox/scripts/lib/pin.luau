-- The car on the map until the player is in it: a blip with one of the title's styles, not a
-- waypoint. The style of a personal vehicle has the white car.
local Core=require("@/core")
local call,log,finite=Core.call,Core.log,Core.finite
local P={}
local STYLE,SPRITE=0xD5287ECC,0x682549AA
local now=nil -- {id, x, y, car}
local old,lift,look={},0,0
local key=nil
-- DOES_BLIP_EXIST only knows blips of the script that asks. The place answers for all.
local function there(id)
    local ok,x,y=pcall(call,"MAP::GET_BLIP_COORDS","i32->v3",id)
    return ok and finite(x) and finite(y) and (x~=0 or y~=0)
end
-- A blip can only be removed by the game script that made it. Which one runs us can
-- change from one moment to the next: what is still there is tried again.
local function drop(id)
    local b=buffer.create(8)
    buffer.writei32(b,0,id)
    pcall(call,"MAP::REMOVE_BLIP","buf->",b)
    return not there(id)
end
function P.hide()
    local n=now
    now=nil
    if n and not drop(n.id) then table.insert(old,{id=n.id,n=0}) end
end
-- The name next to the icon on the big map.
local function name(id,text)
    if key then pcall(vise.gameui.text_key_release,key) key=nil end
    local ok,k=pcall(vise.gameui.text_key,text)
    if not ok or type(k)~="number" or k==0 then return end
    key=k
    pcall(call,"MAP::_BLIP_SET_TEXT_BY_HASH","i32,u32->",id,k)
end
function P.set(p,text,car)
    P.hide()
    -- The other styles only stand in if the title refuses the first one, and get the same picture.
    for _,style in ipairs({STYLE,0x1857A152,0x85C4987B}) do
        local ok,id=pcall(call,"MAP::BLIP_ADD_FOR_COORDS","u32,v3->i32",style,p[1],p[2],p[3])
        if ok and type(id)=="number" and id~=0 then
            if style~=STYLE then pcall(call,"MAP::SET_BLIP_SPRITE","i32,u32,b->",id,SPRITE,true) end
            name(id,text)
            now={id=id,x=p[1],y=p[2],car=car}
            return
        end
    end
    log("no marker on the map")
end
function P.tick(ped,dt,driving)
    if #old>0 then
        lift-=dt
        if lift<=0 then
            lift=.2
            for i=#old,1,-1 do
                local o=old[i]
                o.n+=1
                if drop(o.id) or o.n>150 then table.remove(old,i) end
            end
        end
    end
    look-=dt
    if not now or not ped or look>0 then return end
    look=.5
    if driving(now.car,ped) then P.hide() end
end
function P.unload()
    P.hide()
    if key then pcall(vise.gameui.text_key_release,key) key=nil end
end
return P
