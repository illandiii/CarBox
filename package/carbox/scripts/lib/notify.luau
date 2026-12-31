-- News on the phone itself: a card with the app's icon, as any other app of the game
-- sends it. VISE puts it there. The game can be busy, so a card that was not taken is
-- offered again until it is. Nothing of this is stored in the save.
local Core=require("@/core")
local N={picture=nil,SECONDS=60}
local SOUND=0x175D347A -- "notification" of the phone's own sounds
local waiting={}
local function text(s)
    s=string.gsub(tostring(s),"%c"," ")
    local b=buffer.create(#s+1)
    buffer.writestring(b,0,s)
    return b
end
-- `done(ok)` is called once: shown, or given up.
function N.send(body,done) table.insert(waiting,{body=body,done=done,left=N.SECONDS,wait=0}) end
function N.clear() table.clear(waiting) end
function N.tick(dt)
    local n=waiting[1]
    if not n then return end
    n.left-=dt
    n.wait-=dt
    if n.wait>0 then return end
    n.wait=1
    local name=text(Core.word("app"))
    local ok,id=pcall(Core.call,"VISE::_PHONE_NOTIFY","u32,buf,buf,buf,u32,u64,u32->u32",
        vise.joaat("carbox"),name,name,text(n.body),0,N.picture or 0,8000)
    local shown=ok and type(id)=="number" and id>0
    if not shown and n.left>0 then
        if not n.said then n.said=true Core.log("the phone did not take a card yet: "..tostring(id)) end
        return
    end
    table.remove(waiting,1)
    if shown then
        Core.log("card on the phone: "..n.body)
        pcall(Core.call,"VISE::_PHONE_PLAY_SOUND","u32->b",SOUND)
    else Core.say("no card on the phone: "..n.body) end
    if n.done then n.done(shown) end
end
return N
