-- The item that stands for a car in the game's catalogue. An added car starts with the item
-- of the stock car it borrows its character from, so Giorgio's service, Scooter Brothers and
-- the other services would call it by that car's name. The car gets a copy with its own
-- name, and the engine plugin puts it into the car's shop record, in memory only. The fees
-- stay those of the stock car.
-- The plugin makes the cards, fees and parts of all cars in one go (cadillac_engine:shelf). VISE could
-- only do it one by one, with a new copy of the game's whole list for each car and once more for its name:
-- with about seventy cars the game ran out of memory. Only if the plugin does not answer, a car is
-- made in that old way, which cadillac.luau still uses for the Cadillac.
-- shop_data.luau is written when the package is made: { model, name, make, short, kit, donor, item }.
local Core=require("@/core")
local call=Core.call
local M={}
local cars={}
for _,row in ipairs(require("@/shop_data")) do
    local o=table.clone(row)
    -- Several of these mods may be on. They do not all ask in the same moment.
    o.wait,o.tries,o.asked=o.kit%7*.15,0,0
    table.insert(cars,o)
end
local function log(s) vise.log("[Shops] "..s) end
local function hex(n) return string.format("%08X",n) end
-- The cars that have everything, as the plugin said last. One answer reaches the scripts of all cars, so
-- whoever asks first in a second asks for all of them.
local PATIENCE=8 -- times asked before the old way
local shelf={set={},age=math.huge}
vise.events.on("cadillac_engine:shelved",function(o)
    local set={}
    for n in string.gmatch(if type(o)=="table" and type(o.items)=="string" then o.items else "","%x+") do set[n]=true end
    shelf.set,shelf.age=set,0
end)
-- Is the car on the shelf? Asks the plugin if nobody did within the last second.
local function shelved(o)
    if shelf.age>=1 then
        shelf.age=0 -- also if nothing answers
        vise.events.emit("cadillac_engine:shelf",{})
    end
    return shelf.set[hex(o.item)]==true
end

local function bytes(at,n) return vise.memory.read(at,n) or error("prices not readable") end
local function address(b,o) return buffer.readu32(b,o)+buffer.readu32(b,o+4)*0x100000000 end
-- Where the game's price list stands and how many rows it has. Nil: not there yet.
local function sheet()
    local all=address(bytes(tonumber(call("VISE::_GAME_IMAGE_BASE","->u64"))+0x0ABB9AA8,8),0)
    if all==0 then return nil end
    local head=bytes(all+0x30,16)
    return address(head,0),buffer.readu16(head,8)
end
-- What the game asks for an item: { "fee:currency=amount", ... }. Nil: not readable yet.
-- About twenty reads all over the memory, some 10 ms in all: not for every few seconds.
local function prices(item)
    local rows,count=sheet()
    if not rows then return nil end
    local low,high=0,count-1
    local found={}
    while low<=high do
        local mid=(low+high)//2
        local row=bytes(rows+mid*0x28,0x28)
        local key=buffer.readu32(row,0)
        if key==item then
            for i=0,buffer.readu16(row,0x20)-1 do
                local fee=bytes(address(row,0x18)+i*0x30,0x30)
                for k=0,buffer.readu16(fee,0x18)-1 do
                    local coin=bytes(address(fee,0x10)+k*8,8)
                    table.insert(found,string.format("%08X:%08X=%d",buffer.readu32(fee,0),buffer.readu32(coin,0),buffer.readu32(coin,4)))
                    if #found>32 then error("too many prices") end
                end
            end
            return found
        elseif key<item then low=mid+1 else high=mid-1 end
    end
    return found
end
local function ask(o) vise.events.emit("cadillac_engine:fees",{item=hex(o.item),from=hex(o.donor),parts=hex(o.parts)}) end
-- The game may read its list of fees again, and then the copy in it is gone.
-- A list that changed stands in another place, also when it was the plugin that added a row.
local function missing(o)
    local ok,rows,count=pcall(sheet)
    if not ok or not rows or (rows==o.rows and count==o.count) then return false end
    local ok,got=pcall(prices,o.item)
    if not ok or not got then return false end
    if #got>0 then o.rows,o.count=rows,count return false end
    local want=prices(o.donor)
    if not want or #want==0 then return false end
    ask(o)
    return true
