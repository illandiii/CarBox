-- The phone's glass: a small pen that writes the instructions of a page, and the talk with
-- phone-canvas.asi, which draws them on the phone (docs/PHONE.md has the format).
local Core=require("@/core")
local G={W=512,H=1024}
local PLUGIN="phone_canvas:"

-- The pen. Colours are RRGGBB or RRGGBBAA.
local Pen={}
Pen.__index=Pen
local function color(c) return if #c==6 then c.."FF" else c end
local function add(p,...) table.insert(p.lines,table.concat({...},"\t")) return p end
local function n(v) return string.format("%g",math.floor(v*10+.5)/10) end
function G.pen() return setmetatable({lines={}},Pen) end
function Pen:fill(c) return add(self,"fill",color(c)) end
function Pen:rect(x,y,w,h,c,r) return add(self,"rect",n(x),n(y),n(w),n(h),n(r or 0),color(c)) end
function Pen:grad(x,y,w,h,c,d,r) return add(self,"grad",n(x),n(y),n(w),n(h),n(r or 0),color(c),color(d)) end
-- opacity: 0 to 1, for a picture that fades
function Pen:image(x,y,w,h,path,r,opacity)
    if opacity and opacity<1 then return add(self,"image",n(x),n(y),n(w),n(h),n(r or 0),path,string.format("%.2f",math.max(0,opacity))) end
    return add(self,"image",n(x),n(y),n(w),n(h),n(r or 0),path)
end
-- o: size, weight, align (l, c, r), lines, color
function Pen:text(x,y,w,text,o)
    local size,lines=o.size or 24,o.lines or 1
    text=string.gsub(tostring(text),"[%c]"," ")
    if text=="" then return self end
    return add(self,"text",n(x),n(y),n(w),n(math.ceil(size*1.32)*lines),n(size),n(o.weight or 400),o.align or "l",color(o.color or "FFFFFF"),n(lines),text)
end
-- Pieces that fit into one event: at most 4 KiB each.
function Pen:parts()
    local out,part,long={},{},0
    for _,line in ipairs(self.lines) do
        if long+#line+1>3900 and #part>0 then table.insert(out,table.concat(part,"\n")) part,long={},0 end
        table.insert(part,line)
        long+=#line+1
    end
    if #part>0 then table.insert(out,table.concat(part,"\n")) end
    return out
end

-- The page on the glass. `tag` names what the player can choose on it: a button only
-- counts once the page with that choice was really seen.
local app,last,number,tag,hold=nil,nil,0,nil,0
local after,rest=0,0
local tags={}
G.shown,G.fault=nil,nil
local function emit(what,data)
    local ok,why=pcall(vise.events.emit,PLUGIN..what,data)
    if not ok then G.fault=tostring(why) end
end
function G.open(name) app,last,tag,after,G.shown,G.fault=name,nil,nil,0,nil,nil table.clear(tags) end
function G.show(pen,name,dt)
    if not app then return end
    local parts=pen:parts()
    local whole=table.concat(parts,"\n")
    tag=name
    if whole~=last then
        last,hold=whole,0
        number+=1
        tags[number]=name
        tags[number-8]=nil
        emit("show",{app=app,page=number,parts=parts})
        return
    end
    hold+=dt
    if hold>=.5 then hold=0 emit("hold",{app=app,page=number}) end
end
function G.seen() return tag~=nil and G.shown==tag end
function G.close()
    if app then emit("hide",{app=app}) after,rest=3,.15 end
    app,last,tag,G.shown=nil,nil,nil,nil
end
vise.events.on(PLUGIN.."shown",function(d)
    if type(d)=="table" and d.app==app and app then G.shown=tags[d.page] or G.shown end
end)
vise.events.on(PLUGIN.."failed",function(d)
    if type(d)=="table" and d.app==app and app then G.fault=tostring(d.why) end
end)

-- Buttons. One press counts once, and only after everything was let go when the app opened.
-- 0x02 is the right mouse button, the phone's own way back. Shift (0x10) and R (0x52) are the
-- keys that the game itself shows next to "select" and "exit" for keyboard players.
local KEYS={up={0x26},down={0x28},left={0x25,0x51},right={0x27,0x45},accept={0x0D,0x10},back={0x08,0x02,0x52}}
local PADS={up={"DPAD_UP"},down={"DPAD_DOWN"},left={"DPAD_LEFT","LB"},right={"DPAD_RIGHT","RB"},accept={"A"},back={"B"}}
local held,fresh,typed={},false,0
function G.release() table.clear(held) fresh,typed=false,0 end
local function key(action)
    for _,c in KEYS[action] do if vise.input.is_down(c)==true then return true end end
    return false
end
local function down(action)
    if key(action) then return true end
    if typed>0 then return false end
    for _,b in PADS[action] do if vise.input.pad_is_down(b)==true then return true end end
    return false
end
function G.buttons()
    -- The game counts some keys as buttons of the pad too: Q is also RB, so left and right came
    -- together and nothing moved. While a key is down, and a few frames after, the pad is not asked.
    typed=math.max(typed-1,0)
    for action in KEYS do if key(action) then typed=6 end end
    local out,any={},false
    for action in KEYS do
        local now=down(action)
        any=any or now
        out[action]=fresh and now and not held[action]
        held[action]=now
    end
    if not any then fresh=true end
    return out
