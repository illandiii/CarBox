-- Small things every other part uses: the log, the game's natives, time and language.
local Words=require("@/words")
local Core={}
-- Extra lines in vise.log. false for a release. Errors are always written.
Core.debug=false
-- While testing, a car costs the `testPrice` of its card if it has one. false for a release.
Core.testing=false
Core.call=vise.native.call
function Core.say(text) vise.log("[CarBox] "..text) end
-- Until 0.3.0 the app was called BoxCar and kept its lines in the save under that name.
-- For a save that has nothing under the new name yet: what it has under the old one, "" for
-- nothing, or nil if that cannot be read. The old lines stay in the save as they are.
function Core.inherited(name,generation)
    local ok,gen,text,why=pcall(vise.gameui.save_get,(string.gsub(name,"^CarBox","BoxCar")))
    if not ok or gen~=generation or why=="not_read" then return nil end
    return if type(text)=="string" then text else ""
end
function Core.log(text) if Core.debug then Core.say(text) end end
function Core.finite(n) return type(n)=="number" and n==n and math.abs(n)<100000 end

-- The language the game is played in.
local LANGUAGES={[0x08659ED8]="en",[0x16E0B732]="it",[0xAA176149]="fr",[0x64CB58DA]="de",[0xC15B10C4]="es",[0xA39448F0]="esmx",[0xBCC4F740]="pt",
    [0x0FFE1DB5]="pl",[0xCF079985]="ru",[0x8CC421EB]="ja",[0x05EB1317]="ko",[0xB45136C5]="zhs",[0x1A5A8ADA]="zht"}
local tongue="en"
function Core.language()
    local ok,code=pcall(Core.call,"LOCALIZATION::GET_CURRENT_LANGUAGE","->u32")
    local name=ok and type(code)=="number" and LANGUAGES[code%0x100000000] or "en"
    if tongue~=name then tongue=name Core.log("language "..name) end
    return name
end
function Core.word(key,...)
    local row=Words[key]
    if not row then error("no word "..tostring(key)) end
    local text=row[tongue] or row.en
    return if select("#",...)>0 then string.format(text,...) else text
end
-- A text of a car: one string for all languages, or a table with one for each.
function Core.own(t) return if type(t)=="table" then t[tongue] or t.en or "" else tostring(t or "") end
-- A hint of the game at the edge of the screen: only for what a button does right now.
-- News goes to the phone (notify.luau).
function Core.notice(text,seconds) pcall(function() vise.gameui.notice("tip","",text,nil,seconds or 6) end) end

-- Minutes of the game's own calendar. Days are counted from a fixed one, so that months
-- and leap years need no care anywhere else. The game counts months from 0.
function Core.minutes()
    local call,finite=Core.call,Core.finite
    local y=call("CLOCK::GET_CLOCK_YEAR","->i32")
    local m=call("CLOCK::GET_CLOCK_MONTH","->i32")
    local d=call("CLOCK::GET_CLOCK_DAY_OF_MONTH","->i32")
    local h=call("CLOCK::GET_CLOCK_HOURS","->i32")
    local n=call("CLOCK::GET_CLOCK_MINUTES","->i32")
    if not (finite(y) and finite(m) and finite(d) and finite(h) and finite(n)) then return nil end
    if y<=0 or y>9999 or m<0 or m>12 or d<1 or d>31 or h<0 or h>23 or n<0 or n>59 then return nil end
    m+=1
    if m>12 then m-=12 y+=1 end
    if m<=2 then y-=1 m+=12 end
    local days=365*y+math.floor(y/4)-math.floor(y/100)+math.floor(y/400)+math.floor((153*(m-3)+2)/5)+d
    return days*1440+h*60+n,h,n
end

-- 1450000 -> $1,450,000
function Core.money(n)
    local s=string.format("%d",math.floor(n))
    local k
    repeat s,k=string.gsub(s,"^(%-?%d+)(%d%d%d)","%1,%2") until k==0
    return "$"..s
end
-- Free to roam: no mission, no pause, no black screen.
function Core.free()
    if vise.story.is_mission_active()~=false then return false end
    local ok,paused=pcall(Core.call,"MISC::_GET_PAUSE_STATE_FLAGS","->b")
    if ok and paused then return false end
    local seen,lit=pcall(Core.call,"CAMERA::IS_SCREEN_FADED_IN","->b")
    return not (seen and lit==false)
end
return Core
