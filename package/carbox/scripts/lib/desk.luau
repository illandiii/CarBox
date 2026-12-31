-- Registering a car from the app costs nothing. The shop (Pay 'n' Spray) knows nothing of
-- that: it asks for its own fee and keeps the books of registered cars, so it has to do its
-- work. What it took goes back the same way a moment later, to the wallet or to the bank.
-- Only for cars whose card says registration="free". Repairs and paint are paid as usual.
local Core=require("@/core")
local Notify=require("@/notify")
local call,log,word=Core.call,Core.log,Core.word
-- D.registered(car) is called for a car that was registered just now.
local D={}
local WALLET,BANK=0x96F2DE61,0x545AA73A
-- The shop's own words for registering, and for repairing and registering in one.
local ROWS={0xC54DE3F2,0x3153EB10,0xAF278D96}
-- Every shop that registers cars.
local SHOPS={{-638,-253,6},{-5745,6643,14},{-1834,357,3},{-2494,-6037,7},{-4202,-258,11},{-6307,-669,7},{1480,2145,7},{317,3758,3},{-1083,6519,28},{-441,1750,2},
    {1832,916,4},{-1129,1209,4},{-1572,-1625,4},{-6432,-6283,2},{-6578,3906,7},{-2957,-3443,10},{-2700,4015,25},{-4984,-3438,4},{125,289,2}}
-- Metres: where the words change, and where money that goes is the shop's.
local NEAR,INSIDE=160,60
-- A fee is more than any paint or repair, and less than a car.
local LEAST,MOST=2000,200000
local clock,wait=0,0
local set={}
local function text(s)
    local b=buffer.create(#s+1)
    buffer.writestring(b,0,s)
    return b
end
local function money(which)
    local n=call("VISE::_ADD_CASH","u32,i64->i64",which,0)
    return if type(n)=="number" and n>=0 then n else nil
end
local function words(on)
    if not on then
        for label in pairs(set) do pcall(call,"VISE::_CLEAR_TEXT_LABEL","u32->b",label) end
        table.clear(set)
        return
    end
    if next(set) then return end
    local shown=0
    for _,label in ipairs(ROWS) do
        -- Words outlive a reloaded script, so the game's own are read again.
        pcall(call,"VISE::_CLEAR_TEXT_LABEL","u32->b",label)
        local b=buffer.create(256)
        local n=call("VISE::_GET_TEXT_LABEL","u32,buf,i32->i32",label,b,256)
        if type(n)=="number" and n>0 and n<=120 then
            if call("VISE::_SET_TEXT_LABEL","u32,buf->b",label,text(buffer.readstring(b,0,n).." ("..word("refund")..")"))==true then shown+=1 end
            set[label]=true
        end
    end
    log("registration is free here, rows="..shown.."/"..#ROWS)
end
-- Gives back what is owed. The bank can be busy, so it is asked again for a while.
local function pay()
    local o=D.owed
    if not o or clock<o.at then return end
    o.at=clock+1
    if o.wallet>0 then
        local ok,n=pcall(call,"VISE::_ADD_CASH","u32,i64->i64",WALLET,o.wallet)
        if ok and type(n)=="number" and n>=o.wallet then o.wallet=0 end
    end
    if o.bank>0 then
        local ok,n=pcall(call,"VISE::_BANK_CREDIT","i64->i64",o.bank)
        n=if ok then tonumber(n) or -1 else -1
        if n>0 then o.bank-=math.min(n,o.bank) end
        -- A full or closed account: cash is as good.
        if o.bank>0 and (n==0 or clock>o.start+20) then o.wallet+=o.bank o.bank=0 end
    end
    if o.wallet+o.bank==0 then
        D.owed=nil
        log("registration fee given back: "..Core.money(o.all))
        Notify.send(word("refunded",Core.money(o.all)))
    elseif clock>o.start+60 then
        D.owed=nil
        Core.say("registration fee not given back: "..Core.money(o.wallet+o.bank))
    end
end
function D.leave()
    words(false)
    if D.near then D.near=nil log("left the shop") end
    D.wallet,D.bank,D.took=nil,nil,nil
end
-- Another save: nothing seen before counts.
function D.forget() D.leave() D.owed,D.deaf=nil,nil end
-- The app itself takes money now. That is not the shop.
function D.pause() D.deaf=clock+10 end
local function watch(car)
    local a,b=money(WALLET),money(BANK)
    if not a or not b then D.wallet,D.bank=nil,nil return end
    local wa,wb=D.wallet,D.bank
    D.wallet,D.bank=a,b
    if D.deaf and clock<D.deaf then D.took=nil return end
    if wa and wb and not D.owed then
        local x,y=math.max(0,wa-a),math.max(0,wb-b)
        if x+y>0 and call("ENTITY::GET_ENTITY_SPEED","h->f32",car)<1 then
            local t=D.took or {wallet=0,bank=0,start=clock}
            t.wallet+=x t.bank+=y
            D.took=t
        end
    end
    -- A moment, so that a fee paid from both pockets is seen as one.
    local t=D.took
    if not t or clock<t.start+1.5 then return end
    D.took=nil
    local all=t.wallet+t.bank
    log("the shop took "..Core.money(all))
    if all<LEAST or all>MOST then return end
    D.owed={wallet=t.wallet,bank=t.bank,all=all,start=clock,at=clock}
    if D.registered then D.registered(car) end
end
-- `free(hash)` says whether the car with this model is registered for nothing.
function D.tick(ped,free,dt)
    clock+=dt
    wait-=dt
    if wait>0 then return end
    wait=.25
    pay()
    local car=nil
    if ped and call("PED::IS_PED_IN_ANY_VEHICLE","h,b,b,b->b",ped,false,false,false) then
        car=call("PED::GET_VEHICLE_PED_IS_USING","h,b->h",ped,false)
        if car==nil or not vise.native.handle_valid(car) then car=nil end
    end
    if not car then return D.leave() end
    local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",car,true)
    if not (Core.finite(x) and Core.finite(y) and Core.finite(z)) then return end
    local near,far=nil,0
    for i,p in ipairs(SHOPS) do
        local d=(x-p[1])^2+(y-p[2])^2
        if math.abs(z-p[3])<35 and d<NEAR*NEAR then near,far=i,d break end
    end
    if not near or not free(call("ENTITY::GET_ENTITY_MODEL","h->u64",car)) then return D.leave() end
    if D.near~=near then D.leave() D.near=near log("shop "..near) end
    words(true)
    if far<INSIDE*INSIDE then watch(car) else D.wallet,D.bank,D.took=nil,nil,nil end
end
return D
