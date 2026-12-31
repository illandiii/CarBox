-- 2023 Cadillac V-Series R | VISE 0.9.5 | Story mode, build 1.0.2.1
-- Spawned and managed via CarBox. No traffic rules, automatic warps or deletions.
-- Registering the car costs $100,000. What was paid is kept in the story save.
local model = vise.mm3_64("cadvsr23")
local control = vise.mm3_64("phoenix")
local key = "F3"
local call = vise.native.call
local function log(s)
    vise.log("[cadvsr23] " .. s)
end
-- Lines that are only there to find faults. Off for a release.
local debug = false
local function debugLog(s)
    if debug then log(s) end
end
local function notice(s)
    log(s)
    pcall(function()
        if type(vise.gameui) == "table" and vise.gameui.available() then
            vise.gameui.notice("tip", "", s, nil, 4)
        end
    end)
end
local function matches(hash)
    return type(hash) == "string" and string.lower(hash) == "0x13d96d832328e7ba" -- vise-validate: model-hash
end
if not matches(model) then
    log("Wrong model key. Script disabled.")
    return
end

local phase = "idle"
local previous = ""
local ready = false
local requested = false
local elapsed = 0
local poll = 0
local retry = 0
local cooldown = 0
local seated = false
local rolling = false
local stopped = false
local occupiedCar = nil
local driver = false
local soundId = nil
local soundSamples = 0
local soundFailed = false
local rpmNote = false
-- The game itself plays the Thrax engine for this car: its vehicle record names it.
-- The start, the V8 loops and the shift below stay off, and with them the wait for the
-- electric start. Set this to true to hear them again on top of the game's engine.
local ownSound = false
local voiceNote = false
-- The idle loop is a race car at idle. The other three are the real V-Series.R. The mixer plays a closed throttle at a
-- quarter of this volume, so it also sets how loud the idle is.
local engineOptions = { loops = {}, volume = 0.85 }
-- The one-shots are owned by this script just like the loop mixer.
-- Use play_at so a menu, vehicle swap or unload can stop every voice.
local shot = nil
local ignitionDone = false
-- Legacy custom start timing (unused: game engine voice is used).
-- Commit the RPM bank exactly as its matching tail starts, never at the
-- beginning of the electrical section. Advance on game ticks only.
local catchAt = 163200/48000
local bindAt = 201600/48000
local launchLength = 220800/48000
-- The car waits for its engine. While the start plays, throttle and brake (which is
-- also reverse) are blocked afresh on every tick. Nothing is frozen, so if this script
-- stops for any reason the pedals work again on the next tick. Steering, handbrake,
-- camera, pause and getting out stay free.
local freeAt = 208800/48000
local hold = nil
local holdFailed = false
local holdPedals = {"INPUT_VEH_ACCELERATE","INPUT_VEH_BRAKE"}
local function endHold(why)
    if not hold then return end
    local h = hold
    hold = nil
    log(string.format("Start hold over at %.2f s, %s",h.elapsed,why))
end
local checkingIgnition = 0
local lastRPM, lastSpeed, olderRPM = nil, nil, nil
local shiftCooldown = 0
local shotFailed = false
local shiftReported = false
local function stopShot()
    if not shot then return end
    local id = shot.id
    if shot.start then endHold("start sound stopped") end
    shot = nil
    pcall(function() vise.audio.stop(id) end)
end
local function startShot(car,starting)
    local api=vise.audio
    if shot or shotFailed or type(api.play_at)~="function" or type(api.stop)~="function"
        or type(api.move)~="function" then return end
    local ok,id=pcall(function()
        local x,y,z=call("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS","h,v3->v3",car,0,-.927,.157)
        local file=nil if not file then return end
        return api.play_at(file,x,y,z,{near=12,far=160,volume=if starting then .85 else .6})
    end)
    if ok and type(id)=="number" and id>0 then
        shot={id=id,car=car,elapsed=0,start=starting,duration=if starting then launchLength else .18}
        if starting then
            log(string.format("Electric start, V8 catch %.2f s, live blend %.2f s",catchAt,bindAt))
            if not holdFailed then hold={car=car,elapsed=0,running=0} end
        elseif not shiftReported then
            shiftReported=true
            log("First upshift voice started")
        end
    else
        shotFailed=true
        log("Transient audio unavailable. Keeping RPM mixer.")
    end
end
-- The language the game is played in. Another one means that its words are read again.
local speech={codes={[0x08659ED8]="en",[0x16E0B732]="it",[0xAA176149]="fr",[0x64CB58DA]="de",[0xC15B10C4]="es",[0xA39448F0]="es",[0xBCC4F740]="pt",
    [0x0FFE1DB5]="pl",[0xCF079985]="ru",[0x8CC421EB]="ja",[0x05EB1317]="ko",[0xB45136C5]="zhs",[0x1A5A8ADA]="zht"},
    }
function speech.check()
    local ok,code=pcall(call,"LOCALIZATION::GET_CURRENT_LANGUAGE","->u32")
    local name=ok and type(code)=="number" and speech.codes[code%0x100000000] or "en"
    if speech.name==name then return end
    -- Another language: the game's own words are read again.
    if speech.name and speech.changed then speech.changed() end
    speech.name=name
    debugLog("Language of the game "..(if ok and type(code)=="number" then string.format("%08X",code%0x100000000) else "not readable").." = "..name)
end
-- The Thrax voice, 3 dB louder, with the pops the game itself plays and without the valve of
-- the Thrax's four turbos, which hissed each time the foot came off. All of it comes from
-- plugins/cadillac-engine.asi. "loud" is sent on every frame, because the game moves the
-- volume back to its own. The plugin only ever writes that one fixed number: 2.2.0 and
-- 2.2.1 added to the number that was there, and it went up until it was deafening. Once
-- nobody asks any more, the game's own volume is back within a moment.
-- Up to 2.7.0 a few "backfire" events followed each time the foot came off. Recorded, they
-- are the mechanical noise: clusters of metallic ticks between 2 and 8 kHz, on the game's
-- own Thrax just the same. Without them the car sounds like the Thrax, on the same base.
-- For tests, F10 goes through three sounds: 1 is the normal one, 2 adds the crackle the
-- game has of its own (2.1.0 had it, and it may bring other noises), 3 is the old one.
local voice={pops=0x9D36F59D,kind=1,ask=0,top=6800,pulled=0,rest=0}
function voice.tell(what)
    local ok,why=pcall(vise.events.emit,"cadillac_engine:"..what,{car=voice.hex})
    if not ok and not voice.mute then
        voice.mute=true
        log("Engine plugin not reached: "..tostring(why))
    end
end
function voice.crackle(on)
    if voice.plain then return end
    local ok,why=pcall(call,"AUDIO::_SET_AUDIO_VARIABLE_ON_ENTITY","h,u32,f32->",voice.car,voice.pops,if on then 1 else 0)
    voice.crackling=on
    if not ok then
        voice.plain=true
        log("The game's crackle is not available: "..tostring(why))
    end
end
function voice.on(car)
    if voice.car==car then return end
    voice.car,voice.ask,voice.burst,voice.crackling=car,0,nil,false
    voice.hex=string.gsub(car,".",function(c) return string.format("%02x",string.byte(c)) end)
    if not voice.noted then
        voice.noted=true
        log("Engine sound "..voice.kind..", 3 dB over the game's own volume")
    end
end
function voice.choose()
    voice.kind=voice.kind%3+1
    voice.burst=nil
    speech.check()
    local it=speech.name=="it"
    local names=if it then {"motore con gli scoppi suoi","anche gli scoppiettii del gioco, come nella 2.1.0","quello vecchio, con i ticchettii"}
        else {"engine with its own pops","the game's own crackle as well, as in 2.1.0","the old one, with the ticks"}
    log("Sound "..voice.kind.." chosen")
    notice(string.format("%s %d: %s",if it then "Suono" else "Sound",voice.kind,names[voice.kind]))
end
-- For tests: which sound parts hang on this car, on the Thrax that lends its voice and on
-- the Phoenix it is built on. The plugin only reads them, once per kind of car and session.
voice.listed={}
voice.others={thrax=vise.mm3_64("thrax"),phoenix=vise.mm3_64("phoenix")}
function voice.list(car,name)
    if not debug or voice.listed[name] then return end
    voice.listed[name]=true
    local hex=string.gsub(car,".",function(c) return string.format("%02x",string.byte(c)) end)
    pcall(vise.events.emit,"cadillac_engine:parts",{car=hex,name=name})
end
function voice.other(car)
    if not debug or not car or not vise.native.handle_valid(car) then return end
    if voice.guest~=car then voice.guest,voice.since=car,0 end
    voice.since+=1
    -- A few looks later its engine is running and has its sounds.
    if voice.since~=8 then return end
    local model=call("ENTITY::GET_ENTITY_MODEL","h->u64",car)
    for name,key in pairs(voice.others) do
        if model==key then voice.list(car,name) return end
    end
end
function voice.off()
    if voice.car then
        if voice.crackling and vise.native.handle_valid(voice.car) and call("ENTITY::DOES_ENTITY_EXIST","h->b",voice.car) then voice.crackle(false) end
    end
    voice.car,voice.burst=nil,nil
end
-- The game answers a closed throttle with one crack of its own. Sound 3 sends the old
-- backfires after it, at uneven moments, until the revs or the foot say stop.
function voice.step(dt)
    voice.ask-=dt
    voice.rest-=dt
    voice.pulled-=dt
    local car=voice.car
    if not car then return end
    voice.look=(voice.look or 0)-dt
    if voice.look<=0 then
        voice.look=1
        if not vise.native.handle_valid(car) or not call("ENTITY::DOES_ENTITY_EXIST","h->b",car) then voice.car,voice.burst=nil,nil return end
    end
    voice.tell("loud")
    if driver and debug then
        voice.seat=(voice.seat or 0)+dt
        if voice.seat>4 then voice.list(car,"cadvsr23") end
    end
    if not driver then return end
    if debug and vise.input.just_pressed("F10") then voice.choose() end
    -- Asked again now and then, for a new voice.
    if voice.kind==2 and voice.ask<=0 then voice.ask=1 voice.crackle(true)
    elseif voice.kind~=2 and voice.crackling then voice.crackle(false) end
    if voice.deaf or voice.kind~=3 then return end
    local ok,pedal=pcall(call,"PAD::GET_CONTROL_NORMAL","i32,u32->f32",0,vise.joaat("INPUT_VEH_ACCELERATE"))
    local read,rpm=pcall(call,"VEHICLE::GET_VEHICLE_ENVEFF_SCALE","h->f32",car)
    if not ok or not read or type(pedal)~="number" or pedal~=pedal or type(rpm)~="number" or rpm~=rpm then
        voice.deaf=true
        log("Backfires off, revs or throttle not readable")
        return
    end
    if rpm<420 or rpm>11500 then voice.burst=nil return end
    voice.top=math.max(voice.top,rpm)
    local revs=rpm/voice.top
    if pedal>.35 then
        voice.burst=nil
        if revs>.62 then voice.pulled=.25 end
    elseif pedal<.1 and voice.pulled>0 and voice.rest<=0 then
        voice.pulled,voice.rest=0,.7
        voice.burst={left=math.random(2,3)+(if revs>.85 then 1 else 0),wait=.09+.08*math.random()}
        if not voice.heard then
            voice.heard=true
            log(string.format("First lift-off rpm=%.0f of %.0f, backfires=%d",rpm,voice.top,voice.burst.left))
        end
    end
    local b=voice.burst
    if not b then return end
    b.wait-=dt
    if b.wait>0 then return end
    if revs<.4 then voice.burst=nil return end
    voice.tell("pop")
    b.left-=1
    b.wait=.08+.17*math.random()
    if b.left<=0 then voice.burst=nil end
end
local function stopSound()
    voice.burst=nil
    stopShot()
    lastRPM,lastSpeed,olderRPM=nil,nil,nil
    shiftCooldown=0
    soundSamples = 0
    if soundId then
        local id = soundId
        soundId = nil
        pcall(function() vise.audio.engine_unbind(id) end)
        log("V8 layer stopped")
    end