end
-- What the game must not do meanwhile. The first part is VISE's own list
-- (ui_kit_game.luau, MIT). The rest are the buttons of the phone's home screen, which lies
-- under the app and would still hear them: X opens the reminders there, and back puts the
-- whole phone away.
local BLOCK={0x4CF871D0,0x0F39B3D4,0x972F8D1E,0xE8342FF2,0x580C4473,0xF1301666,0xAC4BD4F1,0xD9D0E1C0,0x8FFC75D6,0xCEFD9220,0x07CE1E61,
    0xF84FA74F,0xB2F377E8,0xE30CD707,0xDE794E3E,0xDB096B85,0x06052D11,0x7DCA9C75,0xB73BCA77,0xF19BE385,0x9469BE68,0xCEE12B50,0xD0842EDF,
    0xF78D7337,0x7F8D09B8,0x9959A6F0,0xF8982F00,0xF63A17F9,0x26A18F47,0x09A92B8B,0xF6BB7378,0x424BD2D2,0xFEFAB9B4,0x63A0D258,0x65D24C98,
    0x22E0F7E7,0x9785CE13,0x889A626F,0x4D8FB4C1,0xFDA83190,
    -- INPUT_FRONTEND_: X, Y, LB, RB, LT, RT, LS, RS, SELECT, DELETE, RLEFT, RUP
    0x6DB8C62F,0x7C0162C0,0xE885EF16,0x17BEC168,0x51104035,0x6FED71BC,0x43CDA5B0,0x7DA48D2A,0x171910DC,0x4AF4D473,0x39336A4F,0xD7DE6B1E,
    -- INPUT_GAME_MENU_: the options, tabs, sticks and the unnamed ones next to them
    0xFBD7B3E6,0xD596CFB0,0xCBD5B26E,0x110AD1D2,0x26E9DC00,0x8CC9CD42,0x81457A1A,0x9DA42644,0x9CA97399,0x63898D36,0x06C089D4,0x5BDBE841,
    0xF0232A03,0xADB78673,0x71E38966,0xE1CECE4B,0xA8F6DE66,0x89EA3FA5,0x85397EB5,
    0x4685AA33,0x60C65EB4,0xF431D57A,0x226EB1EF,0x56B16645,0xE4530F9E,0x5909B64B,0xB67162ED,0xCD8E8A8E,0x1560354B,0x8E90C7BB,0xC97792B7,
    0x20190AB4,0xAC70F311,0x3D0C19EC,0xD72F3E29,
    -- INPUT_SCRIPT_, INPUT_CONTEXT_, INPUT_MAP_MENU_OPTION, INPUT_FEED_MESSAGE_, INPUT_OPEN_POCKET_MENU
    0x771D6E13,0xA4DB0458,0xE624C062,0x91E9231C,0x2B314A1E,0x26E9CD17,0xAADDC975,0xD04E9FE2,0xC8722109,0xE3BF959B,0xD51B784F,0xC13A6564,
    0x07B8BEAF,0x65678015,0xF88F25BE,0xFFD753FB,0x15147E75,0x35FE20E3,
    -- Back, confirm and the directions, each as the game's menus, scripts, front end, map and phone know them
    0x308588E6,0x22A3B800,0x156F7119,0x5B48F938,0x3B24C470,0xB28245D7,0xDD833287,
    0x43DBF61F,0x37933367,0xC7B5340A,0x5734A944,0x5181713D,0x8DDDC16E,
    0x911CB09E,0x4403F97F,0xAD7FCC5B,0x65F9EC5B,0x0DC15ADD,0xB1DA5574,0x1AF81D9E,0x82A9B758,0x6319DB71,0x05CA7C52,0xA65EBAB4,0xDEB34313,
    -- INPUT_CELLPHONE_: the others
    0x1F6EEB0F,0x109E6852,0x184960E3,0x76D3EA05,0xCEF1BB48,0x05EEA9D0,0x96C61FDF,0x3D1675C3,0xC41ECEF8,0x5B3AF9E3,0x52E60A8B,
    -- INPUT_PHONE_: accepting a notification and the others of that group
    0x085E9AC1,0xED3BB0FF,0x8CA2E22A,0xBBA2A415,0x69E6224A,0xB81A7688,0x654E0F5E,0x23A58864,0x514CDF47,0x2589EFAA,0xC0EF1871,0x1036A436,
    0xC870B7ED,0xDE54E22B,0xB727B129,0xE4FBA92E,0x7358E790,0x088CF0EB,0xC1D24F92,0x8EDFFB30}
function G.block()
    for _,h in ipairs(BLOCK) do pcall(Core.call,"PAD::DISABLE_CONTROL_ACTION","i32,u32,b->",0,h,false) end
end
-- The press that closes the app must not reach the home screen, which would close the phone
-- with it. So the game gets its buttons back only once they were let go. Called while no app is open.
function G.settle(dt)
    if after<=0 then return end
    after-=dt
    G.block()
    local any=false
    for action in KEYS do any=any or down(action) end
    rest=if any then .15 else rest-dt
    if rest<=0 then after=0 end
end
return G
