-- CarBox: a phone app that sells modded cars and brings them to the player.
--
-- It arrives on the phone by itself at the start of chapter 4. What was bought lives in the
-- player's save. A car that was bought is called from its page, in any of its colours, as
-- often as the player likes: it is parked nearby, where nobody is looking.
--   words.luau      every text, 13 languages      cards.luau      the cars for sale
--   owned.luau      what was bought               valet.luau      brings a car, repairs it
--   glass.luau      drawing on the phone, keys    screens.luau    the pages
--   notify.luau     cards on the phone            pin.luau        the car on the map
--   desk.luau       free registration             story.luau      when the app arrives
-- The cars are mods of their own. Each brings its card, and this app finds it by itself.
if type(vise)~="table" then return end
local Core=require("@/core")
local Owned=require("@/owned")
local Cards=require("@/cards")
local Story=require("@/story")
local Valet=require("@/valet")
local Glass=require("@/glass")
local Screens=require("@/screens")
local Notify=require("@/notify")
local Desk=require("@/desk")
local call,say,log,word=Core.call,Core.say,Core.log,Core.word
local CHAPTER=4
local KEY="carbox"
local phone=vise.gameui.phone

local clock=0
-- The state in the loaded save. nil while it cannot be read, and then nothing is written.
local state,generation,dirty,retry,commit=nil,nil,false,-1,0
local function save()
    if not state then return false end
    local ok,done,why=pcall(vise.gameui.save_set,Owned.NAME,generation,Owned.write(state))
    if ok and done then dirty=false return true end
    if not dirty then say("not stored yet: "..tostring(if ok then why else done)) end
    dirty=true
    return false
end
-- The save is still the one we read. Asked again right before anything that counts.
local function same()
    local ok,gen,_,why=pcall(vise.gameui.save_get,Owned.NAME)
    return ok and gen==generation and why~="not_read"
end

local cards,known,cardsAt={},{},-100
local function refresh()
    if clock-cardsAt<3 then return end
    cardsAt=clock
    cards=Cards.all()
    -- Names stay known for the list of the owned ones even when a mod was taken out again.
    for _,c in ipairs(cards) do
        local at=nil
        for i,k in ipairs(known) do if k.model==c.model then at=i end end
        if at then known[at]=c else table.insert(known,c) end
    end
end

-- The tile on the home screen.
local tile={wait=0}
function tile.picture()
    tile.icon=tile.icon or vise.gameui.picture_load("@/assets/icon.png","carbox_icon")
    Notify.picture=tile.icon
    return tile.icon
end
function tile.show(dot)
    if tile.id then if dot~=nil and dot~=tile.dot then tile.dot=dot pcall(phone.app_dot,tile.id,dot) end return end
    if clock<tile.wait then return end
    tile.wait=clock+2
    if not tile.picture() then return end
    local id,why=phone.app_add(KEY,word("app"),tile.icon)
    if type(id)~="number" or id==0 then
        -- While the phone was not looked at yet VISE may say no for a moment.
        tile.refused=(tile.refused or 0)+1
        if tile.refused==5 then say("the app cannot be put on the phone: "..tostring(why)) end
        return
    end
    tile.id,tile.dot=id,nil
    log("tile "..id)
    if dot~=nil then tile.show(dot) end
end
function tile.hide()
    if tile.id then pcall(phone.app_remove,tile.id) end
    tile.id,tile.dot=nil,nil
end

-- The short buzz of a phone in a pocket: only if the phone's own card did not come.
local function buzz(shown)
    pcall(function()
        if vise.input.pad_connected() then call("PAD::SET_CONTROL_SHAKE","i32,i32,i32->",0,420,110) end
        if shown then return end
        local ped=call("PLAYER::PLAYER_PED_ID","->h")
        if ped==nil or not vise.native.handle_valid(ped) then return end
        local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",ped,true)
        vise.audio.play_at("@/assets/audio/phone-buzz.wav",x,y,z+.9,{volume=.7,near=12,far=30})
    end)
end

-- Paying. The car goes into the save first, then the money goes: both belong to the same
-- save, so loading an older one gives back both. Without the money there is no car.
local function balance()
    local ok,n=pcall(call,"VISE::_GET_BANK_BALANCE","u32->i64",0)
    n=if ok then tonumber(n) else nil
    return if n and n>=0 then n else nil
