-- Liveries that follow the paint. For cars whose card says paint="livery".
--
-- The paint of such a car is a picture, so the game's own colours do not change it. This
-- reads which colour the car has in the game and asks livery-swap.asi for the livery that
-- goes with it. The plugin writes it into the car's texture on the graphics card. So every
-- way to a new colour works: Pay 'n' Spray, or the one picked in the app.
--   the colour the car left the factory with, or the one it had when it was delivered:
--     the livery picked in the app, else the first one of the card
--   any other colour: the livery whose `paints` (or `color`, without them) hold the nearest
--     one. Black, grey and white go to the liveries without a colour, all others to the one
--     with the nearest hue.
--   a colour that is nearest to one in `without` on the card: nothing changes. The livery the
--     car wears at that moment is kept in the save, so it is still there after loading.
-- All cars of one model share their picture, so two of them always look the same.
-- It belongs into the package of the car, together with core.luau, words.luau and cards.luau
-- of CarBox and livery-swap.asi. It works without the app as well.
local Core=require("@/core")
local Cards=require("@/cards")
local call,log,say=Core.call,Core.log,Core.say
local L={NAME="CarBox liveries"}
local PAINT=0xFDB508CB -- PAINT1_COLOUR
local RANGE=140
local clock,due=0,0
-- What was picked in the app, in this save: model -> {look, item}. item is the paint the car
-- had then. A car that was painted since goes by its paint.
local picked,generation=nil,nil
-- The livery that stayed under a paint without one: model -> {look, item}.
local stayed={}
local colours,shown,told={},{},{}
local function text()
    local lines={}
    for model,p in pairs(picked) do table.insert(lines,model..","..p.look..","..string.format("%08X",p.item)) end
    for model,p in pairs(stayed) do table.insert(lines,model.."="..p.look..","..string.format("%08X",p.item)) end
    table.sort(lines)
    return table.concat(lines,"\n")
end
local function read()
    local ok,gen,s,why=pcall(vise.gameui.save_get,L.NAME)
    if not ok or type(gen)~="number" or gen<0 or why=="not_read" then return false end
    if picked and gen==generation then return true end
    local moved=false
    if s==nil or s=="" then
        s=Core.inherited(L.NAME,gen)
        if s==nil then return false end
        moved=s~=""
    end
    local known=generation
    generation,picked,stayed=gen,{},{}
    for row in string.gmatch(if type(s)=="string" then s else "","[^\n]+") do
        local model,look,item=string.match(row,"^([%w_]+),([%w_%-]+),(%x+)$")
        if model and #item==8 then picked[model]={look=look,item=tonumber(item,16)} end
        model,look,item=string.match(row,"^([%w_]+)=([%w_%-]+),(%x+)$")
        if model and #item==8 then stayed[model]={look=look,item=tonumber(item,16)} end
    end
    -- What was on the cars of the save before says nothing about these.
    if known~=nil then table.clear(shown) table.clear(told) end
    if moved then L.store() end
    return true
end
local function paintOf(car)
    local n=call("VEHICLE::_GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE","h,u32->u32",car,PAINT)
    if type(n)~="number" then return nil end
    n%=0x100000000
    return if n==0 or n==0xFFFFFFFF then nil else n
end
-- Colours as the eye sees them (Oklab): lightness, strength and hue. It keeps blue and
-- violet apart, which CIE Lab does not.
local function lab(r,g,b)
    local function line(v) v/=255 return if v<=.04045 then v/12.92 else ((v+.055)/1.055)^2.4 end
    r,g,b=line(r),line(g),line(b)
    local x=(.4122214708*r+.5363325363*g+.0514459929*b)^(1/3)
    local y=(.2119034982*r+.6806995451*g+.1073969566*b)^(1/3)
    local z=(.0883024619*r+.2817188376*g+.6299787005*b)^(1/3)
    local a,c=1.9779984951*x-2.4285922050*y+.4505937099*z,.0259040371*x+.7827717662*y-.8086757660*z
    return {l=100*(.2104542553*x+.7936177850*y-.0040720468*z),c=250*math.sqrt(a*a+c*c),h=math.deg(math.atan2(c,a))}
end
local GREY=10
local function apart(p,q)
    local d=((p.l-q.l)*.4)^2+((p.c-q.c)*.3)^2
    if p.c<GREY and q.c<GREY then return d end
    if p.c<GREY or q.c<GREY then return d+1e6 end
    local turn=math.abs(p.h-q.h)
    return d+(math.min(turn,360-turn)*.55)^2
end
local function rgb(item)
    if colours[item]~=nil then return colours[item] end
    local r,g,b=buffer.create(4),buffer.create(4),buffer.create(4)
    local ok=call("VEHICLE::_GET_PURCHASABLE_PAINT_RGB","u32,buf,buf,buf->b",item,r,g,b)
    r,g,b=buffer.readi32(r,0),buffer.readi32(g,0),buffer.readi32(b,0)
    local good=ok==true and math.min(r,g,b)>=0 and math.max(r,g,b)<=255
    colours[item]=if good then {r,g,b,lab=lab(r,g,b)} else false
    log(string.format("paint %08X is %s",item,if good then string.format("%02X%02X%02X",r,g,b) else "without a colour"))
    return colours[item]
