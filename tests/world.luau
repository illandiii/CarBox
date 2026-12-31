-- A small game for the tests: a street with solid boxes, a phone, a bank, a calendar and saves.
-- tests/run.py puts it in front of the tests. Nothing here talks to a real game.
local checks=0
local function rot(x,y,a) local c,s=math.cos(a),math.sin(a) return x*c-y*s,x*s+y*c end
-- The street: it runs along y, ten metres wide, its middle 30 m from where the player stands.
-- Next to it the pavement, 15 cm higher.
local STREET,HALF=30,5
-- The calendar moves by hand: w.later(minutes). The game counts months from 0.
local LONG={31,28,31,30,31,30,31,31,30,31,30,31}
local function calendar(w,opt)
    w.testing=opt.testing
    w.math,w.buzz,w.calls,w.memory=math,0,{},{read=function() return nil end}
    w.year,w.month,w.day,w.hour,w.minute=2026,opt.month or 5,opt.day or 12,14,5
    w.bank,w.reason=opt.bank or 5000000,opt.reason
    function w.later(minutes)
        w.minute+=minutes
        while w.minute>59 do w.minute-=60 w.hour+=1 end
        while w.hour>23 do
            w.hour-=24 w.day+=1
            if w.day>LONG[w.month+1] then w.day=1 w.month+=1 if w.month>11 then w.month=0 w.year+=1 end end
        end
    end
end
-- The home screen, as VISE describes it: tiles, launches, the claim on the glass.
local function phoneOf(w,opt)
    w.tiles,w.home,w.dots,w.token={},true,{},0
    return {
        app_add=function(key,label,icon)
            assert(key=="carbox" and label=="CarBox" and icon==555)
            -- The same name again gives the same tile, and draws it when the icons are still open.
            for id in w.tiles do assert(w.fill,"a second tile") w.fill=false return id end
            w.next+=1 w.tiles[w.next]=label return w.next end,
        app_remove=function(id) assert(w.tiles[id]) w.tiles[id]=nil return true end,
        app_dot=function(id,on) assert(w.tiles[id] and type(on)=="boolean") w.dots[id]=on return true end,
        app_poll=function(id)
            if w.appsOff then return nil,"unavailable" end
            if not w.tiles[id] then return nil,"not_found" end
            if w.launch then w.launch=false return id end
            return nil end,
        overlay_set=function(id,on,label) assert(w.tiles[id]) if opt.noClaim then return false end w.token=if on then id else 0 return true end,
        screen_state=function() return {home_active=w.home,overlay_token=w.token,home_fill_active=w.home and w.fill==true,native_overlay_busy=w.token~=0} end,
    }
end
local function exportsOf(w,opt)
    w.exports=opt.exports or {}
    return {list=function() local l={} for n in w.exports do table.insert(l,n) end table.sort(l) return l end,
        call=function(n) return w.exports[n]() end,provide=function(n,f) w.exports[n]=f end}