end
local function sound(car, running)
    if not running then stopSound() ignitionDone=false return end
    if not ownSound then
        if not voiceNote then
            voiceNote=true
            log("Engine voice from the game: thrax")
        end
        voice.on(car)
        return
    end
    if soundFailed then return end
    if type(vise.audio) ~= "table" or type(vise.audio.engine_bind) ~= "function"
        or type(vise.audio.engine_unbind) ~= "function" then
        soundFailed = true
        log("Engine mixer unavailable. Using donor audio.")
        return
    end
    -- VISE 0.9.5 uses this signal directly in engine_audio.cpp. A profile
    -- returning a normalised value or an unrelated signal must stay silent.
    local ok,rpm = pcall(call, "VEHICLE::GET_VEHICLE_ENVEFF_SCALE", "h->f32", car)
    if not ok or type(rpm) ~= "number" or rpm ~= rpm or rpm < 420 or rpm > 11500 then
        stopSound()
        if not rpmNote then
            rpmNote = true
            log("No usable RPM. Using donor audio. Reading " .. tostring(rpm))
        end
        return
    end
    local speed=call("ENTITY::GET_ENTITY_SPEED","h->f32",car)
    if type(speed)~="number" or speed~=speed or speed<0 or speed>200 then return end
    if soundId then
        -- A shift needs a distinct RPM fall while still pulling, with no
        -- corresponding loss of road speed. Never fire on braking or blips.
        local peak=math.max(lastRPM or 0,olderRPM or 0)
        if lastRPM and lastSpeed and shiftCooldown<=0 and not shot and speed>9
            and speed>=lastSpeed-.06 and speed<lastSpeed+5
            and peak>=3600 and rpm>peak*.49 and rpm<peak*.865 and rpm<lastRPM then
            local okPedal,pedal=pcall(call,"PAD::GET_CONTROL_NORMAL","i32,u32->f32",0,vise.joaat("INPUT_VEH_ACCELERATE"))
            local okBrake,braking=pcall(call,"VEHICLE::_GET_LIGHTS_STATE","h,u32->b",car,0x6D5BC0DC)
            if okPedal and type(pedal)=="number" and pedal>.31 and okBrake and braking==false
                and call("VEHICLE::IS_VEHICLE_ON_ALL_WHEELS","h->b",car) then
                startShot(car,false)
                shiftCooldown=.52
            end
        end
        olderRPM=if shiftCooldown<=0 and lastSpeed and speed>=lastSpeed-.06 then lastRPM else nil
        lastRPM,lastSpeed=rpm,speed
        return
    end
    if not ignitionDone then
        ignitionDone=true
        -- Fire on the first plausible stationary ignition. A hot join at
        -- speed gets only the live bank. Never restart on a menu resume.
        if speed<1.6 and rpm<2800 then startShot(car,true) end
    end
    soundSamples += 1
    if soundSamples<2 or (shot and shot.start and shot.elapsed+1e-6<bindAt) then return end
    lastRPM,lastSpeed=rpm,speed
    local success,id = pcall(vise.audio.engine_bind,car,engineOptions)
    if success and type(id) == "number" and id > 0 then
        soundId = id
        log("V8 layer active at RPM " .. tostring(rpm))
        if shot and shot.start then
            log(string.format("Hybrid handoff at %.3f s",shot.elapsed))
        end
    else
        soundFailed = true
        log("V8 layer unavailable. Using donor audio.")
    end
end
local function keepHold(dt)
    local h = hold
    if not h then return end
    -- The first tick is the one that started the voice.
    if h.begun then
        h.elapsed+=dt
        h.running=if shot and shot.start then shot.elapsed else 0
    end
    h.begun=true
    local why=nil
    if not shot or not shot.start or shot.car~=h.car then why="start sound stopped"
    elseif not driver or occupiedCar~=h.car then why="not in the driver seat"
    elseif h.running+1e-6>=freeAt then why="V8 running"
    elseif h.elapsed>freeAt+.75 then why="time limit" end
    if not why then
        for _,name in holdPedals do
            local ok=pcall(call,"PAD::DISABLE_CONTROL_ACTION","i32,u32,b->",0,vise.joaat(name),true)
            if not ok then
                holdFailed=true
                why="pedals cannot be blocked"
                break
            end
        end
    end
    if why then endHold(why) end
end
local function resetSeat()
    stopSound()
    ignitionDone=false
    shotFailed=false
    shiftReported=false
    occupiedCar = nil
    driver = false
    seated = false
    rolling = false
    rpmNote = false
    soundFailed = false
end
local function release()
    if requested then
        requested = false
        pcall(call, "STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED", "u64->", model)
    end
    elapsed = 0
    phase = "idle"
end
local function inspect()
    if not call("STREAMING::IS_MODEL_VALID", "u64->b", control) then
        return "Stock registry pending",false
    end
    local valid = call("STREAMING::IS_MODEL_VALID", "u64->b", model)
    local vehicle = valid and call("STREAMING::IS_MODEL_A_VEHICLE", "u64->b", model) or false
    return "phoenix=true valid=" .. tostring(valid) .. " vehicle=" .. tostring(vehicle), valid and vehicle
end
local function player()
    local ped = call("PLAYER::PLAYER_PED_ID", "->h")
    if not vise.native.handle_valid(ped) or not call("ENTITY::DOES_ENTITY_EXIST", "h->b", ped)
        or call("ENTITY::IS_ENTITY_DEAD", "h->b", ped) then
        return nil
    end
    return ped
end
local function riding(ped)
    return call("PED::IS_PED_IN_ANY_VEHICLE", "h,b,b,b->b", ped, true, false, false)
end
local nearCar = nil
local scan = 0
local scanLeft = 0
local keep = 0
local movingGrace = 0
local sample = 0
local onBoard = false
local gates = {}
local assistFailed = false
local nextSnapshot = 0
local captured = {}
local lastClock = nil
local pauseGrace = 0
local suspended = false
local function finite(n)
    return type(n) == "number" and n == n and math.abs(n) < 100000
end
local function isOurs(car)
    return car ~= nil and vise.native.handle_valid(car)
        and call("ENTITY::DOES_ENTITY_EXIST", "h->b", car)
        and call("ENTITY::IS_ENTITY_A_VEHICLE", "h->b", car)
        and matches(call("ENTITY::GET_ENTITY_MODEL", "h->u64", car))
end
-- WAiNK card in story 1.0.2.1. The game builds each price row from a label and
-- a separate "~1$~" amount, read from the donor's catalogue item. While this
-- car is in the viewfinder, show its own values in the labels and leave the
-- donor amounts blank. The game's words return as soon as the view moves away.
-- No calls to the shop, wallet, save system or registration scripts.
local card={year=2023,name="Cadillac V-Series R",sell=0,registration=0}
local sellRow,cargoRow,regRow=0x11F329CB,0x24E6174D,0xC54DE3F2
local amounts={0x381448CE,0xF245DD5E}
local phoneView={probeWait=0,delay=0,elapsed=0,scanned=false,blocked=false,words={},set={},started=false}
local function dollars(n)
    local text=tostring(math.floor(n))
    while true do
        local more,count=string.gsub(text,"^(%d+)(%d%d%d)","%1,%2")
        text=more
        if count==0 then return "$"..text end
    end