end
-- The look for a car with that paint. Second result: why.
function L.of(card,item)
    local mine=picked and picked[card.model]
    if mine and (item==nil or mine.item==item) then return Cards.look(card,mine.look),"picked" end
    if item==nil then return card.looks[1],"unpainted" end
    for _,h in ipairs(card.factory or {}) do if h==item then return card.looks[1],"factory" end end
    for _,l in ipairs(card.looks) do for _,h in ipairs(l.items or {}) do if h==item then return l,"exact" end end end
    local c=rgb(item)
    if not c then return Cards.look(card,shown[card.model]),"no colour" end
    local function hex(h) return lab(tonumber(string.sub(h,1,2),16),tonumber(string.sub(h,3,4),16),tonumber(string.sub(h,5,6),16)) end
    local best,least=card.looks[1],math.huge
    for _,l in ipairs(card.looks) do
        if not l.labs then
            l.labs={}
            for i,h in ipairs(l.paints or {l.color}) do l.labs[i]=hex(h) end
        end
        for _,own in ipairs(l.labs) do
            local d=apart(own,c.lab)
            if d<least then best,least=l,d end
        end
    end
    for _,h in ipairs(card.without or {}) do
        if apart(hex(h),c.lab)<least then
            local kept=stayed[card.model]
            if kept and kept.item==item then return Cards.look(card,kept.look),"no livery for it" end
            return Cards.look(card,shown[card.model] or (mine and mine.look)),"no livery for it",true
        end
    end
    return best,"nearest"
end
local function liveried(card) return card.paint=="livery" and card.looks~=nil and #card.looks>1 and card.liveries~=nil end
local function ask(card,look)
    pcall(vise.events.emit,"livery_swap:want",{model=card.model,look=look.id,folder=card.liveries})
end
function L.store()
    local ok,done=pcall(vise.gameui.save_set,L.NAME,generation,text())
    if not ok or not done then say("liveries not stored") end
end
-- A car that was just delivered, in the colour from the app. `item`: the paint it had then,
-- 0 if that could not be read.
function L.delivered(card,look,item)
    if not liveried(card) or not look or not read() then return end
    picked[card.model]={look=look.id,item=item}
    L.store()
    log(string.format("%s delivered in %s, paint %08X",card.model,look.id,item))
    ask(card,look)
end
local function near(ped,card)
    local model=vise.mm3_64(card.model)
    local car=call("PED::GET_VEHICLE_PED_IS_USING","h,b->h",ped,false)
    local function is(e)
        return e~=nil and vise.native.handle_valid(e) and call("ENTITY::DOES_ENTITY_EXIST","h->b",e)==true
            and string.lower(tostring(call("ENTITY::GET_ENTITY_MODEL","h->u64",e)))==string.lower(tostring(model))
    end
    if is(car) then return car,true end
    local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",ped,true)
    car=call("VEHICLE::GET_CLOSEST_VEHICLE","v3,f32,u64,i32->h",x,y,z,RANGE,model,70)
    if is(car) then return car,false end
    return nil,false
end
function L.tick(ped,cards,dt)
    clock+=dt
    if clock<due or ped==nil then return end
    due=clock+1
    if not read() then return end
    for _,card in ipairs(cards) do
        if liveried(card) then
            local car,driving=near(ped,card)
            if car then
                local item=paintOf(car)
                -- Delivered before its paint could be read: this is the one it came with.
                local mine=picked[card.model]
                if mine and mine.item==0 and item then mine.item=item L.store() end
                local look,why,keep=L.of(card,item)
                if keep then stayed[card.model]={look=look.id,item=item} L.store()
                elseif stayed[card.model] and why~="no livery for it" and item then stayed[card.model]=nil L.store() end
                -- At the wheel the paint may be changing right now, in a shop.
                if driving then due=clock+.2 end
                if shown[card.model]~=look.id then
                    shown[card.model]=look.id
                    log(string.format("%s in %s: %s, paint %s",card.model,look.id,why,if item then string.format("%08X",item) else "none"))
                    ask(card,look)
                    told[card.model]=clock
                elseif clock-(told[card.model] or -9)>=1 then
                    -- The plugin stops by itself when nobody asks any more.
                    ask(card,look)
                    told[card.model]=clock
                end
            else shown[card.model]=nil end
        end
    end
end
vise.events.on("livery_swap:state",function(e)
    if type(e)~="table" then return end
    if type(e.why)=="string" and e.why~="" then say("livery "..tostring(e.look).." of "..tostring(e.model)..": "..e.why)
    else log(string.format("%s shows %s, %s textures",tostring(e.model),tostring(e.look),tostring(e.textures))) end
end)
return L