end
local function buy(card,look)
    if not Core.free() then Screens.say(word("mission")) return false end
    local have=balance()
    if not have or dirty or not state or not same() then Screens.say(word("later")) return false end
    if have<card.price then Screens.say(word("poor")) return false end
    local o=Owned.add(state,card.model,card.price,if look then look.id else nil)
    if not o then Screens.say(word("later")) return false end
    local paid=0
    if save() then
        if card.price==0 then say(card.model.." bought for nothing"..(if look then ", "..look.id else "")) return true end
        Desk.pause()
        local ok,n=pcall(call,"VISE::_BANK_DEBIT","i64->i64",card.price)
        paid=if ok then tonumber(n) or -1 else -1
        if paid==card.price then
            say(string.format("%s bought for %s%s",card.model,Core.money(card.price),if look then ", "..look.id else ""))
            return true
        end
        say("the bank said "..tostring(n))
    else paid=-1 end
    Owned.drop(state,o)
    save()
    Screens.say(word(if paid==0 then "poor" else "later"))
    return false
end

-- Calling a car that was bought. The colour it comes in is the one its page shows the next time.
local app=nil
local hooks={}
function hooks.done(what,card)
    local text=if what=="near" or what=="fixed" then word(what,card.name) else word(what)
    if app then Screens.say(text,what=="near" or what=="fixed") else Notify.send(text,buzz) end
end
local function summon(card,look)
    if not Core.free() then Screens.say(word("mission")) return end
    local o=state and same() and Owned.find(state,card.model)
    if not o then Screens.say(word("later")) return end
    if not Valet.call(card,look,hooks) then return end
    if look and o.look~=look.id then o.look=look.id save() end
end

-- The open app.
local function close(why)
    if not app then return end
    Glass.close()
    if tile.id then pcall(phone.overlay_set,tile.id,false) end
    app=nil
    log("closed, "..why)
end
local function open()
    if not phone.overlay_set(tile.id,true,word("app")) then return end
    app={since=clock}
    cardsAt=-100
    Glass.open(KEY)
    Glass.release()
    Screens.open(not state.opened)
    tile.show(false)
    if not state.opened then state.opened=true save() end
    log("opened")
end
local function model()
    local now,h,n=Core.minutes()
    if app.balanceAt==nil or clock-app.balanceAt>1 then app.balanceAt,app.balance=clock,balance() end
    return {cards=cards,known=known,owned=state,coming=Valet.busy(),clock=if now then string.format("%02d:%02d",h,n) else nil,
        balance=app.balance,buy=function(c,l) local ok=buy(c,l) app.balanceAt=nil return ok end,call=summon,
        close=function() app.leave=true end}
end
local function run(dt)
    if not app then
        Glass.settle(dt)
        if not tile.id then return end
        local id,why=phone.app_poll(tile.id)
        if id==tile.id then open() elseif why=="not_found" then tile.id=nil end
        if not app then return end
    elseif phone.app_poll(tile.id)==tile.id then
        -- It should not hear anything (Glass.block). Harmless, but good to know.
        app.again=(app.again or 0)+1
        if app.again==1 then log("the home screen still hears the confirm button") end
    end
    local s=phone.screen_state()
    if not s or not s.home_active or s.overlay_token~=tile.id then return close("the phone was put away") end
    if Glass.fault then
        say("the page cannot be shown: "..Glass.fault)
        Notify.send(word("later"))
        return close("no picture")
    end
    -- phone-canvas.asi answers within two seconds, or it is not there.
    if not Glass.shown and clock-app.since>4 then Glass.fault="no answer from phone-canvas.asi" return end
    Glass.block()
    local m=model()
    Screens.tick(m,Glass.buttons(),dt)
    if app.leave then return close("by the player") end
    local page,tag=Screens.draw(m)
    Glass.show(page,tag,dt)
end

-- Jason and Lucia have a phone each, and VISE draws the tile only while the game fills the
-- icons of one of them. So the tile is registered anew for whoever is played now, and once more when the icons
-- stay unfinished. What VISE says about it goes to the log.
local watch={}
function watch.step(ped,dt)
    if not tile.id then return end
    local ok,s=pcall(phone.screen_state)
    if not ok or type(s)~="table" then return end
    if not s.home_active then
        watch.seen,watch.open=nil,0
        local who=ped and call("ENTITY::GET_ENTITY_MODEL","h->u64",ped)
        if who and who~=watch.who then
            local first=watch.who==nil
            watch.who=who
            if not first then
                local dot=tile.dot
                tile.hide()
                tile.wait=0
                tile.show(dot)
                log("another phone, the app is put on it")
            end
        end
        return
    end
    watch.open=(watch.open or 0)+dt
    if watch.open<1.5 or watch.seen then return end
    local id,why=phone.app_poll(tile.id)
    if id==tile.id then return open() end
    if why=="unavailable" then
        watch.seen=true
        if not watch.off then watch.off=true say("VISE has switched off the apps on the phone for this session, a restart brings them back") end
    elseif s.home_fill_active and not s.native_overlay_busy then
        -- The icons were cleared and never finished: adding the app again draws it now.
        watch.seen=true
        pcall(phone.app_add,KEY,word("app"),tile.icon)
        log("the icons were not finished, the app is added again")
    else watch.seen=true end
