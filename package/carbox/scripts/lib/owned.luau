-- What was bought. Lives in the player's own save, so that loading an older one gives back
-- both the money and the cars as they were. No natives in here.
--
-- One line of text: b1|installed|opened|car;car;...
-- One car: model,done,0,0,price paid,0[,look]     look: the colour it was last called in
-- Until 0.7.0 a car was shipped to the port, and the same line held its status (way, port, done)
-- with the times and the bay. All of them were paid for, so all of them are the player's now.
-- The form has stayed, so that an older CarBox can read what this one writes.
local O={}
O.NAME="CarBox"
-- A save takes 4096 bytes under one name. This many cars fit with room to spare.
O.MOST=64
local STATUS={way=true,port=true,done=true}
local function whole(s) return type(s)=="string" and #s<16 and string.match(s,"^%d+$") and tonumber(s) or nil end
function O.fresh() return {installed=false,opened=false,list={}} end
function O.find(s,model)
    for _,o in ipairs(s.list) do if o.model==model then return o end end
    return nil
end
-- Nil for something that cannot be read. It is then never written over.
function O.read(text)
    if text==nil or text=="" then return O.fresh() end
    if type(text)~="string" then return nil end
    local a,b,rest=string.match(text,"^b1|([01])|([01])|(.*)$")
    if not a then return nil end
    local s={installed=a=="1",opened=b=="1",list={}}
    if rest=="" then return s end
    for _,line in string.split(rest,";") do
        local f=string.split(line,",")
        local o={model=f[1],price=whole(f[5]),look=f[7]}
        if #f<6 or #f>7 or (o.look and not string.match(o.look,"^[%w_%-]+$")) or not string.match(o.model or "","^[%w_]+$") or not STATUS[f[2] or ""]
            or not (whole(f[3]) and whole(f[4]) and o.price and whole(f[6])) then return nil end
        -- The same car could be ordered again once it was collected. The newest line comes first.
        if not O.find(s,o.model) then table.insert(s.list,o) end
    end
    return s
end
function O.write(s)
    local lines={}
    for _,o in ipairs(s.list) do table.insert(lines,string.format("%s,done,0,0,%d,0",o.model,o.price)..(if o.look then ","..o.look else "")) end
    return string.format("b1|%d|%d|%s",if s.installed then 1 else 0,if s.opened then 1 else 0,table.concat(lines,";"))
end
function O.add(s,model,price,look)
    if O.find(s,model) or #s.list>=O.MOST then return nil end
    local o={model=model,price=price,look=look}
    table.insert(s.list,1,o)
    return o
end
function O.drop(s,o) local i=table.find(s.list,o) if i then table.remove(s.list,i) end end
return O
