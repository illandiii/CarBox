-- luau shop_test.luau: the shops' script with a game, a plugin and a VISE made here. Every car is a script of its own, as in the game.
local bad=0
local function check(what,ok) print((if ok then "PASS " else "FAIL ")..what) if not ok then bad+=1 end end
local function hex(n) return string.format("%08X",n) end
local function hash(s) local h=0 for i=1,#s do h=(h+string.byte(string.lower(string.sub(s,i,i))))%2^32 h=(h+bit32.lshift(h,10))%2^32 h=bit32.bxor(h,bit32.rshift(h,6)) end
    h=(h+bit32.lshift(h,3))%2^32 h=bit32.bxor(h,bit32.rshift(h,11)) return (h+bit32.lshift(h,15))%2^32 end
-- The plugin's own test says the same (shelf_test.cpp).
check("the number VISE gives a name is the plugin's",hash("LABEL_TYPE_LABEL")==0x73186832)

local BASE,BLOCK=0x10000,0x0ABB9AA8
local G -- the game of this test
local function world(o)
    G={read=false,variant={},donor={},record={},ui={},fees={},words={},preload={},lit=true,ped="a",riding=false,answers=true,late=0,ready=true,listens=true,broken={},
        asks=0,seconds={},named=0,added=0,looks=0,early=0,log={},time=0,subs={},moved=0}
    for k,v in pairs(o or {}) do G[k]=v end
    return G
