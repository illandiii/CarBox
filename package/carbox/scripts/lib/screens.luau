-- What the app looks like and what its buttons do. No natives and no money in here: the
-- page is worked out from `m` (cards, owned, coming, time, balance), and a choice that has an
-- effect calls one of m.buy(card, look), m.call(card, look), m.close().
-- What the buttons are called is not written on the pages: the game shows it itself, in
-- the corner of the screen.
local Core=require("@/core")
local Glass=require("@/glass")
local Owned=require("@/owned")
local Cards=require("@/cards")
local word,own,money=Core.word,Core.own,Core.money
local S={}

-- The look: the game's yellow container on dark steel.
local YELLOW,RIDGE,INK="F2B705","E8AE04","15181B"
local STEEL,PANEL,LINE="15181B","22272C","343B42"
local WHITE,MUTED,GREEN,RED="FFFFFF","AEB6BD","5BD08F","FF7A70"
-- 602 x 152 each, drawn by tools/make_logo.py: for the yellow ground and for the dark one.
local LOGO,SIGN="carbox/assets/logo-ink.png","carbox/assets/logo.png"
local L,WIDE=24,464 -- left edge and width of the content

-- The opening: container doors with the logo on them. Seconds: they stand shut, then open.
local SHUT,OPENING=1.05,.4
local splash=nil

local view,index,choice,note,noteColor,noteTime
local from="cars" -- the list the page of a car was opened from
local picked={} -- colour by model, while the app is open
local wheel=nil -- of the colours. model, at: the place it stands at now, to: the place it turns to
function S.open(first)
    view,index,choice,note,noteTime=if first then "hello" else "cars",1,1,nil,0
    from="cars"
    table.clear(picked)
    wheel=nil
    splash=0
end
function S.say(text,good) note,noteColor,noteTime=text,if good then GREEN else RED,4 end
function S.view() return view,index,choice end
S.open(false)
splash=nil

local function doors(p,x,w,h)
    p:rect(x,0,w,h,YELLOW)
    -- The ribs of a container.
    for r=20,w-1,32 do p:rect(x+r,0,6,h,RIDGE) end
end
local function header(p,m)
    doors(p,0,512,104)
    p:rect(0,104,512,4,"00000055")
    p:image(L,34,190,48,LOGO)
    if m.clock then
        p:text(388,44,100,m.clock,{size=24,weight=700,align="r",color=INK})
    end
end
local function tabs(p,m)
    local mine=#m.owned.list
    for i,t in ipairs({{"cars",word("cars")},{"mine",word("mine")..(if mine>0 then "  "..mine else "")}}) do
        local x,on=(i-1)*256,view==t[1]
        p:text(x+12,126,232,t[2],{size=26,weight=if on then 700 else 500,align="c",color=if on then WHITE else MUTED})
        if on then p:rect(x+48,168,160,5,YELLOW,2) end
    end
    p:rect(0,172,512,1,LINE)
end
-- The chosen thing keeps its colour and gets a yellow line around it.
local function outline(p,x,y,w,h,r) p:rect(x-5,y-5,w+10,h+10,YELLOW,r+5) end
local function button(p,y,text,on,quiet)
    if on then outline(p,L,y,WIDE,68,14) end
    p:rect(L,y,WIDE,68,PANEL,14)
    p:text(L+16,y+17,WIDE-32,text,{size=26,weight=700,align="c",color=if quiet then MUTED else WHITE})
end
local function remark(p,y)
    if note then p:text(L,y,WIDE,note,{size=22,weight=600,align="c",lines=2,color=noteColor}) end
end
local function photo(p,x,y,w,h,card,r,look)
    local file=look and look.photo or card.photo
    if file then return p:image(x,y,w,h,file,r) end
    p:grad(x,y,w,h,"3A434B","1C2126",r)
    p:text(x+20,y+h/2-26,w-40,card.name,{size=34,weight=700,align="c",color="FFFFFF99"})
end
local function known(m,model)
    for _,c in ipairs(m.known) do if c.model==model then return c end end
    return nil
end
-- The colour that is picked for a car that has more than one: at first the one it was called in last.
local function lookOf(m,c)
    local o=Owned.find(m.owned,c.model)
    return Cards.look(c,picked[c.model] or (o and o.look))
end
local function dot(p,x,y,size,look)
    p:rect(x-1.5,y-1.5,size+3,size+3,"7C868F",size/2+1.5)
    p:rect(x,y,size,size,look.color,size/2)
    if look.color2 then p:rect(x+size*.25,y+size*.25,size*.5,size*.5,look.color2,size*.25) end