end
local function setWords(label,text)
    local b=buffer.create(#text+1)
    buffer.writestring(b,0,text)
    if call("VISE::_SET_TEXT_LABEL","u32,buf->b",label,b)~=true then return false end
    phoneView.set[label]=true
    return true
end
local function clearWords()
    for label in pairs(phoneView.set) do
        pcall(call,"VISE::_CLEAR_TEXT_LABEL","u32->b",label)
    end
    table.clear(phoneView.set)
end
local function gameWords(label)
    local known=phoneView.words[label]
    if known then return known end
    local b=buffer.create(256)
    local n=call("VISE::_GET_TEXT_LABEL","u32,buf,i32->i32",label,b,256)
    if type(n)~="number" or n<1 or n>120 then return nil end
    local text=buffer.readstring(b,0,n)
    phoneView.words[label]=text
    return text
end
local function resetPhone()
    clearWords()
    phoneView.car=nil
    phoneView.scanned=false
    phoneView.elapsed=0
end
local function releasePhone()
    resetPhone()
    local v=phoneView
    if v.sale then pcall(v.phone.label_watch,sellRow,false) end
    if v.cost then pcall(v.phone.label_watch,regRow,false) end
    v.sale,v.cost,v.phone=nil,nil,nil
end
local function centre(car)
    if not call("ENTITY::IS_ENTITY_ON_SCREEN","h->b",car) then return nil end
    local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",car,true)
    if not (finite(x) and finite(y) and finite(z)) then return nil end
    local a,b=buffer.create(8),buffer.create(8)
    if not call("GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD","v3,buf,buf->b",x,y,z+.14,a,b) then return nil end
    local u,w=buffer.readf32(a,0),buffer.readf32(b,0)
    if not (finite(u) and finite(w)) then return nil end
    return math.abs(u-.5),math.abs(w-.5)
end
-- GET_CLOSEST_VEHICLE can return the Cadillac for both searches even if a
-- different car is under WAiNK's reticle. Only a confirmed vehicle hit can
-- veto the existing screen-space selection. No ray when the phone is closed.
local function aimBlocked(ped,car)
    local x,y,z=call("CAMERA::GET_GAMEPLAY_CAM_COORD","->v3")
    local pitch,_,yaw=call("CAMERA::GET_GAMEPLAY_CAM_ROT","i32->v3",2)
    if not (finite(x) and finite(y) and finite(z) and finite(pitch) and finite(yaw)) then return false end
    local horizontal=24*math.cos(pitch)
    local id=call("SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE","v3,v3,i32,h,i32->i32",
        x,y,z,x-horizontal*math.sin(yaw),y+horizontal*math.cos(yaw),z+24*math.sin(pitch),83,ped,4)
    if not id or id==0 then return false end
    local hit,at,norm,handle=buffer.create(16),buffer.create(32),buffer.create(32),buffer.create(32)
    if call("SHAPETEST::GET_SHAPE_TEST_RESULT","i32,buf,buf,buf,buf,b->i32",id,hit,at,norm,handle,false)~=2
        or buffer.readu8(hit,0)==0 then return false end
    local target=buffer.readstring(handle,0,16)
    return target~=car and vise.native.handle_valid(target) and call("ENTITY::DOES_ENTITY_EXIST","h->b",target)
        and call("ENTITY::IS_ENTITY_A_VEHICLE","h->b",target)
        and not matches(call("ENTITY::GET_ENTITY_MODEL","h->u64",target))
end
-- The game's search for "any car near here" also looks at cars that are still being made, or
-- being cleared away because the player was moved far off. Such a car is not finished: the
-- call faults inside the game, one of its locks stays shut, and half a minute later the game
-- closes itself (seen twice on 26 December 2026). So no such search in those moments.
local calm={t=5}
function calm.tick(dt)
    calm.t=math.max(0,calm.t-dt)
    local ped=call("PLAYER::PLAYER_PED_ID","->h")
    if not ped or not vise.native.handle_valid(ped) then calm.x=nil calm.t=5 return end
    local x,y=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",ped,true)
    if not (finite(x) and finite(y)) then return end
    if calm.x and (x-calm.x)^2+(y-calm.y)^2>1600 then calm.t=5 end
    calm.x,calm.y=x,y
end
function calm.making() calm.t=math.max(calm.t,4) end
pcall(function() vise.events.on("carbox:making",calm.making) end)
local function aimCar(ped)
    if not ped or riding(ped) then return nil end
    local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",ped,true)
    if not (finite(x) and finite(y) and finite(z)) then return nil end
    -- Same exact-model lookup as the door assist.
    local car=call("VEHICLE::GET_CLOSEST_VEHICLE","v3,f32,u64,i32->h",x,y,z,14,model,70)
    if not isOurs(car) then return nil end
    local u,w=centre(car)
    if not u or u>.22 or w>.26 then return nil end
    -- Another vehicle nearer the middle of the view keeps its own prices.
    local other=calm.t<=0 and call("VEHICLE::GET_CLOSEST_VEHICLE","v3,f32,u64,i32->h",x,y,z,14,"0x0000000000000000",70) or nil
    if other~=nil and other~=car and vise.native.handle_valid(other)
        and call("ENTITY::DOES_ENTITY_EXIST","h->b",other) then
        local ou,ow=centre(other)
        if ou and ou*ou+ow*ow<u*u+w*w then return nil end
    end
    local v=phoneView
    if (v.phone and v.phone.is_open()) or call("MOBILE::_IS_CELL_CAM_ACTIVE_FOR_PED","h->b",ped) then
        if v.probeCar~=car or v.probeWait<=0 then
            local ok,blocked=pcall(aimBlocked,ped,car)
            v.probeCar,v.probeWait,v.obstructed=car,.125,ok and blocked
        end
        if v.obstructed then return nil end
    else
        v.probeCar,v.obstructed=nil,nil
    end
    return car
end
-- WAiNK uses the same amount key for both prices. Keep the two captions
-- flush left and give both prices the same left edge. Measurements are in
-- the condensed display font at 1080p. The game scales the entire row.
-- Advance widths fitted to the actual WAiNK labels in the supplied capture.
-- Both values start 268 px from the left. Reserve the right status column.
local priceWidths={
    [32]=5.85,[65]=11.85,[66]=12.26,[67]=12.17,[68]=12.44,[69]=10.10,
    [71]=12.70,[73]=5.35,[76]=9.54,[77]=13.97,[78]=12.45,[79]=12.78,
    [82]=11.99,[83]=10.79,[84]=10.75,[86]=11.18,[87]=15.5,[90]=11.37,
}
local function priceRow(label,price)
    local text=string.match(label,"^%s*(.-)%s*$") or label
    local px=0
    local upper=string.upper(text)
    for i=1,#upper do
        local b=string.byte(upper,i)
        if b<128 then px+=priceWidths[b] or 11.9
        elseif b>=192 then px+=if b>=227 then 21 else 11.9 end
    end
    local pad=math.clamp(math.floor((268-px)/priceWidths[32]+.5),2,44)
    return text..string.rep(" ",pad)..dollars(price)
end
local function showCard()
    -- Never leave the card half changed. Labels first, donor amounts last.
    local sale,cost=gameWords(sellRow),gameWords(regRow)
    if not sale or not cost then return false end
    local ok=setWords(sellRow,priceRow(sale,card.sell))
        and setWords(regRow,priceRow(cost,card.registration))
    local cargo=ok and gameWords(cargoRow)
    if cargo then ok=setWords(cargoRow,priceRow(cargo,card.sell)) end
    for _,label in ipairs(amounts) do ok=ok and setWords(label," ") end
    if not ok then clearWords() end
    return ok
end
local function catalogNote(car)
    -- Read only. Records which donor entry sets the game's own amounts and
    -- whether this save has reached the point where WAiNK lists prices.
    local ok,text=pcall(function()
        local kit=call("VEHICLE::_GET_CURRENT_VEHICLE_ITEM","h->u32",car)
        local item=call("VEHICLE::_GET_ITEM_VARIANT","u32->u32",kit)
        local open=0
        for _,step in ipairs({0x20804B92,0x05BE160E,0x9DEA54FB,0xD961C9C9}) do
            if call("UNLOCK::UNLOCK_IS_UNLOCKED","u32,i32->b",step,0) then open+=1 end
        end
        return string.format("kit=%08X item=%08X price unlocks=%d/4",kit,item,open)
    end)
    log("WAiNK catalogue "..(if ok then text else "unavailable: "..tostring(text)))
end
local function updatePhone(dt)
    local v=phoneView
    if not ready or seated then v.probeCar=nil resetPhone() return end
    v.probeWait-=dt
    v.delay-=dt
    if v.delay>0 then return end
    local elapsed=math.min(.10,-v.delay+(if v.car then .032 else .09))
    v.delay=if v.car then .032 else .09
    if not v.started then
        -- Words outlive a reloaded script. Begin from the game's own.
        v.started=true
        for _,label in ipairs({sellRow,cargoRow,regRow,amounts[1],amounts[2]}) do v.set[label]=true end
        clearWords()
    end
    -- Watch the rows before the card is built. The labels work without it.
    local ui=vise.gameui
    if not v.phone and type(ui)=="table" and type(ui.phone)=="table" and ui.available() then
        v.phone=ui.phone
        if type(v.phone.label_watch)=="function" and type(v.phone.label_show)=="function" then
            v.sale=v.phone.label_watch(sellRow,true)
            v.cost=v.phone.label_watch(regRow,true)
        end
    end
    local ped=player()
    local car=aimCar(ped)
    if not car then resetPhone() return end
    if v.car~=car then
        resetPhone()
        v.car=car
        v.shown=showCard()
        if not v.noted then
            v.noted=true
            log("WAiNK labels ready="..tostring(v.shown))
            catalogNote(car)
        end
    end
    -- Diagnostics only. Scanning the Cadillac never posts a HUD notice.
    if v.scanned or not v.phone then return end
    local rows=v.shown and v.sale and v.cost and v.phone.label_show(sellRow,sellRow)==true
        and v.phone.label_show(regRow,regRow)==true or false
    local open=v.phone.is_open()==true
    if not rows and not open and not call("MOBILE::_IS_CELL_CAM_ACTIVE_FOR_PED","h->b",ped) then
        v.elapsed=0
        return
    end
    v.elapsed+=elapsed
    if not rows and v.elapsed<.8 then return end
    v.scanned=true
    log("WAiNK Cadillac display, price rows="..tostring(rows).." phone="..tostring(open).." shop unchanged")

end
local function phoneTick(dt)
    if phoneView.blocked then return end
    local ok,err=pcall(updatePhone,dt)
    if not ok then
        releasePhone()
        phoneView.blocked=true
        log("WAiNK display unavailable: "..tostring(err))
    end
end

function speech.changed() table.clear(phoneView.words) end
-- The panel with the car's data. Its make comes from the vehicle record, but its title
-- is the name of the catalogue item, which belongs to the donor. While this car is the
-- one shown, in WAiNK or from its own seat, the title carries its own name.
local panel={wait=0,set={}}
-- The user's wish: the name alone, without the year the game writes at the donor's.
function panel.title() return "V-Series R" end
function panel.put(set,label,text)
    local b=buffer.create(#text+1)
    buffer.writestring(b,0,text)
    if call("VISE::_SET_TEXT_LABEL","u32,buf->b",label,b)~=true then return false end
    set[label]=true
    return true
end
function panel.free(set)
    for label in pairs(set) do pcall(call,"VISE::_CLEAR_TEXT_LABEL","u32->b",label) end
    table.clear(set)
end
function panel.clear()
    if panel.car then debugLog("Panel title given back") end
    panel.car,panel.kit=nil,nil
    panel.free(panel.set)
end
function panel.step(car,dt)
    if not car then if panel.car then panel.clear() end return end
    panel.wait-=dt
    if panel.car==car and panel.wait>0 then return end
    panel.wait=1
    speech.check()
    local kit=call("VEHICLE::_GET_CURRENT_VEHICLE_ITEM","h->u32",car)
    if panel.car==car and panel.kit==kit then return end
    panel.clear()
    panel.car,panel.kit=car,kit
    local item=call("VEHICLE::_GET_ITEM_VARIANT","u32->u32",kit)
    local text=string.format("Panel kit=%08X item=%08X",kit,item)
    local function signed(n) return if n>=0x80000000 then n-0x100000000 else n end
    for _,row in ipairs({{"fitted",call("VEHICLE::_GET_VEHICLE_FITTED_MAKE_ITEM","h->u32",car)},{"kit",call("VEHICLE::GET_VEHICLE_MODEL_VALUE","i32->u32",signed(kit))},
        {"item",call("VEHICLE::GET_VEHICLE_MODEL_VALUE","i32->u32",signed(item))}}) do
        local label=row[2]
        local words=nil
        if type(label)=="number" and label~=0 and not panel.set[label] then
            -- Words outlive a reloaded script. Read the game's own.
            if not phoneView.words[label] then pcall(call,"VISE::_CLEAR_TEXT_LABEL","u32->b",label) end
            words=gameWords(label)
            if words then panel.put(panel.set,label,panel.title(words)) end
        end
        text..=string.format(" %s=%08X %s",row[1],if type(label)=="number" then label else 0,if words then "'"..words.."' > '"..panel.title(words).."'" else "-")
    end
    debugLog(text)
    if debug and not panel.noted then
        panel.noted=true
        local ok,more=pcall(function()
            return string.format("make=%08X logo=%s model of kit=%s of item=%s",call("VEHICLE::_GET_VEHICLE_MAKE_NAME_HASH","h->u32",car),tostring(call("VEHICLE::_GET_VEHICLE_MAKE_TEXTURE","h->u64",car)),
                tostring(call("VEHICLE::_GET_VEHICLE_MODEL_FROM_ITEM","i32->u64",signed(kit))),tostring(call("VEHICLE::_GET_VEHICLE_MODEL_FROM_ITEM","i32->u64",signed(item))))
        end)
        debugLog("Panel "..(if ok then more else "not readable: "..tostring(more)))
    end
end

-- The item that stands for the car in the game's catalogue. It was the one of the Phoenix
-- the model was made from, so the garage service and Scooter Brothers called the car
-- "Phoenix '77". VISE makes a copy of the Thrax's item with a name of its own, and the
-- engine plugin puts it into the car's shop record, in memory only. The item also carries
-- the fees for storing and calling the car. They stay the ones it always had ("fees" is
-- whose they are), and the item is only used once it asks for exactly those. The stock
-- cars have records of their own and keep their names.
panel.own={kit=0x21832FA0,donor=0x31CD4FAF,fees=0x6F433A91,item=0x4BBA611F,name="Cadillac V-Series R",wait=0,tries=0,asked=0}
function panel.own.bytes(at,n) return vise.memory.read(at,n) or error("prices not readable") end
function panel.own.address(b,o) return buffer.readu32(b,o)+buffer.readu32(b,o+4)*0x100000000 end
-- Where the game's price list stands and how many rows it has. Nil: not there yet.
function panel.own.sheet()
    local bytes,address=panel.own.bytes,panel.own.address
    local all=address(bytes(tonumber(call("VISE::_GAME_IMAGE_BASE","->u64"))+0x0ABB9AA8,8),0)
    if all==0 then return nil end
    local head=bytes(all+0x30,16)
    return address(head,0),buffer.readu16(head,8)
end
-- What the game asks for an item: { "fee:currency", amount } for each of its prices.
-- About twenty reads all over the memory, some 10 ms in all: not for every few seconds.
function panel.own.prices(item)
    local bytes,address=panel.own.bytes,panel.own.address
    local rows,count=panel.own.sheet()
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
                    table.insert(found,{string.format("%08X:%08X",buffer.readu32(fee,0),buffer.readu32(coin,0)),buffer.readu32(coin,4)})
                    if #found>32 then error("too many prices") end
                end
            end
            return found
        elseif key<item then low=mid+1 else high=mid-1 end
    end
    return found
end
function panel.own.list(fees)
    local t={}
    for _,f in ipairs(fees) do table.insert(t,f[1].."="..f[2]) end
    return if #t>0 then table.concat(t," ") else "none"
end
-- The engine plugin copies all fees of an item at once. VISE could only add a single one.
function panel.own.ask()
    vise.events.emit("cadillac_engine:fees",{item=string.format("%08X",panel.own.item),from=string.format("%08X",panel.own.fees),parts=string.format("%08X",panel.own.fees)})
end
-- The game may read its list of fees again, and then the copy in it is gone.
-- A list that changed stands in another place, also when it was the plugin that added a row.
function panel.own.missing()
    local o=panel.own
    local ok,rows,count=pcall(o.sheet)
    if not ok or not rows or (rows==o.rows and count==o.count) then return false end
    local ok,got=pcall(o.prices,o.item)
    if not ok or not got then return false end
    if #got>0 then o.rows,o.count=rows,count return false end
    local want=o.prices(o.fees)
    if not want or #want==0 then return false end
    o.ask()
    return true
end
-- True once the copy exists, has its name and asks for the right fees. Nil means not yet.
function panel.own.make()
    local o=panel.own
    if call("VISE::_ITEM_INFO_ADD","u64,u64->i32",o.item,o.donor)~=1 then return nil end
    local words=buffer.create(#o.name+1)
    buffer.writestring(words,0,o.name)
    if call("VISE::_ITEM_SET_NAME","u64,buf->i32",o.item,words)~=1 then return nil end
    local want=o.prices(o.fees)
    local got=want and o.prices(o.item)
    if not want or not got then return nil end
    if #want>0 and #got==0 and o.asked<20 then
        o.asked+=1
        o.ask()
        return nil
    end
    log("Own catalogue item "..string.format("%08X",o.item)..", fees "..o.list(got).." of "..o.list(want))
    if o.list(got)~=o.list(want) then
        o.off=true
        log("Own catalogue item not used, its fees are not the right ones")
        return nil
    end
    -- So that a car kept in a save is known before that save is read.
    call("VISE::_ITEM_INFO_PRELOAD","u64,u64->i32",o.item,o.donor)
    return true
end
-- The price list is not looked at by the clock. Only after something that may have made the game read it
-- again: the picture was dark (a save, a shop, sleep), it is another character, or the player got into or
-- out of a car, as before every shop. Then twice, for a list that comes a little later.
function panel.own.moment()
    local o=panel.own
    local ped=call("PLAYER::PLAYER_PED_ID","->h")
    local known,lit=pcall(call,"CAMERA::IS_SCREEN_FADED_IN","->b")
    lit=not known or lit==true
    local riding=call("PED::IS_PED_IN_ANY_VEHICLE","h,b,b,b->b",ped,false,false,false)==true
    if ped==o.ped and lit==o.lit and riding==o.riding then return false end
    o.ped,o.lit,o.riding=ped,lit,riding
    return true
end
function panel.own.step(dt)
    local o=panel.own
    o.wait-=dt
    if o.off or o.wait>0 then return end
    if o.done then
        o.wait=.5
        if o.moment() then o.looks=2 end
        if (o.looks or 0)==0 then return end
        o.looks-=1
        o.wait=if o.looks>0 then 3 else .5
    else o.wait=1 end
    local now=call("VEHICLE::_GET_ITEM_VARIANT","u32->u32",o.kit)
    if now==o.item then
        if not o.done then o.done=true o.moment() log("Shops know the car as "..o.name) end
        o.tries=0
        o.missing()
        return
    end
    -- Anything else: the game has not read its catalogue yet.
    if o.done then o.done,o.looks=nil,nil end
    if now~=o.donor then return end
    if o.made then if o.missing() then return end else o.made=o.make() end
    if not o.made then return end
    o.tries+=1
    if o.tries>20 then o.off=true log("Own catalogue item: no answer from the plugin") return end
    vise.events.emit("cadillac_engine:item",{kit=string.format("%08X",o.kit),from=string.format("%08X",o.donor),to=string.format("%08X",o.item)})
end

-- Registering this car is free. CarBox gives back what the shop takes (its desk.luau).
local function panelTick(dt)
    if not panel.own.off then
        local ok,err=pcall(panel.own.step,dt)
        if not ok then
            panel.own.off=true
            log("Own catalogue item unavailable: "..tostring(err))
        end
    end
    if not panel.off then
        local ok,err=pcall(panel.step,if not ready then nil elseif seated then occupiedCar else phoneView.car,dt)
        if not ok then
            panel.off=true
            pcall(panel.clear)
            log("Panel title unavailable: "..tostring(err))
        end
    end
end
local function panelOver() pcall(panel.clear) end

-- Native light groups from the 1.0.2.1 VISE vehicle lighting reference.
-- A true low/high/brake state follows controllers, AI and keyboard alike.
-- These are transient world lights. Never force the player's lamp switch.
local lightState=nil
local lightFailed=false
local damageState=nil
local damageFailed=false
local trace=nil
local traceFailed=false
local motionSafe=false
local observeContact
local function glow(car,x,y,z,r,g,b,range,energy)
    local a,d,c=call("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS","h,v3->v3",car,x,y,z)
    if finite(a) and finite(d) and finite(c) then
        call("GRAPHICS::DRAW_LIGHT_WITH_RANGE","v3,i32,i32,i32,f32,f32->",a,d,c,r,g,b,range,energy)
    end
end
-- One closely spaced row per lamp line. Each light stands 40 mm behind the
-- lens. Any nearer and it burns a single spot instead of an even line.
local function bar(car,side,ax,ay,az,bx,by,bz,count,r,g,b,range,energy)
    for i=1,count do
        local t=(i-.5)/count
        glow(car,.001227+side*(ax+(bx-ax)*t),ay+(by-ay)*t,az+(bz-az)*t,r,g,b,range,energy)
    end
end
local function lights(car)
    local motor=call("VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING","h->b",car)
    local low=call("VEHICLE::_GET_LIGHTS_STATE","h,u32->b",car,0xC6A2C4F2)
    local high=call("VEHICLE::_GET_LIGHTS_STATE","h,u32->b",car,0xE3A0BAC9)
    local brake=call("VEHICLE::_GET_LIGHTS_STATE","h,u32->b",car,0x6D5BC0DC)
    if type(low)~="boolean" or type(high)~="boolean" or type(brake)~="boolean" then
        error("Unsupported native lamp states")
    end
    local level=if high then 2 elseif low then 1 else 0
    local code=level+(if motor then 4 else 0)+(if brake then 8 else 0)
    if lightState~=code then
        log("Lights ignition="..tostring(motor).." beam="..tostring(level).." brake="..tostring(brake))
        lightState=code
    end
    if not motor and level==0 and not brake then return end
    local intactLeft,intactRight=false,false
    if level>0 then
        intactLeft=not call("VEHICLE::GET_IS_LEFT_VEHICLE_HEADLIGHT_DAMAGED","h->b",car)
        intactRight=not call("VEHICLE::GET_IS_RIGHT_VEHICLE_HEADLIGHT_DAMAGED","h->b",car)
    end
    for side=-1,1,2 do
        -- The upright blade covers Z=-.047..+.381 and brightens on brake.
        -- The angled top, up to Z=.507, joins the same line on brake only.
        bar(car,side,.935,-2.668,-.047,.935,-2.668,.381,10,255,5,2,.13,if brake then 3.20 else .34)
        if brake then
            bar(car,side,.936,-2.663,.361,.971,-2.750,.475,4,255,3,1,.13,3.20)
            -- And the red they throw on the road and on what stands behind the car.
            glow(car,.001227+side*.80,-3.15,.25,255,6,3,3.4,2.0)
        end
        local live=if side<0 then intactLeft else intactRight
        if live then
            -- Short local lights on the inner row, outer optics, both
            -- halves of the upright blade and the lower array. Only the
            -- native projectors at the side lenses cast a beam down the road.
            local centre=.001227
            glow(car,centre+side*.550,2.542,.046,255,254,250,.202,if high then 1.31 else .96)
            glow(car,centre+side*.919,2.323,.015,255,254,250,.173,if high then 1.90 else 1.27)
            glow(car,centre+side*1.007,2.166,.190,255,254,250,.169,if high then 1.08 else .71)
            glow(car,centre+side*1.007,2.274,-.036,255,254,250,.140,if high then .91 else .67)
            glow(car,centre+side*.799,2.438,-.047,255,254,250,.138,if high then 1.75 else .72)
            if high then
                glow(car,centre+side*.799,2.462,.010,255,254,250,.100,1.32)
            end
            -- Wide road fill starts ahead of the splitter even on high.
            glow(car,centre+side*1.25,7.40,.20,255,254,250,if high then 4.55 else 3.65,if high then 2.30 else 1.41)
        end
    end
    if brake then glow(car,.001227,-4.60,.15,255,6,3,4.2,1.6) end
end

-- GTA VI 1.0.2.1 reports each part group's remaining health on [0,1].
-- A curb can briefly unload a tyre. Carry the approach speed for 140 ms
-- because the collision signal and the health change can be a tick apart.
-- Limit an anomalous step only. Each contact still costs health.
local function health(n)
    return finite(n) and n>=0 and n<=1.00001
end
local function powertrain(car,dt)
    local speed=call("ENTITY::GET_ENTITY_SPEED","h->f32",car)
    local body=call("VEHICLE::GET_VEHICLE_BODY_HEALTH","h->f32",car)
    local motor=call("VEHICLE::GET_VEHICLE_ENGINE_HEALTH","h->f32",car)
    local tank=call("VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH","h->f32",car)
    local old=damageState
    if not (finite(speed) and speed>=0 and speed<=200 and health(body) and health(motor) and health(tank)) then
        damageState=nil
        return
    end
    local hit=call("ENTITY::HAS_ENTITY_COLLIDED_WITH_ANYTHING","h->b",car)
    local approach,hold=speed,.14
    if not traceFailed and motionSafe then
        local ok,err=pcall(observeContact,car,dt,speed,hit,body,motor,tank)
        if not ok then
            traceFailed=true
            log("Chassis readings unavailable: "..tostring(err))
        end
    else
        trace=nil
    end
    if not old or old.car~=car then
        log(string.format("Rear powertrain initial body=%.3f engine=%.3f tank=%.3f",body,motor,tank))
    elseif dt>0 and dt<=.12 then
        if speed<old.peak and old.hold>dt then
            approach,hold=old.peak,old.hold-dt
        else
            approach=math.max(old.speed,speed)
        end
        local db,dm,dtank=old.body-body,old.motor-motor,old.tank-tank
        local dv=math.abs(approach-speed)
        local slow=approach>=.5 and approach<=16
        local skim=approach>16 and dv<3.2 and db<.095
        if (hit or old.hit) and (db>.12 or dm>.10 or dtank>.10) then
            local limit=(slow or skim) and old.motor>.25 and old.tank>.20 and old.body>.25
                and not call("FIRE::IS_ENTITY_ON_FIRE","h->b",car)
            if limit then
                -- Retain small damage and bound severe spikes. A full stop
                -- takes more off the shell than a glance at the same speed.
                local crush=math.min(.18,.024+.007*dv+.0015*approach)
                local loss=math.min(.12,.014+.004*dv+.0008*approach)
                if db>crush then
                    body=old.body-crush
                    call("VEHICLE::SET_VEHICLE_BODY_HEALTH","h,f32->",car,body)
                end
                if dm>loss then
                    motor=old.motor-loss
                    call("VEHICLE::SET_VEHICLE_ENGINE_HEALTH","h,f32->",car,motor)
                end
                if dtank>loss then
                    tank=old.tank-loss
                    call("VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH","h,f32->",car,tank)
                end
            end
            log(string.format("Impact m/s=%.2f to %.2f limited=%s loss=%.3f,%.3f,%.3f remaining=%.3f,%.3f,%.3f",
                approach,speed,tostring(limit),db,dm,dtank,body,motor,tank))
        end
    end
    damageState={car=car,speed=speed,body=body,motor=motor,tank=tank,peak=approach,hold=hold,hit=hit}
end

local function effects(dt)
    local car=occupiedCar or nearCar
    if not isOurs(car) or call("ENTITY::IS_ENTITY_DEAD","h->b",car) then
        damageState=nil
        lightState=nil
        return
    end
    if not lightFailed then
        local ok,err=pcall(lights,car)
        if not ok then
            lightFailed=true
            log("Extra lamp effects unavailable: "..tostring(err))
        end
    end
    if driver and car==occupiedCar and not damageFailed then
        local ok,err=pcall(powertrain,car,dt)
        if not ok then
            damageFailed=true
            log("Impact monitor unavailable: "..tostring(err))
        end
    else
        trace=nil
        damageState=nil
    end
end

local function clearMotion()
    trace=nil
    motionSafe=false
    nearCar = nil
    keep = 0
    movingGrace = 0
    sample = 0
    onBoard = false
    gates = {}
    nextSnapshot = 0
    captured = {}
end
-- VISE engine layers are independent XAudio voices. Unbind before handing
-- the tick back, including the last tick before a menu can suspend scripts.
local function holdAudio(dt)
    local keyboard = vise.input.just_pressed("ESCAPE")
    local pad = type(vise.input.pad_just_pressed)=="function" and vise.input.pad_just_pressed("START")
    local hasFlag, paused = pcall(call,"MISC::_GET_PAUSE_STATE_FLAGS","->b")
    local hasClock,now = pcall(call,"MISC::GET_GAME_TIMER","->i32")
    local hasFrame,frame = pcall(call,"MISC::GET_FRAME_TIME","->f32")
    local still = hasClock and type(now)=="number" and lastClock ~= nil and now == lastClock
    lastClock = if hasClock then now else nil
    if keyboard or pad or (hasFlag and paused == true) or still or dt <= 0
        or (hasFrame and (not finite(frame) or frame <= 0)) then
        if not suspended and (soundId or shot) then log("V8 suspended for pause") end
        stopSound()
        damageState=nil
        trace=nil
        suspended = true
        pauseGrace = .25
        poll = 0
        return true
    end
    if suspended then
        pauseGrace -= math.min(.05,dt)
        if pauseGrace>0 then return true end
        suspended=false
        poll=0
        sample=0
        gates={}
    end
    return false
end

-- Keep this car assembled even at end of life. Door permission and
-- damage-component detachment are independent on this build. Preserve
-- engine and tank damage, fire and smoke. No entity proofs or global flags.
local fixedParts={
    "door_dside_f","door_pside_f","door_droop_dside_f","door_droop_pside_f",
    "seat_base_lf","seat_back_lf","seat_base_rf","seat_back_rf","interior","steeringcolumn",
    "chassis_dummy","mirror_l","mirror_r","windscreen","nose","deck","bonnet","boot"
}
local function retain(car)
    for i=0,1 do
        call("VEHICLE::SET_DOOR_ALLOWED_TO_BE_BROKEN_OFF","h,i32,b->",car,i,false)
    end
    call("VEHICLE::SET_VEHICLE_WHEELS_CAN_BREAK","h,b->",car,false)
    call("VEHICLE::SET_VEHICLE_CAN_DEFORM_WHEELS","h,b->",car,false)
    call("VEHICLE::SET_VEHICLE_WHEELS_CAN_BREAK_OFF_WHEN_BLOW_UP","h,b->",car,false)
    call("VEHICLE::SET_VEHICLE_HAS_STRONG_AXLES","h,b->",car,true)
    call("VEHICLE::SET_ALLOW_VEHICLE_EXPLODES_ON_CONTACT","h,b->",car,false)
    call("VEHICLE::SET_DISABLE_EXPLODE_FROM_BODY_DAMAGE_ON_COLLISION","h,b->",car,true)
    call("VEHICLE::SET_VEHICLE_EXPLODES_ON_HIGH_EXPLOSION_DAMAGE","h,b->",car,false)
    call("VEHICLE::SET_VEHICLE_STRONG","h,b->",car,true)
    -- Fracture, door detachment and permanent bending have separate switches.
    -- No immunity, engine reset or entity-wide repair.
    call("VEHICLE::SET_VEHICLE_CAN_BREAK","h,b->",car,false)
    call("VEHICLE::_SET_VEHICLE_PART_CAN_BE_BROKEN_OFF","h,b->",car,false)
    call("VEHICLE::_SET_VEHICLE_DEFORMATION_SCALE","h,f32->",car,0.0)
    call("VEHICLE::_SET_VEHICLE_DEFORMATION_DISABLED","h,b->",car,true)
    call("VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED","h,b->",car,false)
    for _,name in fixedParts do
        call("VEHICLE::_DISABLE_VEHICLE_PART_BREAKING","h,u32->",car,vise.joaat(name))
    end
end
-- One seat. The car's layout lists two, because stock cars share it. The game also keeps
-- a list of closed ways in for every single car, one bit for each, and the first is the
-- driver's door. All the others are closed here, for the player and for everyone else. A
-- list longer than the car has ways in is ignored by the game, so the last one that fits
-- counts. Whoever still ends up beside the driver has to get out again.
local oneSeat={failed=false,tries=0}
function oneSeat.keep(car,ped)
    if oneSeat.failed then return end
    local ok,err=pcall(function()
        for n=2,8 do call("AITRANSPORT::SET_TRANSPORT_ACCESSIBLE_SEAT_FLAGS","h,i32->",car,bit32.lshift(1,n)-2) end
        if not oneSeat.noted then
            oneSeat.noted=true
            log("One seat: every way in but the driver's door closed")
        end
        local guest=call("VEHICLE::GET_PED_IN_VEHICLE_SEAT","h,i32->h",car,0)
        if not vise.native.handle_valid(guest) or guest==ped then return end
        if guest~=oneSeat.guest then oneSeat.guest,oneSeat.tries=guest,0 end
        if oneSeat.tries>=3 or call("ENTITY::GET_ENTITY_SPEED","h->f32",car)>1 then return end
        oneSeat.tries+=1
        call("TASK::TASK_LEAVE_VEHICLE","h,h,i32,h,u64,i32->",guest,car,16,string.rep("\0",16),0,0)
        log("One seat: somebody beside the driver, sent out, try "..oneSeat.tries)
    end)
    if not ok then
        oneSeat.failed=true
        log("One seat unavailable: "..tostring(err))
    end
end
local function moveDoor(car,i,interacting,moving,dt)
    local amount = call("VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO","h,i32->f32",car,i)
    if not finite(amount) or amount<0 or amount>1.02 then gates[i]=nil return end
    local g=gates[i]
    if not g then
        g={last=amount,elapsed=0,active=false,ended=false,retry=0}
        gates[i]=g
    end
    local rise=amount-g.last
    g.last=amount
    g.retry=math.max(0,g.retry-dt)
    if amount<.004 or not interacting then
        g.active=false
        g.elapsed=0
        g.ended=false
        -- A loose door should latch as the car drives off. Never fight an
        -- entry/exit task, close an intentionally open parked car or warp it.
        if moving and amount>.025 and g.retry<=0 then
            call("VEHICLE::SET_VEHICLE_DOOR_SHUT","h,i32,b->",car,i,true)
            g.retry=.35
        end
        return
    end
    if g.ended then return end
    if rise<-.006 or amount>=.93 or g.elapsed>.44 then
        g.active=false
        g.ended=true
        return
    end
    if not g.active then
        -- Do not open anything from a key, speed, impact or timer alone.
        if rise <= .001 or amount>=.75 then return end
        g.active=true
        g.start=amount
        log("Door opening assist side="..tostring(i))
    end
    g.elapsed+=math.min(.065,dt)
    local t=math.clamp(g.elapsed/.32,0,1)
    local goal=math.min(.96,math.max(amount+.06,g.start+(.96-g.start)*t*(2-t)))
    call("VEHICLE::SET_VEHICLE_DOOR_CONTROL","h,i32,i32,f32->",car,i,5,goal)
end

-- Sparse, local-space observations. Never force a ped transform or use
-- hard-coded runtime joint indices. Streamed attachments can change indices.
local function point(car,subject,name)
    local j=call("ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME","h,u32->i32",subject,vise.joaat(name))
    if type(j)~="number" or j<0 then return nil end
    local x,y,z=call("ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE","h,i32->v3",subject,j)
    if not (finite(x) and finite(y) and finite(z)) then return nil end
    local a,b,c=call("ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS","h,v3->v3",car,x,y,z)
    if not (finite(a) and finite(b) and finite(c)) then return nil end
    return {a,b,c}
end
local function vectorText(p)
    return if p then string.format("%.3f,%.3f,%.3f",p[1],p[2],p[3]) else "-"
end
local function marker(car,subject,name)
    return vectorText(point(car,subject,name))
end
local function orientation(car,name)
    local j=call("ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME","h,u32->i32",car,vise.joaat(name))
    if type(j)~="number" or j<0 then return "-" end
    local x,y,z=call("ENTITY::_GET_LAST_DRAWN_ROTATION_OF_ENTITY_BONE","h,i32,b,i32->v3",car,j,false,0)
    if finite(x) and finite(y) and finite(z) then return string.format("%.3f,%.3f,%.3f",x,y,z) end
    return "-"
end
-- Capture an incident even when the three health getters stay at 1.
-- Keep one pre-event sample in memory and rate-limit bursts over rough ground.
local incident=0
local function flag(b)
    return if b then 1 else 0
end
local function distance(a,b)
    if not a or not b then return 0 end
    return math.sqrt((a[1]-b[1])^2+(a[2]-b[2])^2+(a[3]-b[3])^2)
end
local function detail(car,s)
    local shell=call("VEHICLE::_GET_VEHICLE_BODY_DAMAGE_LEVEL","h->f32",car)
    local engine=call("VEHICLE::_GET_VEHICLE_ENGINE_DAMAGE_LEVEL","h->f32",car)
    local bend=call("VEHICLE::_GET_VEHICLE_PERMANENT_DEFORMATION","h->f32",car)
    local lost=call("VEHICLE::GET_VEHICLE_NUM_OF_BROKEN_OFF_PARTS","h->i32",car)
    local fire=call("FIRE::IS_ENTITY_ON_FIRE","h->b",car)
    local running=call("VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING","h->b",car)
    local doors={}
    for i,side in {"dside_f","pside_f"} do
        local id=i-1
        local broken=call("VEHICLE::_IS_VEHICLE_DOOR_BROKEN","h,i32->b",car,id)
        local damaged=call("VEHICLE::IS_VEHICLE_DOOR_DAMAGED","h,i32->b",car,id)
        local angle=call("VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO","h,i32->f32",car,id)
        local hinge=point(car,car,"door_droop_"..side)
        local panel=point(car,car,"door_"..side)
        doors[i]={hinge=hinge,panel=panel,broken=broken,damaged=damaged,angle=angle,
            text=string.format("%.3f/%d/%d/%s/%s",angle,flag(damaged),flag(broken),vectorText(hinge),vectorText(panel))}
    end
    local seat=point(car,car,"seat_dside_f")
    local ped=player()
    local pelvis=if ped then marker(car,ped,"SKEL_Pelvis") else "-"
    local axle={}
    local centres={}
    for _,side in {"lf","rf","lr","rr"} do
        local p=point(car,car,"wheel_"..side)
        table.insert(centres,side.."="..vectorText(p))
        table.insert(axle,if p then string.format("%.3f",p[3]) else "-")
    end
    local info=string.format("ms=%d v=%.2f hit=%d ground=%d hp=%.4f,%.4f,%.4f damage=%.4f,%.4f bend=%.4f lost=%d fire=%d run=%d",
        lastClock or -1,s.speed,flag(s.hit),flag(s.ground),s.body,s.motor,s.tank,shell,engine,bend,lost,flag(fire),flag(running))
    local pose=" seat="..vectorText(seat).." pelvis="..pelvis.." L="..doors[1].text.." R="..doors[2].text
    local wheels=" tyreZ="..table.concat(axle,",").." "..table.concat(centres," ")
    return {seat=seat,doors=doors,bend=bend,shell=shell,engine=engine,lost=lost,fire=fire,text=info,pose=pose,wheels=wheels}
end

local function writeSample(id,phase,snapshot,extra)
    -- VISE 0.9.5 truncates a message at 256 bytes. Join the three parts by
    -- incident and phase. Include game time on the first line for correlation.
    local key=if phase=="baseline" then "baseline" else "id="..id.." phase="..phase
    log("Chassis "..key.." "..(extra or "")..snapshot.text)
    log("Anchors "..key..snapshot.pose)
    log("Axles "..key..snapshot.wheels)
end
local function movement(now,base)
    local displacement=distance(now.seat,base.seat)
    local damage=0
    for i,d in now.doors do
        local old=base.doors[i]
        displacement=math.max(displacement,distance(d.hinge,old.hinge),distance(d.panel,old.panel))
        if (d.broken and not old.broken) or (d.damaged and not old.damaged) then damage+=1 end
    end
    return displacement,damage
end

local function recover(car,t,now)
    -- Only restore a confirmed displaced mounting or broken panel. An open
    -- door, animated pelvis or suspension travel alone must never trigger this.
    if not motionSafe or now.fire or t.repaired or not t.baseline then return end
    local ped=player()
    if not ped or call("VEHICLE::GET_PED_IN_VEHICLE_SEAT","h,i32->h",car,-1)~=ped then return end
    local base=t.baseline
    local repaired={}
    local function fit(name)
        call("VEHICLE::_REPAIR_VEHICLE_PART","h,u32->",car,vise.joaat(name))
        table.insert(repaired,name)
    end
    for i,d in now.doors do
        local old=base.doors[i]
        local shifted=distance(d.hinge,old.hinge)>.13 or distance(d.panel,old.panel)>.13
        if d.broken or shifted then
            local side=if i==1 then "dside_f" else "pside_f"
            fit("door_droop_"..side)
            fit("door_"..side)
            call("VEHICLE::SET_VEHICLE_DOOR_SHUT","h,i32,b->",car,i-1,true)
        end
    end
    if distance(now.seat,base.seat)>.19 then
        fit("seat_base_lf")
        fit("seat_back_lf")
    end
    if #repaired>0 then
        t.repaired=true
        log("Mount recovery id="..t.id.." parts="..table.concat(repaired,","))
    end
end

local function burnout(car,t,active)
    if not active then
        t.burning=false
        return
    end
    if not t.burning then
        t.burning=true
        t.burnCount=0
        t.burnNext=0
    end
    if t.burnCount>=4 or t.burnNext>t.time or t.burnLimit>t.time then return end
    t.burnCount+=1
    t.burnNext=t.time+.11
    if t.burnCount==4 then t.burnLimit=t.time+2 end
    log(string.format("Burnout sample=%d ms=%d LR=%s/%s RR=%s/%s centres=%s/%s",
        t.burnCount,lastClock or -1,orientation(car,"hub_lr"),orientation(car,"wheel_lr"),
        orientation(car,"hub_rr"),orientation(car,"wheel_rr"),marker(car,car,"wheel_lr"),marker(car,car,"wheel_rr")))
end

observeContact=function(car,dt,speed,hit,body,motor,tank)
    if not trace or trace.car~=car then
        trace={car=car,time=0,next=0,ready=0,burnLimit=0,watch=0}
    end
    local t=trace
    t.time+=math.min(.25,dt)
    local ground=call("VEHICLE::IS_VEHICLE_ON_ALL_WHEELS","h->b",car)
    local active=call("VEHICLE::IS_VEHICLE_IN_BURNOUT","h->b",car)
    burnout(car,t,active)
    local s={speed=speed,hit=hit,ground=ground,body=body,motor=motor,tank=tank}
    local before=t.last
    t.last=s
    local cause=nil
    if hit and (not before or not before.hit) then cause="contact"
    elseif before and math.abs(before.speed-speed)>1.65 and dt<=.12 then cause="jolt"
    elseif before and before.ground and not ground and math.max(speed,before.speed)>.3 then cause="lift"
    elseif before and (body<before.body-.002 or motor<before.motor-.002 or tank<before.tank-.002) then cause="health" end
    if t.time<t.ready then cause=nil end
    local phase=nil
    if t.watch>0 and t.time>=t.deadline then
        phase=if t.watch==1 then "settle" else "after"
    end
    if not cause and not phase and t.time<t.next then return end
    t.next=t.time+.48
    local now=detail(car,s)
    if not t.baseline and now.seat and math.abs(now.seat[1]+.17)<.085 and math.abs(now.seat[2]-.38)<.13
        and not now.doors[1].broken and not now.doors[2].broken then
        t.baseline=now
    end
    if not t.prior then
        writeSample(0,"baseline",now)
    elseif not cause and t.time>=t.ready then
        local shift,damage=movement(now,t.prior)
        if shift>.13 or damage>0 then cause="mount"
        elseif math.abs(now.bend-t.prior.bend)>.008 or now.lost~=t.prior.lost
            or math.abs(now.shell-t.prior.shell)>.008 or math.abs(now.engine-t.prior.engine)>.008
            or now.fire~=t.prior.fire then cause="damage" end
    end
    if cause then
        incident+=1
        t.id=incident
        t.ready=t.time+1.05
        t.watch=1
        t.deadline=t.time+.15
        t.repaired=false
        if t.prior then writeSample(t.id,"before",t.prior) end
        local priorSpeed=if before then before.speed else speed
        writeSample(t.id,"event",now,string.format("cause=%s from=%.2f ",cause,priorSpeed))
    elseif phase then
        writeSample(t.id,phase,now)
        if t.watch==1 then
            t.watch=2
            t.deadline=t.time+.60
            recover(car,t,now)
        else
            t.watch=0
        end
    end
    t.prior=now
end

local function observe(car,ped)
    local steer=call("VEHICLE::_GET_VEHICLE_STEERING_ANGLE","h->f32",car)
    if not finite(steer) then return end
    local side=if steer<-.045 then "negative" elseif steer>.045 then "positive" else "centre"
    -- Just three samples after the car moves. Record both possible
    -- spindle owners, the rigid caliper and the physical contact.
    local samples=captured.motion or 0
    if samples<3 and call("ENTITY::GET_ENTITY_SPEED","h->f32",car)>1 then
        captured.motion=samples+1
        for _,corner in {"lf","rf"} do
            log("Roll "..corner.." sample="..tostring(samples+1)
                .." hub="..orientation(car,"hub_"..corner).." rim="..orientation(car,"wheel_"..corner)
                .." disc="..orientation(car,"brakedisc_"..corner).." clamp="..orientation(car,"caliper_"..corner))
        end
    end
    if captured[side] then return end
    captured[side]=true
    local pos=marker(car,car,"steeringwheel")
    local rot=orientation(car,"steeringwheel")
    log(string.format("Fit r14 steer=%.3f wheel=%s drawn=%s seat=%s head=%s pelvis=%s",
        steer,pos,rot,marker(car,car,"seat_dside_f"),marker(car,ped,"SKEL_Head"),marker(car,ped,"SKEL_Pelvis")))
    log("Front bearings LF="..marker(car,car,"brakedisc_lf").." RF="..marker(car,car,"brakedisc_rf")
        .." contact LF="..marker(car,car,"wheel_lf").." RF="..marker(car,car,"wheel_rf"))
end

-- Getting in and out in a short darkening. The game walks the player to a door and
-- decides when an exit starts. Whichever door it is, the seat is always the driver's:
-- from the passenger's side the game would show a climb across the car. The picture darkens for a moment, never quite
-- to black, the player is put in or out at the darkest point, and it brightens again.
-- Sound, traffic and everything else simply go on.
-- This holds for every entry and exit: rolled over, on fire or still moving too.
-- The game's own way out is never shown. If the screen cannot be darkened, or the seat
-- will not let go, the player is put out at once without it. See entry.push.
--
-- IS_PED_IN_ANY_VEHICLE with its first flag set also says yes to a player who is
-- still getting in: it makes the same check as IS_PED_GETTING_INTO_A_VEHICLE. So
-- riding() must never be used to tell the two apart. inside() is the one that can.
--
-- The fade carries this script's own name, so it cannot disturb one of the
-- game's, and every way out of here takes it back. The game also files it under
-- the script it is running at that moment, and only that one can take it back.
-- If that script ends first, the game clears the fade itself.
local entry={failed=false,strikes=0,misses=0,wait=0,still=0,steady=0,fade=vise.joaat("cadvsr23_entry"),darken=180,act=.09,brighten=220,rest=.02}
entry.door={-1.586,-.291}
entry.other={1.586,-.291}
-- Beside the open door, for a player the game has left inside the car body.
entry.stand={-1.58,-.28,.6}
entry.turn=-.86
-- Nothing may cut in while the screen is dark. Look stays free.
entry.blocked={"INPUT_ENTER","INPUT_VEH_EXIT","INPUT_JUMP","INPUT_ATTACK","INPUT_AIM",
    "INPUT_MELEE_ATTACK_LIGHT","INPUT_MELEE_ATTACK_HEAVY"}
-- Name, milliseconds, colour, then the three values the game's own scripts pass.
-- "darken" is the time all the way to black. It is called back on the way there, and
-- the game then brightens from the point it has reached. Only a seat that does not
-- answer at once lets it go further.
function entry.dark()
    entry.black=true
    entry.owner=entry.host
    call("CAMERA::_INITIATE_SCREEN_FADE_OUT","u32,i32,i32,i32,i32,b,i32,i32->",entry.fade,entry.darken,0,0,0,false,0,21)
end
function entry.light()
    if not entry.black then return end
    if call("SCRIPT::GET_ID_OF_THIS_THREAD","->i32")~=entry.owner then
        -- Asked again on every tick until the right script is back.
        if call("CAMERA::IS_SCREEN_FADED_IN","->b") then entry.black=false end
        return
    end
    call("CAMERA::_REVOKE_SCREEN_FADE_OUT","u32,i32,i32->",entry.fade,entry.brighten,21)
    entry.black=false
end
function entry.finish(why,strike)
    local run=entry.run
    entry.run=nil
    entry.skip=true
    entry.light()
    if not why then return end
    log((if run and run.out then "Exit" else "Entry").." stopped, "..why)
    if strike then
        entry.strikes+=1
        if entry.strikes>=3 then
            entry.byGame=true
            log("Dark entry off for this session. The game's own entry is used")
        end
    end
end
-- From here on the player leaves the seat at any price, dark screen or not.
function entry.eject(car,ped,why)
    entry.hold,entry.after=nil,nil
    entry.force={car=car,ped=ped,t=0,due=0,tries=0}
    entry.skip=true
    log("Exit without the darkening, "..why)
end
-- For a pause, an error or an unload. Never leaves the screen dark. An exit cut
-- short starts again after a pause, and is forced after an error.
function entry.drop(broken)
    local run,hold=entry.run,entry.hold
    entry.run=nil
    if run then
        entry.skip=true
        if run.sat then entry.after={car=run.car,ped=run.ped,t=0} end
        if run.out and (not run.acted or run.held==0) then
            pcall(function()
                if riding(run.ped) then
                    if broken then entry.eject(run.car,run.ped,"it failed")
                    else entry.hold={car=run.car,ped=run.ped,t=0} end
                elseif run.acted then entry.settleOutside(run) end
            end)
        end
    elseif hold and broken then
        entry.eject(hold.car,hold.ped,"it failed")
    end
    pcall(entry.light)
end
-- Locked as a whole: CarBox does it while the container is shut (10, nobody even tries).
-- Then no door opens, and nobody is carried through a wall into the seat.
function entry.shut(car,any)
    local n=call("VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS","h->i32",car)
    return n==10 or (any and (n==2 or n==3))
end
function entry.busy() return entry.run~=nil or entry.hold~=nil or entry.force~=nil end
function entry.inside(ped)
    return call("PED::IS_PED_IN_ANY_VEHICLE","h,b,b,b->b",ped,false,false,false)
end
function entry.driving(car,ped)
    return entry.inside(ped) and call("VEHICLE::GET_PED_IN_VEHICLE_SEAT","h,i32->h",car,-1)==ped
end
-- Where the player is, in the car's own axes.
function entry.where(car,ped)
    local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",ped,true)
    local a,b,c=call("ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS","h,v3->v3",car,x,y,z)
    if finite(a) and finite(b) and finite(c) then return a,b,c end
    return nil
end
-- On its side or its roof. An angle that cannot be read counts as tilted.
function entry.tilted(car)
    local x,y=call("ENTITY::GET_ENTITY_ROTATION","h,i32->v3",car,2)
    return not (finite(x) and finite(y)) or math.abs(x)>.9 or math.abs(y)>.9
end
-- The state of the car is never a reason to skip the darkening. Only a fade of the
-- game's own is waited for, and for a moment a change of the game script, because
-- only the script that darkens the screen can bring the picture back.
function entry.obstacle()
    if not call("CAMERA::IS_SCREEN_FADED_IN","->b") then return "screen already fading" end
    if entry.steady<1 and entry.wait<.6 then return "game script just changed" end
    return nil
end
function entry.begin(car,ped,out)
    local why=entry.obstacle()
    if why then
        if entry.said~=why then
            entry.said=why
            log((if out then "Exit" else "Entry").." waiting, "..why)
        end
        return false
    end
    local a,b=entry.where(car,ped)
    log(string.format("%s start side=%.2f along=%.2f after s=%.2f speed=%.1f tilted=%s fire=%s script=%s",if out then "Exit" else "Entry",a or 0,b or 0,entry.wait,
        call("ENTITY::GET_ENTITY_SPEED","h->f32",car),tostring(entry.tilted(car)),tostring(call("FIRE::IS_ENTITY_ON_FIRE","h->b",car)),tostring(entry.host)))
    entry.run={car=car,ped=ped,t=0,out=out}
    entry.dark()
    return true
end
function entry.sit(run)
    if not entry.inside(run.ped) then call("TASK::CLEAR_PED_TASKS_IMMEDIATELY","h,b,b->",run.ped,false,false) end
    call("PED::SET_PED_INTO_VEHICLE","h,h,i32->",run.ped,run.car,-1)
end
-- Clearing tasks leaves a seated player seated. The leave task lifts them out, and
-- its warp flag skips the climb. The second try uses the flag of the older games.
local nobody=string.rep("\0",16)
function entry.leave(run,flags,ask)
    ask("TASK::TASK_LEAVE_VEHICLE","h,h,i32,h,u64,i32->",run.ped,run.car,flags,nobody,0,0)
end
-- Whether a straight line from the middle of the car meets a wall or an object.
-- The flags and the option are the ones the game's own scripts pass.
function entry.free(car,x,y,z,tx,ty,tz)
    local ok,open=pcall(function()
        local test=call("SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE","v3,v3,i32,h,i32->i32",x,y,z,tx,ty,tz,81,car,4)
        local hit,a,b,other=buffer.create(16),buffer.create(32),buffer.create(32),buffer.create(32)
        if call("SHAPETEST::GET_SHAPE_TEST_RESULT","i32,buf,buf,buf,buf,b->i32",test,hit,a,b,other,false)~=2 then return true end
        return buffer.readu8(hit,0)==0
    end)
    if not ok and not entry.blind then
        entry.blind=true
        log("Wall check unavailable: "..tostring(open))
    end
    return not ok or open
end
-- Beside the car: driver's side first, then the other side, behind and in front.
-- The first place with nothing solid in between is used, so a car parked against a
-- wall or inside a container never puts the player into it. On its wheels the car's
-- own axes are used, which also follow a slope. On its side or roof the map's are.
entry.spots={{-1.75,-.29},{1.75,-.29},{0,-3.3},{0,3.3}}
function entry.beside(car,ped)
    local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",car,true)
    local tilted=entry.tilted(car)
    local fx,fy=0,1
    if tilted then
        local px,py=call("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS","h,v3->v3",car,0,1,0)
        px,py=px-x,py-y
        local n=math.sqrt(px*px+py*py)
        if n>.2 then fx,fy=px/n,py/n end
    end
    local first,spot
    for i,p in ipairs(entry.spots) do
        local tx,ty,tz
        if tilted then
            local a=p[1]*1.37
            tx,ty,tz=x+fy*a+fx*p[2],y-fx*a+fy*p[2],z+.3
        else
            -- The game adds a metre and a bit, the height of a standing player.
            tx,ty,tz=call("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS","h,v3->v3",car,p[1],p[2],-.42)
        end
        first=first or {tx,ty,tz}
        -- A little further than the place itself, for the width of the player.
        if entry.free(car,x,y,z+.5,tx+(tx-x)*.25,ty+(ty-y)*.25,tz+(if tilted then .2 else .92)) then
            spot={tx,ty,tz}
            if i>1 then log("Left side blocked, place "..i.." used") end
            break
        end
    end
    spot=spot or first
    call("ENTITY::SET_ENTITY_COORDS","h,v3,b,b,b,b,f32->",ped,spot[1],spot[2],spot[3],false,true,true,true,-1)
end
-- Three ways out of the seat, none of them animated. The last one asks for no
-- task at all: moving someone on the map takes them out of their vehicle. In the
-- game that one worked at once in a car standing still, where the two tasks did
-- nothing, so there it comes first. A rolling car starts with the task.
function entry.out(run,turn,ask)
    if not run.order then
        local ok,speed=pcall(call,"ENTITY::GET_ENTITY_SPEED","h->f32",run.car)
        run.order=if ok and finite(speed) and speed>.5 then {1,3,2} else {3,1,2}
        if ask("VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING","h->b",run.car) then
            ask("VEHICLE::SET_VEHICLE_ENGINE_ON","h,b,b,b->",run.car,false,true,false)
        end
        ask("TASK::CLEAR_PED_TASKS_IMMEDIATELY","h,b,b->",run.ped,false,false)
    end
    if not riding(run.ped) then return end
    local way=run.order[(turn-1)%3+1]
    run.way=way
    if way==3 then entry.beside(run.car,run.ped) else entry.leave(run,way*8,ask) end
end
-- Out of the seat is not always out of the car.
function entry.settleOutside(run)
    local car,ped=run.car,run.ped
    local a,b,c=entry.where(car,ped)
    local tilted=entry.tilted(car)
    local speed=call("ENTITY::GET_ENTITY_SPEED","h->f32",car)
    -- A moving car leaves the player behind. That is no reason to fetch them back.
    local behind=if speed>.5 then speed*1.5 else 0
    local fine=a and math.abs(a)<4+behind and math.abs(b)<5+behind
        and (math.abs(a)>1.05 or math.abs(b)>2.75 or (tilted and (c>1.2 or c<-.75)))
        and math.abs(c)<(if tilted then 4 else 2)+behind*.5
    if not fine and tilted then
        -- The car's own axes point anywhere now.
        entry.beside(car,ped)
    elseif not fine then
        local p=entry.stand
        -- Rotation is in radians on this build.
        call("ENTITY::ATTACH_ENTITY_TO_ENTITY","h,h,i32,v3,v3,b,b,b,b,i32->",ped,car,0,
            p[1],p[2],p[3],0,0,entry.turn,false,false,false,false,2)
        call("ENTITY::DETACH_ENTITY","h,b,b->",ped,true,true)
    end
    -- Whoever was lifted out of a moving car must not fly along with it.
    if speed>.5 and not run.thrown then call("ENTITY::SET_ENTITY_VELOCITY","h,v3->",ped,0,0,0) end
    run.spot=string.format("%.2f,%.2f,%.2f%s",a or 0,b or 0,c or 0,if fine then "" else " moved beside the car")
end
function entry.advance(run,ped,dt)
    run.t+=dt
    local car=run.car
    if not isOurs(car) or call("ENTITY::IS_ENTITY_DEAD","h->b",car) then
        entry.finish("car gone")
        if run.out and ped==run.ped and isOurs(car) and riding(ped) then entry.eject(car,ped,"car destroyed") end
        return
    end
    -- Someone who has just thrown themselves out of the car still gets the darkening.
    if ped~=run.ped or (not run.out and not run.acted and call("PED::IS_PED_RAGDOLL","h->b",ped)) then return entry.finish("player down") end
    for _,name in entry.blocked do call("PAD::DISABLE_CONTROL_ACTION","i32,u32,b->",0,vise.joaat(name),true) end
    if not run.acted then
        if not run.out and not run.tight and not riding(ped) and not call("PED::IS_PED_GETTING_INTO_A_VEHICLE","h->b",ped) then return entry.finish("player turned away") end
        if run.t<entry.act then return end
        run.acted,run.held=0,0
        if run.out then
            -- A car still rolling keeps rolling, without its driver.
            run.thrown=not riding(ped)
            entry.out(run,1,call)
        else
            run.sat=true
            entry.sit(run)
            checkingIgnition=.55
        end
        poll=0
        return
    end
    run.acted+=dt
    local there
    if run.out then there=not riding(ped) else there=entry.driving(car,ped) end
    if there then
        if run.held==0 then
            if run.out then entry.settleOutside(run) end
            call("VEHICLE::SET_VEHICLE_DOOR_SHUT","h,i32,b->",car,0,true)
        end
        -- The camera finds its new place while nothing can be seen.
        run.held+=dt
        if run.held<entry.rest then return end
        if not run.out then entry.after={car=car,ped=ped,t=0} end
        -- How dark it got, along the soft curve the game uses for it.
        local dark=.5-.5*math.cos(math.pi*math.min(1,run.t*1000/entry.darken))
        log(string.format("%s done s=%.2f dark=%.0f%% try=%d%s",if run.out then "Exit" else "Entry",run.t,dark*100,1+(run.again or 0),
            if run.spot then string.format(" way=%s spot=%s rolling=%.1f",tostring(run.way),run.spot,call("ENTITY::GET_ENTITY_SPEED","h->f32",car)) else ""))
        if run.out then entry.misses=0 else entry.strikes=0 end
        return entry.finish()
    end
    if run.acted>.85 then
        if not run.out then return entry.finish("seat not taken",true) end
        entry.finish("still seated")
        entry.misses+=1
        if entry.misses>=3 and not entry.direct then
            entry.direct=true
            log("Dark exit off for this session. The player is put out at once")
        end
        return entry.eject(car,ped,"the seat was not left in the dark")
    end
    local again=math.floor(run.acted/(if run.out then .12 else .3)+1e-6)
    if again>(run.again or 0) then
        run.again=again
        if run.out then entry.out(run,again+1,call) else entry.sit(run) end
    end
end
-- Out at any price. Every call may fail on its own without stopping the next, and
-- nothing here needs the screen, so this also works when the darkening does not.
local function try(...)
    local ok,value=pcall(call,...)
    return if ok then value else nil
end
function entry.push(ped,dt)
    if entry.failed and not entry.force and ped and ready then
        local car=entry.exiting(ped)
        if not car then entry.skip=nil
        elseif not entry.skip then entry.eject(car,ped,"it is not available") end
    end
    local f=entry.force
    if not f then return end
    if ped~=f.ped or not isOurs(f.car) then
        entry.force=nil
        log("Exit ended, player or car gone")
        return
    end
    for _,name in entry.blocked do try("PAD::DISABLE_CONTROL_ACTION","i32,u32,b->",0,vise.joaat(name),true) end
    if not riding(ped) then
        entry.force=nil
        pcall(entry.settleOutside,f)
        try("VEHICLE::SET_VEHICLE_DOOR_SHUT","h,i32,b->",f.car,0,true)
        poll=0
        log(string.format("Exit done s=%.2f dark=0%% forced=%d spot=%s",f.t,f.tries,tostring(f.spot)))
        return
    end
    if f.t>=f.due then
        if f.t>4 then
            entry.force=nil
            log("Exit failed, no way out of the seat worked")
            return
        end
        f.tries+=1
        f.due=f.t+.15
        pcall(entry.out,f,f.tries,try)
    end
    f.t+=dt
end
-- Start the engine once the picture is back, unless the game has done it.
function entry.settle(ped,dt)
    local a=entry.after
    a.t=if entry.black then 0 else a.t+dt
    if ped~=a.ped or not isOurs(a.car) or not riding(ped)
        or call("VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING","h->b",a.car) then
        entry.after=nil
        return
    end
    if a.t>entry.brighten/1000+.1 then
        entry.after=nil
        log("Engine start requested")
        call("VEHICLE::SET_VEHICLE_ENGINE_ON","h,b,b,b->",a.car,true,false,false)
    end
end
-- Nothing solid between the car and the player.
function entry.reach(car,ped)
    local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",car,true)
    local tx,ty,tz=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",ped,true)
    return entry.free(car,x,y,z+.5,tx,ty,tz)
end
function entry.approach(car,ped,dt)
    local a,b,c=entry.where(car,ped)
    if not a then return end
    -- If something keeps the player from getting round to the driver's door, the
    -- wait beside the car is long enough to count as arrived.
    local last=entry.last
    entry.last={a,b}
    entry.still=if last and math.sqrt((a-last[1])^2+(b-last[2])^2)<.3*dt then entry.still+dt else 0
    local gap=math.sqrt((a-entry.door[1])^2+(b-entry.door[2])^2)
    -- The same at the passenger's door, but not through a wall.
    if gap>=1.7 and math.sqrt((a-entry.other[1])^2+(b-entry.other[2])^2)<1.7 and entry.reach(car,ped) then gap=0 end
    -- A car on its side has its door above or below, not beside.
    if entry.tilted(car) and math.sqrt(a*a+b*b+c*c)<3.5 then gap=0 end
    local near=math.sqrt(a*a+b*b)<4.5
    -- In a container or between two walls nobody can get to the door. No wait there.
    if near and entry.still>.2 and entry.boxed==nil then
        local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",car,true)
        local tx,ty,tz=call("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS","h,v3->v3",car,-1.75,-.29,.5)
        entry.boxed=not entry.free(car,x,y,z+.5,tx,ty,tz)
    end
    if gap<1.7 or (near and entry.still>(if entry.boxed then .3 else 2.5)) then entry.begin(car,ped,false) end
end
-- The car the player is getting out of. Kept from the first tick, because the seat
-- may be left before the car stops.
function entry.exiting(ped)
    local mine=entry.leaving or (seated and driver and occupiedCar)
    entry.leaving=if mine and isOurs(mine) and call("AITRANSPORT::IS_PED_EXITING_TRANSPORT","h,h->b",ped,mine) then mine else nil
    return entry.leaving
end
-- An exit asked for. The player sits still until the screen can go dark.
function entry.await(ped,dt)
    local h=entry.hold
    h.t+=dt
    entry.wait+=dt
    if ped~=h.ped or not isOurs(h.car) then entry.hold=nil return end
    for _,name in entry.blocked do call("PAD::DISABLE_CONTROL_ACTION","i32,u32,b->",0,vise.joaat(name),true) end
    if entry.direct then return entry.eject(h.car,ped,"it failed before") end
    if entry.begin(h.car,ped,true) then entry.hold=nil
    elseif h.t>.7 then entry.eject(h.car,ped,entry.said) end
end
-- With a wall on both sides, as in the delivery's container, the game may find no way
-- to the driver's door and do nothing. The same button then works from the nose or
-- the tail: if the game has not started within a moment, the script does it.
-- The same beside the car, where the game may find a door closed: soon on the
-- passenger's side, and on the driver's only if the game does nothing at all.
function entry.tight(ped,dt)
    local w=entry.want
    if not w then
        if not call("PAD::IS_CONTROL_JUST_PRESSED","i32,u32->b",0,vise.joaat("INPUT_ENTER")) or riding(ped) then return end
        local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",ped,true)
        local car=call("VEHICLE::GET_CLOSEST_VEHICLE","v3,f32,u64,i32->h",x,y,z,5,model,70)
        if not isOurs(car) or entry.shut(car,true) or call("ENTITY::GET_ENTITY_SPEED","h->f32",car)>.5 or entry.tilted(car) then return end
        local a,b=entry.where(car,ped)
        local side=a and math.abs(a)>.6 and math.abs(a)<2.8 and math.abs(b)<2.4
        if not a or not side and (math.abs(a)>1.6 or math.abs(b)<2.4 or math.abs(b)>4.4) then return end
        if vise.native.handle_valid(call("VEHICLE::GET_PED_IN_VEHICLE_SEAT","h,i32->h",car,-1)) then return end
        if side then
            -- Not for the car parked next to it, and not with the back turned.
            if calm.t<=0 and call("VEHICLE::GET_CLOSEST_VEHICLE","v3,f32,u64,i32->h",x,y,z,5,"0x0000000000000000",70)~=car then return end
            local cx,cy,cz=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",car,true)
            local _,ahead=call("ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS","h,v3->v3",ped,cx,cy,cz)
            if not finite(ahead) or ahead<0 or not entry.reach(car,ped) then return end
        else
            x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",car,true)
            for _,side in {-1.75,1.75} do
                local tx,ty,tz=call("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS","h,v3->v3",car,side,-.29,.5)
                if entry.free(car,x,y,z+.5,tx,ty,tz) then return end
            end
        end
        entry.want={car=car,ped=ped,t=0,wait=if not side then .4 elseif a>0 then .25 else 1.5,side=side}
        return
    end
    w.t+=dt
    if ped~=w.ped or not isOurs(w.car) or w.t>w.wait+1.1 or call("PED::IS_PED_GETTING_INTO_A_VEHICLE","h->b",ped) or riding(ped) then entry.want=nil return end
    -- Walked off meanwhile.
    if w.side then
        local a,b=entry.where(w.car,ped)
        if not a or math.abs(a)>3.4 or math.abs(b)>3 then entry.want=nil return end
    end
    if w.t>w.wait and entry.begin(w.car,ped,false) then
        entry.run.tight=true
        entry.want=nil
        log(if w.side then "Entry beside the car, not started by the game" else "Entry from the open end, no way to the door")
    end
end
function entry.watch(ped,dt)
    local car,out=nil,false
    if call("PED::IS_PED_GETTING_INTO_A_VEHICLE","h->b",ped) then
        entry.leaving=nil
        if not entry.byGame then car=call("PED::GET_VEHICLE_PED_IS_ENTERING","h,b->h",ped,false) end
    else
        car=entry.exiting(ped)
        out=car~=nil
    end
    if not car or not isOurs(car) then
        entry.skip,entry.said,entry.last,entry.boxed=nil,nil,nil,nil
        entry.wait,entry.still=if entry.want then entry.wait+dt else 0,0
        if not entry.loose then
            local ok,err=pcall(entry.tight,ped,dt)
            if not ok then
                entry.loose=true
                log("Entry from the open end unavailable: "..tostring(err))
            end
        end
        return
    end
    entry.want=nil
    if not out and entry.shut(car) then
        if not entry.skip then log("Entry refused, the car is locked") end
        entry.skip=true
        call("TASK::CLEAR_PED_TASKS_IMMEDIATELY","h,b,b->",ped,false,false)
        return
    end
    if entry.skip then return end
    if out then
        entry.hold={car=car,ped=ped,t=0}
        entry.wait=0
        -- Ends the game's own way out before any of it can be seen.
        call("TASK::CLEAR_PED_TASKS_IMMEDIATELY","h,b,b->",ped,false,false)
        return entry.await(ped,0)
    end
    entry.wait+=dt
    entry.approach(car,ped,dt)
end
function entry.step(ped,dt)
    local host=call("SCRIPT::GET_ID_OF_THIS_THREAD","->i32")
    entry.steady=if host==entry.host then entry.steady+dt else 0
    entry.host=host
    if entry.run then return entry.advance(entry.run,ped,dt) end
    -- A refused call must not leave the screen dark. Ask again.
    entry.light()
    if entry.force then return end
    if entry.after then entry.settle(ped,dt) end
    if entry.hold then return entry.await(ped,dt) end
    if ped and ready and not entry.failed then entry.watch(ped,dt) end
end

-- The window stays up. Its control is the one the game shares between a roof and
-- the windows, and this car has no roof to fold. Closing a closed window does
-- nothing in the game, so asking on every tick only undoes something else opening it.
local window={}
function window.keep(car)
    call("PAD::DISABLE_CONTROL_ACTION","i32,u32,b->",0,vise.joaat("INPUT_VEH_ROOF"),true)
    call("VEHICLE::ROLL_UP_WINDOW","h,i32->",car,0)
    call("VEHICLE::ROLL_UP_WINDOW","h,i32->",car,1)
    if not window.noted then
        window.noted=true
        log("Window kept closed")
    end
end
-- The car's own name, on the down button and in WAiNK. The game shows it from two
-- label hashes in the vehicle record. They are new, so the game has no words for
-- them, and the runtime's own list of vehicle names cannot be used: it hooks a game
-- function that the runtime already hooks for its screens, and is turned away. Both
-- ways the game reads words are answered here instead.
local title={wait=0,tries=0,rows={{"vsdk_make_cadvsr23","Cadillac"},{"vsdk_name_cadvsr23","V-Series R"}}}
function title.set(dt)
    title.wait-=dt
    if title.done or title.wait>0 then return end
    title.wait=1
    title.tries+=1
    local ui=vise.gameui
    local screens,plain,why=0,0,nil
    for _,row in ipairs(title.rows) do
        -- text_override, because text_set turns down words the game seems to know,
        -- and it seems to know them once the second way below has answered.
        if type(ui)=="table" and type(ui.text_override)=="function" then
            local ok,done,reason=pcall(ui.text_override,vise.joaat(row[1]),row[2])
            if ok and done==true then screens+=1 else why=if ok then reason else done end
        else why="no text bridge" end
    end
    title.done=screens==2 or title.tries>=30
    if title.done then
        for _,row in ipairs(title.rows) do
            local words=buffer.create(#row[2]+1)
            buffer.writestring(words,0,row[2])
            local ok,done=pcall(call,"VISE::_TEXT_SET","u64,buf->i32",vise.joaat(row[1]),words)
            if ok and done==1 then plain+=1 elseif not ok then why=done end
        end
    end
    if title.done or title.tries==1 then
        log(string.format("Name on screen=%d/2 plain=%d/2 try=%d%s",screens,plain,title.tries,if why then " "..tostring(why) else ""))
    end
end
function title.check(car)
    if title.checked then return end
    title.checked=true
    local ok,text=pcall(function()
        return string.format("make=%08X name=%08X",call("VEHICLE::_GET_VEHICLE_MAKE_NAME_HASH","h->u32",car),call("VEHICLE::_GET_VEHICLE_NAME_HASH","h->u32",car))
    end)
    log("Name asked by the game "..(if ok then text else "not readable"))
end

local function hardware(ped,dt)
    if not ped then clearMotion() return end
    scan-=dt
    scanLeft=math.max(0,scanLeft-dt)
    sample-=dt
    if sample>0 and not seated then return end
    local getting=call("PED::IS_PED_GETTING_INTO_A_VEHICLE","h->b",ped)
    local car=occupiedCar
    if getting then
        car=call("PED::GET_VEHICLE_PED_IS_ENTERING","h,b->h",ped,false)
        if not isOurs(car) then clearMotion() return end
        -- Briefly sample seat entry on every gameplay tick so ignition
        -- cannot be delayed by the normal 400 ms on-foot poll.
        checkingIgnition=.55
    elseif not car then
        if scan<=0 and scanLeft>0 then
            scan=.25
            local x,y,z=call("ENTITY::GET_ENTITY_COORDS","h,b->v3",ped,true)
            if finite(x) and finite(y) and finite(z) then
                car=call("VEHICLE::GET_CLOSEST_VEHICLE","v3,f32,u64,i32->h",x,y,z,14,model,70)
            end
        elseif scanLeft>0 then
            car=nearCar
        end
    end
    if not isOurs(car) or call("ENTITY::IS_ENTITY_DEAD","h->b",car) then
        clearMotion()
        sample=.055
        return
    end
    local changed=nearCar~=car
    if changed then
        clearMotion()
        nearCar=car
        nextSnapshot=1.15
    end
    local exiting=seated and call("AITRANSPORT::IS_PED_EXITING_TRANSPORT","h,h->b",ped,car)
    local interacting=getting or exiting or entry.busy()
    motionSafe=driver and not interacting and car==occupiedCar
    keep-=dt
    if keep<=0 or seated~=onBoard then
        retain(car)
        oneSeat.keep(car,ped)
        onBoard=seated
        keep=1.5
        if changed then log("Both doors and running gear secured on cadvsr23") end
    end
    if interacting or not driver then
        movingGrace=0
    elseif call("ENTITY::GET_ENTITY_SPEED","h->f32",car)>2.0 then
        movingGrace=.38
    else
        movingGrace=math.max(0,movingGrace-dt)
    end
    if sample<=0 or interacting or movingGrace>0 then
        local moving=movingGrace>0
        -- The driver's door stays shut while the screen is dark.
        for i=if entry.busy() then 1 else 0,1 do moveDoor(car,i,interacting,moving,if interacting or moving then dt else .10) end
        sample=if interacting then 0 else .10
    end
    if not driver or getting or exiting then
        nextSnapshot=.9
    elseif not captured.failed and not (captured.centre and captured.negative and captured.positive and captured.motion==3) then
        nextSnapshot-=dt
        if nextSnapshot<=0 then
            nextSnapshot=.33
            local ok,err=pcall(observe,car,ped)
            if not ok then
                captured.failed=true
                log("Fit readings unavailable: "..tostring(err))
            end
        end
    end
end
-- Read only. The stock Emerus record gives 89.6 m/s, the Cadillac's own gives 96.
local handlingNoted=false
local function noteHandling(car)
    if handlingNoted then return end
    handlingNoted=true
    local ok,top=pcall(call,"VEHICLE::GET_VEHICLE_ESTIMATED_MAX_SPEED","h->f32",car)
    if ok and finite(top) then
        log(string.format("Handling estimated top speed m/s=%.2f km/h=%.0f",top,top*3.6))
    else
        log("Handling estimate not readable")
    end
end
local function checkDriving(ped)
    if not ped or not riding(ped) then
        resetSeat()
        return
    end
    local car = call("PED::GET_VEHICLE_PED_IS_USING", "h,b->h", ped, false)
    if not isOurs(car) or call("ENTITY::IS_ENTITY_DEAD","h->b",car) then
        voice.other(car)
        resetSeat()
        return
    end
    if car ~= occupiedCar then resetSeat() end
    if not seated then
        occupiedCar = car
        seated = true
        log("Confirmed occupant in cadvsr23, exact model")
    end
    local ok,occupied = pcall(call, "VEHICLE::GET_PED_IN_VEHICLE_SEAT", "h,i32->h", car, -1)
    if not ok or occupied ~= ped then
        driver = false
        rolling = false
        stopSound()
        return
    end
    if not driver then
        driver = true
        captured={}
        nextSnapshot=1.15
        log("Confirmed player in driver seat")
        noteHandling(car)
        title.check(car)
    end
    local running = call("VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING", "h->b", car)
    if not running then checkingIgnition=.16 end
    sound(car,running)
    if not rolling and running
        and call("VEHICLE::IS_VEHICLE_ON_ALL_WHEELS", "h->b", car) then
        local speed = call("ENTITY::GET_ENTITY_SPEED", "h->f32", car)
        if speed > 1 then
            rolling = true
            log("Confirmed engine running, all wheels grounded, speed m/s=" .. tostring(speed))
        end
    end
end
-- With the test menu in the game, F3 is the menu's. It asks for the car from there.
function entry.menu()
    local ok,there=pcall(function() return vise.exports.has("garage.menu") end)
    return ok and there==true
end
pcall(function() vise.events.on("garage:cadillac",function() entry.asked=true end) end)
local function step(dt)
    if not vise.native.available() then
        resetPhone()
        panel.clear()
        damageState=nil
        if seated then resetSeat() end
        clearMotion()
        lastClock=nil
        poll=0
        return
    end
    if holdAudio(dt) then entry.drop() resetPhone() return end
    checkingIgnition=math.max(0,checkingIgnition-dt)
    shiftCooldown=math.max(0,shiftCooldown-dt)
    if shot then
        local v=shot
        v.elapsed+=dt
        local ok,valid=pcall(function()
            if v.elapsed>=v.duration or not driver or occupiedCar~=v.car or not isOurs(v.car) then return false end
            local x,y,z=call("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS","h,v3->v3",v.car,0,-.927,.157)
            return vise.audio.move(v.id,x,y,z)~=false
        end)
        if not ok or not valid then stopShot() end
        if v.start and v.elapsed+1e-6>=bindAt and not soundId then poll=0 end
    end
    poll -= dt
    cooldown = math.max(0,cooldown-dt)
    local press = false
    entry.asked = nil
    if poll <= 0 or press then
        local status,ok = inspect()
        if status ~= previous then
            previous = status
            log(status)
        end
        ready = ok
        if ready then checkDriving(player()) else resetSeat() end
        poll = if seated then .095 elseif ready then .40 else 3
    end
    keepHold(dt)
    voice.step(dt)
    phoneTick(dt)
    panelTick(dt)
    if ready and checkingIgnition>0 and not ignitionDone and not soundId then poll=0 end
    motionSafe=false
    if ready or entry.busy() or entry.black or entry.after then
        local ok,err=pcall(entry.step,player(),dt)
        if not ok then
            entry.failed=true
            entry.after=nil
            entry.drop(true)
            if not entry.noted then
                entry.noted=true
                log("Dark entry unavailable: "..tostring(err))
            end
        end
        ok,err=pcall(entry.push,player(),dt)
        if not ok then
            entry.force=nil
            if not entry.warned then
                entry.warned=true
                log("Forced exit unavailable: "..tostring(err))
            end
        end
    end
    if ready and not assistFailed then
        local ok,err=pcall(hardware,player(),dt)
        if not ok then
            assistFailed=true
            log("Hardware assist unavailable: "..tostring(err))
        end
    elseif not ready then
        clearMotion()
    end
    if ready then title.set(dt) end
    if ready and driver and occupiedCar and not window.failed then
        local ok,err=pcall(function()
            -- The player may have left the car earlier in this very tick.
            local ped=player()
            if ped and riding(ped) then window.keep(occupiedCar) end
        end)
        if not ok then
            window.failed=true
            log("Window lock unavailable: "..tostring(err))
        end
    end
    if checkingIgnition>0 and not driver then poll=0 end
    if ready then effects(dt) else damageState=nil lightState=nil end
    if phase == "idle" then
        if not press or cooldown > 0 then return end
        if not ready then
            notice("Cadillac is missing from the vehicle registry. Check vise.log.")
            return
        end
        local ped = player()
        if not ped or riding(ped) then
            notice("Stand on foot facing a clear stretch of road.")
            return
        end
        call("STREAMING::REQUEST_MODEL", "u64->", model)
        requested = true
        phase = "loading"
        retry = 0
        elapsed = 0
        log("Requested model " .. model)
        return
    end
    elapsed += dt
    if phase == "accepted" then
        if elapsed >= 4 then release() end
        return
    end
    if not ready or elapsed > 20 then
        local reason = if phase == "loading" then "Model loading failed" else "Vehicle queue timed out"
        release()
        notice(reason .. ". Check vise.log.")
        return
    end
    retry -= dt
    if retry > 0 then return end
    retry = 0.15
    if not call("STREAMING::HAS_MODEL_LOADED", "u64->b", model) then return end
    if phase == "loading" then
        log("Model streamed")
        phase = "queued"
    end
    local ped = player()
    if not ped or riding(ped) then
        release()
        log("Cancelled before creation because the player left the on-foot state")
        return
    end
    local x,y,z = call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true)
    local dx,dy = call("ENTITY::GET_ENTITY_FORWARD_VECTOR", "h->v3", ped)
    if not (finite(x) and finite(y) and finite(z) and finite(dx) and finite(dy)) then
        release()
        log("Cancelled due to invalid player coordinates")
        return
    end
    local length = math.sqrt(dx*dx+dy*dy)
    if length < 0.1 then
        release()
        log("Cancelled due to unknown heading")
        return
    end
    local ok,accepted = pcall(call, "VISE::_CREATE_VEHICLE", "u64,v3,f32->i32",
        model, x + 7*dx/length, y + 7*dy/length, z + 0.5, math.atan2(-dx,dy))
    if ok and accepted == 0 then return end
    if ok and accepted == 1 then
        calm.making()
        phase = "accepted"
        scan=0
        scanLeft=18
        sample=0
        elapsed = 0
        cooldown = 10
        notice("Cadillac request accepted. Look seven metres ahead.")
        return
    end
    release()
    log("Create response " .. tostring(accepted))
    notice("Cadillac creation failed.")
end

vise.on_tick(function(dt)
    if stopped then return end
    if vise.native.available() then pcall(calm.tick,dt) end
    local ok,err = pcall(step,dt)
    if not ok then
        stopped = true
        entry.drop()
        releasePhone()
        panelOver()
        resetSeat()
        release()
        log("Script stopped after a native error. " .. tostring(err))
    end
end)
vise.on_unload(function()
    stopped = true
    if vise.native.available() then entry.drop() end
    releasePhone()
    if vise.native.available() then panelOver() voice.off() end
    resetSeat()
    if vise.native.available() then release() end
end)
log("Ready to check registry for " .. model)