end
-- The price list, as bytes: a row for each item with one fee of two amounts.
local function price(at,n)
    G.looks+=1
    local b=buffer.create(n)
    local rows={} for item in pairs(G.fees) do table.insert(rows,item) end table.sort(rows)
    if at==BASE+BLOCK then buffer.writeu32(b,0,0x1000)
    elseif at==0x1030 then buffer.writeu32(b,0,0x100000+G.moved) buffer.writeu16(b,8,#rows)
    elseif at>=0x100000 and at<0x200000 then
        local i=(at-0x100000-G.moved)//0x28+1
        buffer.writeu32(b,0,rows[i]) buffer.writeu32(b,0x18,0x200000+(i-1)*0x30) buffer.writeu16(b,0x20,1)
    elseif at>=0x200000 and at<0x300000 then buffer.writeu32(b,0,7) buffer.writeu32(b,0x10,0x300000+(at-0x200000)//0x30*16) buffer.writeu16(b,0x18,2)
    elseif at>=0x300000 then buffer.writeu32(b,0,(at-0x300000)%16//8) buffer.writeu32(b,4,G.fees[rows[(at-0x300000)//16+1]]) end
    return b
end
local emit
vise={joaat=hash,log=function(s) table.insert(G.log,s) end,memory={read=price},native={available=function() return true end},gameui={text_override=function() return true end},
    events={on=function(n,f) G.subs[n]=G.subs[n] or {} table.insert(G.subs[n],f) end,emit=function(n,o) emit(n,o) end}}
function emit(n,o)
    if n=="cadillac_engine:shelf" then
        G.asks+=1 local s=math.floor(G.time) G.seconds[s]=(G.seconds[s] or 0)+1
        if not G.answers then return end
        local good={}
        if G.read and G.asks>G.late then for item,donor in pairs(G.donor) do if not G.broken[item] then G.ui[item],G.fees[item]=hash("vise_item_"..string.lower(hex(item))),G.fees[donor] table.insert(good,hex(item)) end end end
        for _,f in ipairs(G.subs["cadillac_engine:shelved"]) do f({items=table.concat(good," ")}) end
    elseif n=="cadillac_engine:fees" then G.fees[tonumber(o.item,16)]=G.fees[tonumber(o.from,16)] G.moved+=0x10000 -- a new copy of the list
    elseif n=="cadillac_engine:item" then
        local kit,from,to=tonumber(o.kit,16),tonumber(o.from,16),tonumber(o.to,16)
        if not G.record[to] or not G.fees[to] or not G.words[G.ui[to]] then G.early+=1 end -- shops would show an empty line, or no price
        if G.listens and G.variant[kit]==from then G.variant[kit]=to end
    else error(n) end
end
local function call(n,_,a,b)
    if n=="VISE::_GAME_IMAGE_BASE" then return tostring(BASE)
    elseif n=="PLAYER::PLAYER_PED_ID" then return G.ped elseif n=="CAMERA::IS_SCREEN_FADED_IN" then return G.lit elseif n=="PED::IS_PED_IN_ANY_VEHICLE" then return G.riding
    elseif n=="VEHICLE::_GET_ITEM_VARIANT" then return if G.read then G.variant[a] else 0
    elseif n=="VISE::_ITEM_INFO_ADD" then
        if not G.ready then return 0 end
        G.added+=1 G.record[a]=b
        if not G.ui[a] then G.moved+=1 G.copies=(G.copies or 0)+1 G.ui[a]=1 end return 1
    elseif n=="VISE::_ITEM_SET_NAME" then if not G.record[a] then return -3 end
        local text=hash("vise_item_"..string.lower(hex(a))) if G.ui[a]~=text then G.named+=1 G.copies=(G.copies or 0)+1 G.ui[a]=text end G.words[text]=buffer.tostring(b) return 1
    elseif n=="VISE::_TEXT_SET" then G.words[a]=buffer.tostring(b) return 1
    elseif n=="VISE::_ITEM_INFO_PRELOAD" then G.preload[a]=(G.preload[a] or 0)+1 return 1 end error(n)
end
local cars
local function start(n,o)
    world(o) cars={}
    for i=1,n do
        local donor=0x100+i%4
        local row={model="m"..i,name="Car "..i,make="Make",short="Car",kit=0x90000000+i,donor=donor,item=0xA0000000+i,parts=donor}
        G.fees[donor],G.donor[row.item],G.variant[row.kit]=1000+donor,donor,donor
        table.insert(cars,{row=row,tick=SHOP({call=call,data={row}}).tick})
    end
end
local function run(s) for _=1,math.floor(s*60+.5) do G.time+=1/60 for _,c in ipairs(cars) do c.tick(1/60) end end end
local function known() local n=0 for _,c in ipairs(cars) do local o=c.row if G.variant[o.kit]==o.item and G.words[G.ui[o.item]]==o.name.."\0" and G.fees[o.item]==G.fees[o.donor] then n+=1 end end return n end
local function most() local m=0 for _,n in pairs(G.seconds) do m=math.max(m,n) end return m end
local function said(s) local n=0 for _,l in ipairs(G.log) do if string.find(l,s,1,true) then n+=1 end end return n end
local function fault() return said("unavailable")+said("no name on its card") end

start(5) run(10) check("the game has not read its catalogue: nobody asks",G.asks==0 and G.added==0 and said("made on its own")==0)
G.read=true run(5) check("five cars, all known, with their names and fees",known()==5 and said("Shops know")==5)
check("the list of names was not copied once",not G.copies and G.named==0) check("the price list was not looked at",G.looks==0)
check("asked at most once or twice in a second for all of them",most()<=2) check("shops never saw a car without name or price",G.early==0)
local once=true for _,c in ipairs(cars) do once=once and G.preload[c.row.item]==1 end check("each listed once for the next start",once)
local asks=G.asks run(600) check("ten minutes on foot: nothing asked",G.asks-asks<=3 and G.looks==0)
G.fees[cars[2].row.item],G.ui[cars[3].row.item]=nil,1 G.lit=false run(1) G.lit=true G.seconds={} run(8) check("a dark picture: what a list lost comes back",known()==5) check("and still about once in a second",most()<=2)
asks=G.asks G.riding=true run(5) check("into a car: looked at again",G.asks>asks)
for _,c in ipairs(cars) do G.variant[c.row.kit]=c.row.donor end G.riding=false run(5) check("the game read its catalogue again: all known again",known()==5 and said("Shops know")==10)
check("no fault",fault()==0)

start(64,{read=true}) run(6) check("64 cars at once: all known",known()==64 and G.early==0 and not G.copies) check("not one question for each",G.asks<=14)
start(3,{read=true,late=4}) run(12) check("the plugin is not ready at first: waited for",known()==3 and G.named==0 and said("made on its own")==0)
start(2,{read=true,ready=false}) run(4) G.ready=true run(4) check("VISE is not ready at first: asked again",known()==2 and G.named==0)
start(3,{read=true,broken={[0xA0000002]=true}}) run(30) check("one car the plugin cannot make: made the old way",known()==3 and G.named==1 and said("m2: no card from the plugin")==1 and said("made on its own")==1)
G.moved+=0x10000 G.fees[0xA0000002]=nil G.lit=false run(1) G.lit=true run(8) check("and its fees come back the old way",known()==3)
start(3,{read=true,answers=false}) run(7.5) check("no answer: seven times nothing happens",G.named==0) run(25) check("then the old way for all",known()==3 and G.named==3 and G.early==0) check("no fault",fault()==0)
start(1,{read=true,listens=false}) run(40) check("the record is never changed: given up",said("no answer from the plugin")==1 and fault()==0) asks=G.asks run(20) check("and nothing after",G.asks==asks)
start(1) for _,o in ipairs({false,"x",{},{items=5},{items="zz !"}}) do for _,f in ipairs(G.subs["cadillac_engine:shelved"]) do f(o) end end run(2) check("an odd answer: no fault",fault()==0)
if bad>0 then error("FAILED") end
print("ALL PASSED")