end
local function centre(p,y,title,text)
    p:text(L+16,y,WIDE-32,title,{size=30,weight=700,align="c"})
    if text then p:text(L+16,y+56,WIDE-32,text,{size=23,align="c",lines=4,color=MUTED}) end
end

local draw={}
function draw.hello(p,m)
    doors(p,0,512,430)
    p:rect(0,430,512,5,"00000055")
    p:image(36,148,440,111,LOGO)
    p:text(L+10,288,WIDE-20,word("slogan"),{size=25,weight=700,align="c",color=INK})
    for i,key in ipairs({"how1","how2","how3"}) do
        local y=500+(i-1)*118
        p:rect(L,y,60,60,YELLOW,30)
        p:text(L,y+11,60,tostring(i),{size=28,weight=800,align="c",color=INK})
        p:text(L+80,y-1,WIDE-80,word(key),{size=24,weight=600,lines=2})
    end
    button(p,896,word("start"),true)
end
function draw.cars(p,m)
    header(p,m)
    tabs(p,m)
    local list=m.cards
    if #list==0 then return centre(p,460,word("none"),word("noneHelp")) end
    -- Two at a time, the chosen one always among them.
    local first=math.clamp(index-1,1,math.max(1,#list-1))
    for i=first,math.min(#list,first+1) do
        local c,y=list[i],200+(i-first)*396
        if i==index then outline(p,L,y,WIDE,374,17) end
        p:rect(L,y,WIDE,374,PANEL,17)
        photo(p,L,y,WIDE,278,c,17,lookOf(m,c))
        p:rect(L,y+260,WIDE,30,PANEL)
        p:text(L+20,y+278,WIDE-40,c.name,{size=28,weight=700})
        if Owned.find(m.owned,c.model) then p:text(L+20,y+321,WIDE-40,word("yours"),{size=24,weight=700,color=GREEN})
        else p:text(L+20,y+321,WIDE-40,money(c.price),{size=25,weight=700,color=YELLOW}) end
    end
end
-- The colours on a wheel: the chosen one large in the middle, its neighbours next to it, and the
-- ones after them smaller and slightly blurred. It turns to a new colour and has no end.
-- For each step away from the middle: pixels from it, size, opacity, blur.
local STEPS={{0,76,1,0},{98,44,1,0},{159,32,.8,6.5},{204,21,.5,7},{232,12,0,8}}
local function wheelOf(m,c)
    local now=table.find(c.looks,lookOf(m,c)) or 1
    if not wheel or wheel.model~=c.model or (wheel.to-1)%#c.looks+1~=now then wheel={model=c.model,at=now,to=now} end
    return wheel
end
local function turn(dt)
    if not wheel then return end
    wheel.at+=(wheel.to-wheel.at)*(1-math.exp(-12*dt))
    if math.abs(wheel.to-wheel.at)<.01 then wheel.at=wheel.to end
end
-- A disc. With blur its edge fades out over that many pixels to both sides.
local function disc(p,x,y,size,color,opacity,blur)
    local rings,seen=if blur<.5 then 1 else 6,0
    for i=1,rings do
        local part=i/rings
        local whole=opacity*part*part*(3-2*part)
        local r=size/2+(if rings>1 then blur*(1-2*(i-1)/(rings-1)) else 0)
        local alpha=if whole>=1 then 1 else 1-(1-whole)/(1-seen)
        seen=whole
        if r>0 then p:rect(x-r,y-r,2*r,2*r,string.sub(color,1,6)..string.format("%02X",math.floor(255*alpha+.5)),r) end
    end
end
local function colours(p,m,y,c)
    local look,n,w=lookOf(m,c),#c.looks,wheelOf(m,c)
    local x,mid=256,y+86
    p:text(L,y,WIDE,word(if c.paint=="livery" then "livery" else "color").."  ·  "..own(look.name),{size=23,weight=600,align="c"})
    p:rect(x-46,mid-46,92,92,YELLOW,46) p:rect(x-42,mid-42,84,84,STEEL,42)
    local row={}
    for k=math.ceil(w.at-4),math.floor(w.at+4) do table.insert(row,k) end
    table.sort(row,function(a,b) return math.abs(a-w.at)>math.abs(b-w.at) end)
    for _,k in ipairs(row) do
        local far=math.abs(k-w.at)
        local i=math.min(math.floor(far),#STEPS-2)
        local a,b,f=STEPS[i+1],STEPS[i+2],far-i
        local function mix(j) return a[j]+(b[j]-a[j])*f end
        local at=x+(if k<w.at then -1 else 1)*mix(1)
        local l,size,opacity,blur=c.looks[(k-1)%n+1],mix(2),mix(3),mix(4)
        if opacity>.02 then
            disc(p,at,mid,size+3,"7C868F",opacity,blur)
            disc(p,at,mid,size,l.color,opacity,blur)
            if l.color2 then disc(p,at,mid,size/2,l.color2,opacity,blur/2) end
        end
    end
    p:text(L-8,mid-21,30,"‹",{size=30,weight=700,color=MUTED})
    p:text(L+WIDE-22,mid-21,30,"›",{size=30,weight=700,align="r",color=MUTED})
end
function draw.car(p,m)
    local c=m.cards[index]
    local mine=Owned.find(m.owned,c.model)~=nil
    photo(p,0,0,512,330,c,0,lookOf(m,c))
    p:grad(0,230,512,100,"15181B00",STEEL)
    p:text(L,326,WIDE,c.name,{size=36,weight=800})
    if c.maker then p:text(L,374,WIDE,own(c.maker),{size=22,color=MUTED}) end
    p:text(L,408,WIDE,if mine then word("yours") else money(c.price),{size=36,weight=800,color=if mine then GREEN else YELLOW})
    local y=472
    local rows={}
    for i,f in ipairs(c.facts or {}) do if i<=4 then table.insert(rows,{word(f[1]),own(f[2])}) end end
    table.insert(rows,{word("delivery"),word("anytime")})
    for _,r in ipairs(rows) do
        p:rect(L,y,WIDE,1,LINE)
        p:text(L,y+12,200,r[1],{size=22,color=MUTED})
        p:text(L+176,y+12,WIDE-176,r[2],{size=22,weight=600,align="r"})
        y+=53
    end
    if c.looks and #c.looks>1 then
        -- A remark takes the place of the wheel for its four seconds, or until the next colour.
        if note then remark(p,790) else colours(p,m,742,c) end
    else remark(p,820) end
    -- Nothing else can be called while one is on its way.
    if mine and m.coming then button(p,910,word(if m.coming==c.model then "coming" else "call"),true,true)
    else button(p,910,word(if mine then "call" else "buy"),true) end
end
function draw.pay(p,m)
    local c=m.cards[index]
    local look=lookOf(m,c)
    header(p,m)
    p:text(L,124,WIDE,word("sure"),{size=32,weight=800})
    photo(p,L,180,WIDE,226,c,17,look)
    p:text(L,420,WIDE,c.name,{size=28,weight=700})
    local y,rest=470,if m.balance then m.balance-c.price else nil
    local rows={{word("price"),money(c.price)},{word("account"),if m.balance then money(m.balance) else "–"},
        {word("after"),if rest and rest>=0 then money(rest) else "–"},{word("delivery"),word("anytime")}}
    if look then table.insert(rows,1,{word(if c.paint=="livery" then "livery" else "color"),own(look.name)}) end
    for _,r in ipairs(rows) do
        p:rect(L,y,WIDE,1,LINE)
        p:text(L,y+11,230,r[1],{size=22,color=MUTED})
        p:text(L+206,y+11,WIDE-206,r[2],{size=23,weight=700,align="r"})
        y+=52
    end
    remark(p,752)
    -- The safe one is chosen at first.
    button(p,824,word("cancel"),choice==1)
    button(p,910,word("confirm",money(c.price)),choice==2,rest~=nil and rest<0)
end
-- What the player owns, the newest first. A car whose mod was taken out stays in the list.
function draw.mine(p,m)
    header(p,m)
    tabs(p,m)
    local list=m.owned.list
    if #list==0 then return centre(p,460,word("noMine")) end
    local first=math.clamp(index-2,1,math.max(1,#list-3))
    for i=first,math.min(#list,first+3) do
        local o,y=list[i],200+(i-first)*178
        local c=known(m,o.model)
        local here=table.find(m.cards,c)~=nil
        local look=if c then lookOf(m,c) else nil
        if i==index then outline(p,L,y,WIDE,158,15) end
        p:rect(L,y,WIDE,158,PANEL,15)
        photo(p,L+12,y+12,196,134,c or {name=""},10,look)
        local x,w=L+224,WIDE-240
        p:text(x,y+14,w,if c then c.name else o.model,{size=24,weight=700,lines=2})
        if look and c.looks[2] then
            dot(p,x+2,y+80,20,look)
            p:text(x+32,y+77,w-32,own(look.name),{size=20,color=MUTED})
        end
        if m.coming==o.model then p:text(x,y+114,w,word("coming"),{size=21,weight=600,color=GREEN})
        elseif here then p:text(x,y+114,w,word("call").."  ›",{size=21,weight=600,color=if m.coming then MUTED else YELLOW})
        else p:text(x,y+108,w,word("gone"),{size=17,lines=2,color=MUTED}) end
    end
    remark(p,920)
end
-- Over everything else. The logo comes up on shut doors, then they slide apart.
local function opening(p,t)
    local slide=math.clamp((t-SHUT)/OPENING,0,1)
    slide=slide*slide*(3-2*slide)
    local x=math.floor(258*slide+.5)
    for _,at in ipairs({-x,256+x}) do
        doors(p,at,256,1024)
        p:rect(if at<256 then at+252 else at,0,4,1024,"00000066")
        -- The bars and handles of the lock.
        for _,bar in ipairs(if at<256 then {176,222} else {24,70}) do
            p:rect(at+bar,0,10,1024,"B98C00")
            p:rect(at+bar-5,150,20,22,"8F6C00",4) p:rect(at+bar-5,852,20,22,"8F6C00",4)
        end
    end
    local rise=math.clamp((t-.08)/.4,0,1)
    rise=1-(1-rise)^3
    local seen=rise*(1-math.clamp(slide*2.5,0,1))
    if seen>.02 then
        p:rect(20,424,472,176,INK..string.format("%02X",math.floor(255*seen+.5)),22)
        p:image(56,461+18*(1-rise),400,101,SIGN,0,seen)
    end
end

-- One page for the state as it is now.
function S.draw(m)
    if view=="car" or view=="pay" then
        if not m.cards[index] then view,index,choice,from="cars",1,1,"cars" end
    end
    if view=="cars" then index=math.clamp(index,1,math.max(1,#m.cards)) end
    if view=="mine" then index=math.clamp(index,1,math.max(1,#m.owned.list)) end
    local p=Glass.pen():fill(STEEL)
    if not splash or splash>SHUT then draw[view](p,m) end
    if splash then opening(p,splash) return p,"splash" end
    local c=m.cards[index]
    local look=if c then lookOf(m,c) else nil
    return p,view..":"..index..":"..choice..(if view=="pay" and c then ":"..c.model..":"..c.price..":"..(if look then look.id else "") else "")
end
local function go(v,i) view,index,choice,note=v,i or 1,1,nil end
function S.tick(m,b,dt)
    if splash then
        -- It starts to count once the first picture of it was seen.
        if Glass.shown then splash+=math.min(dt,.05) end
        if splash>=SHUT+OPENING then splash=nil end
        if b.back then m.close() end
        return
    end
    if noteTime>0 then noteTime-=dt if noteTime<=0 then note=nil end end
    turn(dt)
    if b.back then
        if view=="pay" then go("car",index)
        elseif view=="car" then
            local c,at=m.cards[index],index
            if from=="mine" then for i,o in ipairs(m.owned.list) do if c and o.model==c.model then at=i end end end
            go(from,at)
        else m.close() end
        return
    end
    if view=="hello" then if b.accept then go("cars") end return end
    if view=="cars" or view=="mine" then
        if b.left~=b.right then return go(if view=="cars" then "mine" else "cars") end
        local count=if view=="cars" then #m.cards else #m.owned.list
        if count>0 and b.up~=b.down then index=(index-1+(if b.down then 1 else -1))%count+1 note=nil return end
        if not b.accept or count==0 then return end
        from=view
        if view=="cars" then return go("car",index) end
        for i,c in ipairs(m.cards) do if c.model==m.owned.list[index].model then return go("car",i) end end
        S.say(word("gone"))
        return
    end
    local c=m.cards[index]
    if not c then return end
    if view=="car" then
        if c.looks and #c.looks>1 and b.left~=b.right then
            local w=wheelOf(m,c)
            w.to+=if b.right then 1 else -1
            note=nil
            picked[c.model]=c.looks[(w.to-1)%#c.looks+1].id
            return
        end
        if not b.accept then return end
        if Owned.find(m.owned,c.model) then m.call(c,lookOf(m,c)) return end
        return go("pay",index)
    end
    if view=="pay" then
        if b.up~=b.down or b.left~=b.right then choice=3-choice return end
        if not b.accept then return end
        if choice==1 then return go("car",index) end
        -- Only for the very page the player has in front of them.
        if not Glass.seen() then return end
        if m.buy(c,lookOf(m,c)) then go("car",index) S.say(word("bought"),true) else choice=1 end
    end
end
return S
