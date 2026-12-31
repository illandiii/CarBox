-- The cars the app can sell. Every car mod brings its own card: a script of that mod offers
-- a function under the name "carbox.car.<model>" that returns it (docs/ADD-A-CAR.md).
-- CarBox finds it by that name, whichever of the two was loaded first. Only cars with a card
-- are for sale, so the game's own cars never show up here.
local Core=require("@/core")
local C={PREFIX="carbox.car."}
local refused={}
local function picture(p) return p==nil or type(p)=="string" and string.match(p,"^[%w%-_%./]+$")~=nil end
local function number(v,lo,hi) return type(v)=="number" and v==v and v>=lo and v<=hi end
function C.check(c)
    if type(c)~="table" then return "not a table" end
    if type(c.model)~="string" or #c.model>40 or not string.match(c.model,"^[%w_]+$") then return "model" end
    if type(c.name)~="string" or c.name=="" or #c.name>60 then return "name" end
    if not number(c.price,0,2000000000) or c.price%1~=0 then return "price" end
    if c.testPrice~=nil and (not number(c.testPrice,0,2000000000) or c.testPrice%1~=0) then return "testPrice" end
    if c.days~=nil and not number(c.days,0,30) then return "days" end
    -- From the time of the container. Not used any more, and still allowed.
    if c.room~=nil and (type(c.room)~="table" or not (number(c.room.wide,1,3) and number(c.room.high,.5,3) and number(c.room.long,2,12))) then return "room" end
    if c.half~=nil and not number(c.half,1,6) or not number(c.rest,0,2) then return "half or rest" end
    if not picture(c.photo) then return "photo" end
    if c.yard~=nil and type(c.yard)~="table" then return "yard" end
    if c.registration~=nil and c.registration~="free" then return "registration" end
    if c.paint~=nil and c.paint~="livery" then return "paint" end
    if c.liveries~=nil and not picture(c.liveries) then return "liveries" end
    if c.factory~=nil then
        if type(c.factory)~="table" or #c.factory>32 then return "factory" end
        for _,h in ipairs(c.factory) do if not number(h,1,0xFFFFFFFF) or h%1~=0 then return "factory" end end
    end
    if c.without~=nil then
        if type(c.without)~="table" or #c.without>8 then return "without" end
        for _,h in ipairs(c.without) do if type(h)~="string" or not string.match(h,"^%x%x%x%x%x%x$") then return "without" end end
    end
    if c.looks==nil then return nil end
    if type(c.looks)~="table" or #c.looks>12 then return "looks" end
    local seen={}
    for i,l in ipairs(c.looks) do
        local at="looks "..i
        if type(l)~="table" or type(l.id)~="string" or #l.id>24 or not string.match(l.id,"^[%w_%-]+$") or seen[l.id] then return at..": id" end
        seen[l.id]=true
        if type(l.name)~="string" and type(l.name)~="table" then return at..": name" end
        if type(l.color)~="string" or not string.match(l.color,"^%x%x%x%x%x%x$") then return at..": color" end
        if l.color2~=nil and (type(l.color2)~="string" or not string.match(l.color2,"^%x%x%x%x%x%x$")) then return at..": color2" end
        if l.was~=nil and type(l.was)~="string" then return at..": was" end
        if l.paints~=nil then
            if type(l.paints)~="table" or #l.paints<1 or #l.paints>8 then return at..": paints" end
            for _,h in ipairs(l.paints) do if type(h)~="string" or not string.match(h,"^%x%x%x%x%x%x$") then return at..": paints" end end
        end
        if not picture(l.photo) then return at..": photo" end
        if l.items~=nil then
            if type(l.items)~="table" or #l.items>8 then return at..": items" end
            for _,h in ipairs(l.items) do if not number(h,1,0xFFFFFFFF) or h%1~=0 then return at..": items" end end
        end
    end
    return nil
end
-- The colour with that id, or the first one. `was` is the id it had in an older version.
-- Nil for a car that has only one look.
function C.look(card,id)
    if not card or not card.looks then return nil end
    for _,l in ipairs(card.looks) do if id~=nil and (l.id==id or l.was==id) then return l end end
    return card.looks[1]
end
local function add(list,seen,c,from)
    local why=C.check(c)
    if why then
        if not refused[from] then refused[from]=true Core.say("card of "..from.." refused: "..why) end
        return
    end
    if seen[c.model] then return end
    seen[c.model]=true
    c.days=c.days or 1
    if Core.testing and c.testPrice then c.price=c.testPrice end
    c.order=if type(c.order)=="number" then c.order else 100
    table.insert(list,c)
end
-- All cards whose car the game knows. `keep` lists models that stay even without a car.
function C.all()
    local list,seen={},{}
    local ok,names=pcall(vise.exports.list)
    if ok and type(names)=="table" then
        for _,row in names do
            local name=if type(row)=="table" then row.name else row
            if type(name)=="string" and string.sub(name,1,#C.PREFIX)==C.PREFIX then
                local done,card=pcall(vise.exports.call,name)
                if done then add(list,seen,card,name)
                elseif not refused[name] then refused[name]=true Core.say("no card from "..name..": "..tostring(card)) end
            end
        end
    end
    for i=#list,1,-1 do
        local here,valid=pcall(Core.call,"STREAMING::IS_MODEL_VALID","u64->b",vise.mm3_64(list[i].model))
        if not here or valid~=true then table.remove(list,i) end
    end
    table.sort(list,function(a,b) if a.order~=b.order then return a.order<b.order end return a.name<b.name end)
    return list
end
return C