end
-- The words of the name. The card asks for them by the number that VISE gives an added item.
local function words(o)
    local b=buffer.create(#o.name+1)
    buffer.writestring(b,0,o.name)
    return b
end
-- True once the car is on the shelf, VISE knows it and its name has words. Nil means not yet.
local function take(o)
    if not shelved(o) then return nil end
    if call("VISE::_ITEM_INFO_ADD","u64,u64->i32",o.item,o.donor)~=1 then return nil end
    if call("VISE::_TEXT_SET","u64,buf->i32",vise.joaat("vise_item_"..string.format("%08x",o.item)),words(o))~=1 then return nil end
    -- So that a car kept in a save is known before that save is read.
    call("VISE::_ITEM_INFO_PRELOAD","u64,u64->i32",o.item,o.donor)
    return true
end
-- The old way. True once the copy exists, has its name and asks for the right fees. Nil means not yet.
local function make(o)
    if call("VISE::_ITEM_INFO_ADD","u64,u64->i32",o.item,o.donor)~=1 then return nil end
    if call("VISE::_ITEM_SET_NAME","u64,buf->i32",o.item,words(o))~=1 then return nil end
    local want=prices(o.donor)
    local got=want and prices(o.item)
    if not want or not got then return nil end
    if #want>0 and #got==0 and o.asked<20 then
        o.asked+=1
        ask(o)
        return nil
    end
    if table.concat(got," ")~=table.concat(want," ") then
        o.off=true
        log(o.model..": own catalogue item not used, its fees are not the right ones")
        return nil
    end
    -- So that a car kept in a save is known before that save is read.
    call("VISE::_ITEM_INFO_PRELOAD","u64,u64->i32",o.item,o.donor)
    return true
end
-- Asks for what a list that was read again has lost. True: this car's fees are still on their way.
local function restock(o)
    if o.alone then return missing(o) end
    return not shelved(o)
end
-- The price list is not looked at by the clock. Only after something that may have made the game read it
-- again: the picture was dark (a save, a shop, sleep), it is another character, or the player got into or
-- out of a car, as before every shop. Then twice, for a list that comes a little later.
local function moment(o)
    local ped=call("PLAYER::PLAYER_PED_ID","->h")
    local known,lit=pcall(call,"CAMERA::IS_SCREEN_FADED_IN","->b")
    lit=not known or lit==true
    local riding=call("PED::IS_PED_IN_ANY_VEHICLE","h,b,b,b->b",ped,false,false,false)==true
    if ped==o.ped and lit==o.lit and riding==o.riding then return false end
    o.ped,o.lit,o.riding=ped,lit,riding
    return true
end
local function step(o,dt)
    o.wait-=dt
    if o.off or o.wait>0 then return end
    if o.done then
        o.wait=.5
        if moment(o) then o.looks=2 end
        if (o.looks or 0)==0 then return end
        o.looks-=1
        o.wait=if o.looks>0 then 3 else .5
    else o.wait=1 end
    local now=call("VEHICLE::_GET_ITEM_VARIANT","u32->u32",o.kit)
    if now==o.item then
        if not o.done then o.done=true moment(o) log("Shops know "..o.model.." as "..o.name) end
        o.tries=0
        restock(o)
        return
    end
    -- Anything else: the game has not read its catalogue yet.
    if o.done then o.done,o.looks=nil,nil end
    if now~=o.donor then return end
    if o.made then if restock(o) then return end
    elseif o.alone then o.made=make(o)
    else
        o.made=take(o)
        o.asked+=1
        if not o.made and o.asked>=PATIENCE then
            o.alone,o.asked=true,0
            log(o.model..": no card from the plugin, made on its own")
        end
    end
    if not o.made then return end
    o.tries+=1
    if o.tries>20 then o.off=true log(o.model..": own catalogue item, no answer from the plugin") return end
    vise.events.emit("cadillac_engine:item",{kit=hex(o.kit),from=hex(o.donor),to=hex(o.item)})
end
-- Make and name on the car's card (Pay 'n' Spray, down button). The game shows them from two
-- label hashes in the vehicle record. They are new, so it has no words for them. Both ways in
-- which it reads words are answered, as cadillac.luau does for the Cadillac.
local function title(o,dt)
    o.pause=(o.pause or o.wait)-dt
    if o.titled or o.pause>0 then return end
    o.pause=1
    o.turn=(o.turn or 0)+1
    local rows={{"vsdk_make_"..o.model,o.make},{"vsdk_name_"..o.model,o.short}}
    local ui,screens,why=vise.gameui,0,nil
    for _,row in ipairs(rows) do
        if type(ui)=="table" and type(ui.text_override)=="function" then
            local ok,done,reason=pcall(ui.text_override,vise.joaat(row[1]),row[2])
            if ok and done==true then screens+=1 else why=if ok then reason else done end
        else why="no text bridge" end
    end
    if screens<2 and o.turn<30 then return end
    o.titled=true
    local plain=0
    for _,row in ipairs(rows) do
        local words=buffer.create(#row[2]+1)
        buffer.writestring(words,0,row[2])
        local ok,done=pcall(call,"VISE::_TEXT_SET","u64,buf->i32",vise.joaat(row[1]),words)
        if ok and done==1 then plain+=1 elseif not ok then why=done end
    end
    log(string.format("%s: name on screen=%d/2 plain=%d/2 try=%d%s",o.model,screens,plain,o.turn,if why then " "..tostring(why) else ""))
end
function M.tick(dt)
    if not vise.native.available() then return end
    shelf.age+=dt
    for _,o in ipairs(cars) do
        local ok,why=pcall(title,o,dt)
        if not ok then o.titled=true log(o.model..": no name on its card: "..tostring(why)) end
        if not o.off then
            local ok,why=pcall(step,o,dt)
            if not ok then
                o.off=true
                log(o.model..": own catalogue item unavailable: "..tostring(why))
            end
        end
    end
end
return M