end

local installAt=nil
Desk.registered=Valet.release
local function forget(why)
    close(why)
    Valet.forget()
    Story.reset()
    Notify.clear()
    pcall(Desk.forget)
    installAt=nil
end
-- True while the loaded save is known.
local function follow(dt)
    local ok,gen,text,why=pcall(vise.gameui.save_get,Owned.NAME)
    if not ok or type(gen)~="number" or gen<0 then return false end
    if gen~=generation or (state==nil and why~="not_read" and retry~=gen) then
        if generation~=nil then forget("another save") end
        generation,dirty=gen,false
        if why=="not_read" then state=nil return false end
        local moved=false
        retry=gen
        if text==nil or text=="" then
            text=Core.inherited(Owned.NAME,gen)
            if text==nil then state=nil say("the cars of BoxCar in this save cannot be read, waiting for the next load") tile.hide() return false end
            moved=text~=""
        end
        state=Owned.read(text)
        if not state then say("the state in this save is not readable, left alone") tile.hide() return false end
        log(string.format("save %d installed=%s cars=%d",gen,tostring(state.installed),#state.list))
        if not state.installed then tile.hide() end
        if moved then log("cars taken over from BoxCar") dirty,commit=true,0 end
    end
    if not state or why=="not_read" then return false end
    if dirty then commit-=dt if commit<=0 then commit=1 save() end end
    return true
end
local function install()
    if not installAt then
        installAt=clock+12
        tile.picture()
        Notify.send(word("downloading",word("app")),buzz)
        log("downloading")
    elseif clock>=installAt then
        installAt=nil
        state.installed=true
        save()
        Notify.send(word("installed",word("app")),buzz)
        log("installed")
    end
end
-- Registration only touches words and money. A fault there ends it and leaves the app alone.
local function desk(ped,dt)
    if Desk.off then return end
    local ok,why=pcall(Desk.tick,ped,function(hash)
        refresh()
        for _,c in ipairs(cards) do if c.registration=="free" and string.lower(tostring(vise.mm3_64(c.model)))==string.lower(tostring(hash)) then return true end end
        return false
    end,dt)
    if ok then return end
    Desk.off=true
    pcall(Desk.leave)
    say("registration is not free this time: "..tostring(why))
end
local function step(dt)
    clock+=dt
    Core.language()
    local readable=follow(dt)
    local ped=call("PLAYER::PLAYER_PED_ID","->h")
    if ped~=nil and (not vise.native.handle_valid(ped) or not call("ENTITY::DOES_ENTITY_EXIST","h->b",ped) or call("ENTITY::IS_ENTITY_DEAD","h->b",ped)) then ped=nil end
    if not readable then return end
    desk(ped,dt)
    if not state.installed then
        Notify.tick(dt)
        if ped and (installAt or Story.reached(CHAPTER,dt)) then install() end
        return
    end
    tile.show(if tile.dot==nil then not state.opened else nil)
    if not app then watch.step(ped,dt) end
    if ped then Notify.tick(dt) end
    if app then refresh() end
    Valet.tick(ped,dt)
    run(dt)
end
local broken=0
vise.on_tick(function(dt)
    if not vise.native.available() or broken>=3 then return end
    local ok,why=pcall(step,dt)
    if ok then return end
    broken+=1
    say("error "..tostring(why))
    pcall(close,"an error")
    pcall(Valet.forget)
    if broken>=3 then pcall(function() Notify.clear() Notify.send(word("failed")) Notify.tick(0) end) end
end)
vise.on_unload(function(reason)
    if reason=="shutdown" or not vise.native.available() then return end
    pcall(close,"unload")
    pcall(tile.hide)
    pcall(Desk.leave)
    pcall(Valet.unload)
end)
log("ready")