end
-- Stands for phone-canvas.asi: takes pages, keeps the last one, says it is on the glass.
local function eventsOf(w,opt)
    local on={}
    w.pages,w.queue=0,{}
    return {on=function(n,f) on[n]=f end,emit=function(n,d)
        w.sent=w.now
        if n=="phone_canvas:show" then
            assert(d.app=="carbox" and d.page>(w.number or 0) and #d.parts>0)
            local size=0
            for _,p in ipairs(d.parts) do assert(#p<4096,"a string over 4 KiB") size+=#p end
            assert(size<30000,"an event over 32 KiB")
            w.number,w.pages,w.page=d.page,w.pages+1,table.concat(d.parts,"\n")
            if opt.noPlugin then return end
            local page=d.page
            table.insert(w.queue,function()
                if opt.noGlass then on["phone_canvas:failed"]({app="carbox",page=page,why="test"})
                else on["phone_canvas:shown"]({app="carbox",page=page}) end
            end)
        elseif n=="phone_canvas:hold" then assert(w.page and d.page==w.number)
        elseif n=="phone_canvas:hide" then w.page=nil
        elseif n=="carbox:look" then assert(#d.car==32) w.look=d
        elseif n=="livery_swap:want" then
            assert(string.match(d.folder,"^[%w_/%-]+$") and string.match(d.look,"^[%w_%-]+$"))
            w.livery,w.liveries,w.liveryAt=d.look,(w.liveries or 0)+1,w.now
        elseif n=="carbox:painted" then
            assert(type(d.model)=="string" and type(d.look)=="string" and type(d.item)=="number")
            w.painted=d
            if on[n] then on[n](d) end
        else error("unexpected event "..n) end
    end}
end
local function world(opt)
    opt=opt or {}
    local w={logs={},notices={},news={},rings=0,cars={},x=0,y=-500,z=5,now=0,blips={},models={},asked={},next=0,opt=opt,saves=opt.saves or {},gen=opt.gen or 0,
        held={},yaw=0,lang=opt.lang or 0x16E0B732,nodes=opt.nodes or {},ped="PPPPPPPPPPPPPPPP",dead=false,mission=false}
    calendar(w,opt)
    w.liverySaves={}
    w.textKeysMade,w.script={},1
    w.models.mm_testcar={boxes={},lo={-.98,-2.2,-.5},hi={.98,2.2,.85},car=true}
    w.models.mm_cadvsr23={boxes={},lo={-1.08,-2.795,-.51},hi={1.08,2.615,.965},car=true}
    if opt.noCar then w.models.mm_cadvsr23=nil end
    -- One of each for every script that is started: the app, the Cadillac.
    local ticks,unloads={},{}
    local function tick(dt) for _,f in ticks do f(dt) end end
    local function unload(why) for _,f in unloads do f(why) end end
    local function id(p) w.next+=1 return string.sub(p..tostring(w.next).."................",1,16) end
    local function hitBox(b,x,y,z,dx,dy,dz)
        local a,c=0,1
        for _,v in {{x,dx,b[1],b[2]},{y,dy,b[3],b[4]},{z,dz,b[5],b[6]}} do
            if math.abs(v[2])<1e-9 then if v[1]<v[3] or v[1]>v[4] then return nil end
            else
                local p,q=(v[3]-v[1])/v[2],(v[4]-v[1])/v[2]
                if p>q then p,q=q,p end
                a,c=math.max(a,p),math.min(c,q)
                if a>c then return nil end
            end
        end
        return a
    end
    local function cast(x,y,z,tx,ty,tz)
        local best=2
        local dx,dy,dz=tx-x,ty-y,tz-z
        if z>4 and tz<4 then best=(z-4)/(z-tz) end
        for _,b in opt.things or {} do
            local t=hitBox(b,x,y,z,dx,dy,dz)
            if t and t<best then best=t end
        end
        return if best<=1 then best else nil
    end
    local function call(name,sig,...)
        local a={...}
        if opt.broken==name then error("simulated fault") end
        w.calls[name]=(w.calls[name] or 0)+1
        if name=="PLAYER::PLAYER_PED_ID" then return if w.dead then nil else w.ped
        elseif name=="CLOCK::GET_CLOCK_YEAR" then return w.year
        elseif name=="CLOCK::GET_CLOCK_MONTH" then return w.month
        elseif name=="CLOCK::GET_CLOCK_DAY_OF_MONTH" then return w.day
        elseif name=="CLOCK::GET_CLOCK_HOURS" then return w.hour
        elseif name=="CLOCK::GET_CLOCK_MINUTES" then return w.minute
        elseif name=="VISE::_GET_BANK_BALANCE" then assert(sig=="u32->i64" and a[1]==0) return w.bank
        elseif name=="VISE::_BANK_DEBIT" then
            assert(sig=="i64->i64" and a[1]>0 and a[1]%1==0)
            -- The car must already be in the save when the money goes.
            assert(string.find(w.saves[w.gen],",done,0,0,",1,true))
            if w.debit then return w.debit end
            if w.bank<a[1] then return 0 end
            w.bank-=a[1] w.paid=(w.paid or 0)+a[1] return a[1]
        elseif name=="MISC::_GET_PAUSE_STATE_FLAGS" then return w.paused==true
        elseif name=="CAMERA::IS_SCREEN_FADED_IN" then return w.black~=true
        elseif name=="ENTITY::GET_ENTITY_MODEL" then if a[1]==w.ped then return w.who or "jason" end return if w.cars[a[1]] then w.cars[a[1]].model or "mm_cadvsr23" else nil
        elseif name=="ENTITY::GET_ENTITY_SPEED" then assert(sig=="h->f32") return w.cars[a[1]].speed or 0
        elseif name=="PED::GET_VEHICLE_PED_IS_USING" then assert(sig=="h,b->h" and a[1]==w.ped) return w.seat
        elseif name=="VISE::_ADD_CASH" then
            assert(sig=="u32,i64->i64" and (a[1]==0x96F2DE61 or a[1]==0x545AA73A) and a[2]>=0)
            if w.noMoney then return -1 end
            if a[1]==0x545AA73A then assert(a[2]==0,"the bank keeps its own books") return w.bank end
            w.wallet=(w.wallet or 0)+a[2]
            return w.wallet
        elseif name=="VISE::_BANK_CREDIT" then
            assert(sig=="i64->i64" and a[1]>0)
            w.credits=(w.credits or 0)+1
            if w.credit then return w.credit end
            w.bank+=a[1] return a[1]
        elseif name=="VISE::_GET_TEXT_LABEL" then
            assert(sig=="u32,buf,i32->i32" and a[3]==256)
            local t=w.labels and w.labels[a[1]] or "Register"
            buffer.writestring(a[2],0,t) return #t
        elseif name=="VISE::_SET_TEXT_LABEL" then assert(sig=="u32,buf->b") w.labels=w.labels or {} w.labels[a[1]]=buffer.readstring(a[2],0,buffer.len(a[2])-1) return true
        elseif name=="VISE::_CLEAR_TEXT_LABEL" then assert(sig=="u32->b") if w.labels then w.labels[a[1]]=nil end return true
        elseif name=="ENTITY::DOES_ENTITY_EXIST" then return a[1]==w.ped or w.cars[a[1]]~=nil
        elseif name=="ENTITY::IS_ENTITY_DEAD" then return w.cars[a[1]]~=nil and w.cars[a[1]].wreck==true
        elseif name=="ENTITY::GET_ENTITY_COORDS" then
            assert(sig=="h,b->v3")
            if a[1]==w.ped then
                if w.seat then local c=w.cars[w.seat] return c.x,c.y,c.z end
                return w.x,w.y,w.z
            end
            local e=w.cars[a[1]]
            return e.x,e.y,e.z
        elseif name=="ENTITY::SET_ENTITY_COORDS_NO_OFFSET" then
            assert(sig=="h,v3,b,b,b,f32->" and w.cars[a[1]] and w.seat~=a[1])
            local e=w.cars[a[1]] e.x,e.y,e.z=a[2],a[3],a[4] e.moves=(e.moves or 0)+1
        elseif name=="ENTITY::SET_ENTITY_ROTATION" then
            assert(sig=="h,v3,i32,b->" and a[2]==0 and a[3]==0 and a[5]==2 and math.abs(a[4])<20)
            w.cars[a[1]].yaw=a[4]
        elseif name=="SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE" then
            assert(sig=="v3,v3,i32,h,i32->i32" and (a[7]==81 or a[7]==83) and a[8]==w.ped and a[9]==4)
            local t=cast(a[1],a[2],a[3],a[4],a[5],a[6])
            w.hit=if t then {a[1]+(a[4]-a[1])*t,a[2]+(a[5]-a[2])*t,a[3]+(a[6]-a[3])*t} else nil
            return 9
        elseif name=="SHAPETEST::GET_SHAPE_TEST_RESULT" then
            assert(sig=="i32,buf,buf,buf,buf,b->i32" and a[1]==9)
            if w.rayBroken then return 1 end
            buffer.writeu8(a[2],0,if w.hit then 1 else 0)
            if w.hit then for i=1,3 do buffer.writef32(a[3],i*4-4,w.hit[i]) end end
            return 2
        elseif name=="MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD" then
            assert(sig=="v3,buf,buf->b")
            if w.sea then return false end
            buffer.writef32(a[4],0,if math.abs(a[1]-STREET)<HALF then 4 else 4.15)
            return true
        elseif name=="LOCALIZATION::GET_CURRENT_LANGUAGE" then assert(sig=="->u32") return w.lang
        elseif name=="ENTITY::GET_ENTITY_HEADING" then return w.yaw
        elseif name=="PAD::DISABLE_CONTROL_ACTION" then assert(sig=="i32,u32,b->" and a[1]==0 and type(a[3])=="boolean") w.held[a[2]]=w.now
        elseif name=="PAD::SET_CONTROL_SHAKE" then assert(w.pad) w.shakes=(w.shakes or 0)+1
        elseif name=="GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD" then
            -- What the camera sees: 45 degrees to both sides of where the player looks.
            local x,y=rot(a[1]-w.x,a[2]-w.y+3,-w.yaw)
            if y<=0 then return false end
            buffer.writef32(a[4],0,.5+x/y/2) buffer.writef32(a[5],0,.5)
            return true
        elseif name=="CAMERA::GET_GAMEPLAY_CAM_COORD" then return w.x,w.y-3,w.z+1
        elseif name=="STREAMING::IS_MODEL_VALID" then return w.models[a[1]]~=nil
        elseif name=="STREAMING::REQUEST_MODEL" then w.asked[a[1]]=w.now
        elseif name=="STREAMING::HAS_MODEL_LOADED" then return w.asked[a[1]]~=nil and w.now-w.asked[a[1]]>.3 and a[1]~=opt.neverLoads
        elseif name=="STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED" then w.asked[a[1]]=nil
        elseif name=="MISC::GET_MODEL_DIMENSIONS" then
            assert(sig=="u64,buf,buf->")
            local m=w.models[a[1]]
            for i=1,3 do buffer.writef32(a[2],i*4-4,m.lo[i]) buffer.writef32(a[3],i*4-4,m.hi[i]) end
        elseif name=="VISE::_CREATE_VEHICLE" then
            assert(sig=="u64,v3,f32->i32" and w.models[a[1]].car and w.asked[a[1]])
            w.cars[id("C")]={model=a[1],x=a[2],y=a[3],z=a[4],yaw=a[5],at=w.now}
            w.carsMade=(w.carsMade or 0)+1
            return 1
        elseif name=="VEHICLE::GET_CLOSEST_VEHICLE" then
            assert(sig=="v3,f32,u64,i32->h" and a[6]==70)
            for h,e in w.cars do if (a[5]==0 or (e.model or "mm_cadvsr23")==a[5]) and w.now-e.at>.2 and math.sqrt((e.x-a[1])^2+(e.y-a[2])^2+(e.z-a[3])^2)<a[4] then return h end end
            return nil
        elseif name=="VISE::_PHONE_NOTIFY" then
            assert(sig=="u32,buf,buf,buf,u32,u64,u32->u32" and #a==7 and a[1]=="carbox" and a[5]==0 and a[6]==555 and a[7]>0 and a[7]<=60000)
            local function read(b) local n=buffer.len(b)-1 assert(n>0 and n<=255 and buffer.readu8(b,n)==0) return buffer.readstring(b,0,n) end
            assert(read(a[2])=="CarBox" and read(a[3])=="CarBox")
            w.offered=(w.offered or 0)+1
            if opt.noCards or w.noCards then return 0 end
            table.insert(w.news,read(a[4]))
            return #w.news
        elseif name=="VISE::_PHONE_PLAY_SOUND" then assert(sig=="u32->b" and a[1]==0x175D347A) w.rings+=1 return true
        elseif name=="VEHICLE::SET_VEHICLE_DOORS_LOCKED" then
            assert(sig=="h,i32->" and w.cars[a[1]] and a[2]==1)
            w.cars[a[1]].lock=a[2]
        elseif name=="VEHICLE::_ADD_MOD_ITEM_TO_VEHICLE" then
            assert(sig=="h,u32,b->" and w.cars[a[1]] and a[3]==false)
            local c=w.cars[a[1]] c.items=c.items or {} table.insert(c.items,a[2])
        elseif name=="VEHICLE::_GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE" then
            assert(sig=="h,u32->u32" and w.cars[a[1]] and a[2]==0xFDB508CB)
            local n=w.cars[a[1]].paint or 0x715FD87B
            return if n>=0x80000000 then n-0x100000000 else n
        elseif name=="VEHICLE::_GET_PURCHASABLE_PAINT_RGB" then
            assert(sig=="u32,buf,buf,buf->b" and a[1]>0)
            local c=w.paints and w.paints[a[1]]
            if not c then return false end
            w.asks=(w.asks or 0)+1
            for i=1,3 do buffer.writei32(a[i+1],0,c[i]) end
            return true
        elseif name=="VEHICLE::SET_VEHICLE_ENGINE_ON" then assert(a[2]==false)
        elseif name=="PED::IS_PED_IN_ANY_VEHICLE" then return w.seat~=nil
        elseif name=="MAP::BLIP_ADD_FOR_COORDS" then assert(sig=="u32,v3->i32") if opt.noStyle==a[1] then return 0 end w.next+=1 w.blips[w.next]={x=a[2],y=a[3],style=a[1],by=w.script} return w.next
        elseif name=="MAP::GET_BLIP_COORDS" then assert(sig=="i32->v3") local b=w.blips[a[1]] if b then return b.x,b.y,4 end return 0,0,0
        elseif name=="MAP::_BLIP_SET_TEXT_BY_HASH" then assert(sig=="i32,u32->" and w.textKeysMade[a[2]]) w.blips[a[1]].text=w.textKeysMade[a[2]]
        elseif name=="MAP::SET_BLIP_SPRITE" then assert(sig=="i32,u32,b->" and a[2]==0x682549AA) w.blips[a[1]].sprite=a[2]
        elseif name=="MAP::REMOVE_BLIP" then assert(sig=="buf->") local b=w.blips[buffer.readi32(a[1],0)] if b and b.by==w.script then w.blips[buffer.readi32(a[1],0)]=nil end
        elseif name=="PATH::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING" then
            assert(sig=="v3,buf,buf,i32->b" and a[6]==1)
            if opt.noStreet then return false end
            buffer.writef32(a[4],0,STREET+1.5) buffer.writef32(a[4],4,math.floor(a[2]/8+.5)*8) buffer.writef32(a[4],8,4) buffer.writef32(a[5],0,0)
            return true
        elseif name=="PATH::IS_POINT_ON_ROAD" then assert(sig=="v3->b") return math.abs(a[1]-STREET)<HALF
        elseif name=="INTERIOR::GET_INTERIOR_FROM_ENTITY" then assert(sig=="h->i32" and a[1]==w.ped) return if w.inside then 77 else 0
        elseif name=="VEHICLE::SET_VEHICLE_FIXED" then assert(sig=="h->" and w.cars[a[1]]) w.cars[a[1]].fixed=(w.cars[a[1]].fixed or 0)+1
        elseif name=="VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY" then assert(sig=="h,b,i32,b->b" and w.cars[a[1]]) return true
        else error("Unexpected native "..name) end
        return nil
    end
    w.api={memory=w.memory,log=function(s) table.insert(w.logs,s) end,joaat=function(s) return if string.find(s,"_Hand",1,true) then 0x81D2D8BE else s end,mm3_64=function(s) return "mm_"..s end,
        native={call=call,available=function() return true end,handle_valid=function(h) return type(h)=="string" and h~=string.rep("\0",16) end},
        input={just_pressed=function(k) return w.key==k end,pad_just_pressed=function(k) return w.key=="pad "..k end,pad_connected=function() return w.pad==true end,
            pad_type=function() return if w.pad then "xbox" else "none" end,pad_is_down=function(k) return w.pressed=="pad "..k or k=="RB" and w.pressed==0x51 end,
            is_down=function(k) if type(k)=="number" and k>1 then return w.pressed==k end return w.heldKeys~=nil and w.heldKeys[k]==true end},
        audio={play_at=function(path,x,y,z,o)
            if opt.noAudio then error("no sound") end
            w.next+=1
            if path=="@/assets/audio/phone-buzz.wav" then w.buzz+=1 return w.next end
            error("no such sound") end},
        on_tick=function(f) table.insert(ticks,f) end,on_unload=function(f) table.insert(unloads,f) end,
        gameui={notice=function(kind,title,text)
            table.insert(w.notices,title..": "..text)
            return #w.notices
        end,
            text_key=function(t) w.next+=1 w.textKeysMade[w.next]=t return w.next end,text_key_release=function(k) assert(w.textKeysMade[k]) w.textKeysMade[k]=nil return true end,
            save_get=function(n)
                -- What the app stored while it was called BoxCar. Nobody writes there any more.
                if n=="BoxCar" or n=="BoxCar liveries" then
                    if n=="BoxCar" then w.oldReads=(w.oldReads or 0)+1 end
                    if opt.oldUnread then return w.gen,nil,"not_read" end
                    return w.gen,((if n=="BoxCar" then opt.old else opt.oldLiveries) or {})[w.gen]
                end
                if n=="CarBox liveries" then return w.gen,w.liverySaves[w.gen],w.reason end
                assert(n=="CarBox") if opt.noSave then return false,"unavailable" end return w.gen,w.saves[w.gen],w.reason end,
            save_set=function(n,g,v)
                assert((n=="CarBox" or n=="CarBox liveries") and type(v)=="string" and #v<=4096)
                if n=="CarBox liveries" then if g~=w.gen then return false,"not_found" end w.liverySaves[g]=v return true end
                if g~=w.gen or w.failWrite then return false,"not_found" end
                w.saves[g]=v w.writes=(w.writes or 0)+1 return true end,
            picture_load=function(path,name) assert(path=="@/assets/icon.png") return 555 end,
            phone=phoneOf(w,opt)},
        exports=exportsOf(w,opt),events=eventsOf(w,opt),
        story={list_missions=function() return {{node=1,chapter=1,category="Story"},{node=3,chapter=3,category="Story"},{node=4,chapter=4,category="Story"},{node=5,chapter=5,category="Story"},{node=44,chapter=4,category="Task"}} end,
            flow_refresh=function() return true end,flow_active_count=function() if opt.noStory then return nil,"unavailable" end return #w.nodes end,
            flow_active_node=function(i) return w.nodes[i+1] or 0 end,is_mission_active=function() return w.mission end}}
    function w.step(key,dt) w.key=key tick(dt or 1/30) w.key=nil w.listen() w.now+=dt or 1/30 end
    function w.run(seconds) for _=1,math.ceil(seconds*30) do w.step() end end
    function w.unload() unload() end
    function w.seen(text) for _,l in w.logs do if string.find(l,text,1,true) then return true end end return false end
    function w.count(t) local n=0 for _ in t do n+=1 end return n end
    function w.car() for h,e in w.cars do return e,h end return nil end
    function w.check(label,ok)
        if not ok then for _,l in w.logs do print(l) end end
        assert(ok,"FAILED "..label) checks+=1 print("PASS\t"..label)
    end
    return w
end

-- What the player does with the phone.
local KEY={up=0x26,down=0x28,left=0x25,right=0x27,ok=0x0D,back=0x08}
local function hands(w)
    local plain=w.step
    function w.step(key,dt)
        local q=w.queue w.queue={}
        plain(key,dt)
        for _,f in q do f() end
    end
    -- The home screen under the app. A back button it can hear puts the phone away.
    local CANCEL,heard={0x308588E6,0x22A3B800,0x156F7119,0xDD833287},false
    function w.listen()
        local open=false
        for _,c in CANCEL do open=open or w.held[c]~=w.now end
        local now=open and (w.pressed==0x08 or w.pressed==0x02 or w.pressed==0x52 or w.pressed=="pad B")
        if now and not heard and w.home then w.home=false w.away=(w.away or 0)+1 end
        heard=now
    end
    function w.push(name) w.pressed=KEY[name] or name w.run(.1) w.pressed=nil w.run(.1) end
    -- Opens the app and waits for the doors of its first picture.
    function w.start() w.launch=true w.run(2) end
    function w.texts()
        local t={}
        for line in string.gmatch(w.page or "","[^\n]+") do local f=string.split(line,"\t") if f[1]=="text" then table.insert(t,f[11]) end end
        return t
    end
    function w.reads(text) return w.page~=nil and string.find(table.concat(w.texts(),"\n"),text,1,true)~=nil end
    function w.save() return w.saves[w.gen] or "" end
    function w.said(text) for _,n in w.news do if string.find(n,text,1,true) then return true end end return false end
    function w.has(part) return w.page~=nil and string.find(w.page,part,1,true)~=nil end
    -- The texts that have a yellow line around them.
    function w.chosen()
        local out,last={},nil
        for line in string.gmatch(w.page or "","[^\n]+") do
            local f=string.split(line,"\t")
            if f[1]=="rect" and f[7]=="F2B705FF" and tonumber(f[5])==78 then last=tonumber(f[3])+22
            elseif f[1]=="text" and last and math.abs(tonumber(f[3])-last)<1 then table.insert(out,f[11]) last=nil end
        end
        return table.concat(out,"|")
    end
    function w.tile() for id in w.tiles do return id end return nil end
    -- The page as a message for the preview tool.
    function w.shot(name)
        local parts={}
        for line in string.gmatch(w.page,"[^\n]+") do table.insert(parts,'"'..string.gsub(string.gsub(string.gsub(line,"\\","\\\\"),'"','\\"'),"\t","\\t")..'"') end
        print('PAGE\t{"name":"'..name..'","app":"carbox","page":1,"parts":['..table.concat(parts,",").."]}")
    end
    return w
end
