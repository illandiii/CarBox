-- The app itself: arrival on the phone, buying, money and saves.
local PRICE=250000
local function ready(opt)
    opt=opt or {}
    opt.saves=opt.saves or {[0]="b1|1|1|"}
    local w=hands(world(opt)) app(w) cadillac(w)
    w.run(3)
    return w
end
local function toPay(w) w.start() w.push("ok") w.push("ok") end
do
    local w=hands(world({nodes={1,3}})) app(w) cadillac(w)
    w.run(60)
    w.check("Chapter 3: nothing on the phone",w.tile()==nil and #w.news==0 and w.saves[0]==nil)
    w.nodes={1,3,4} w.mission=true w.run(40)
    w.check("Chapter 4 inside a mission: it waits",#w.news==0)
    w.mission=false w.run(13)
    w.check("Chapter 4: the download starts",w.said("Nuova app: download di CarBox in corso") and w.rings==1 and w.buzz==0 and w.tile()==nil)
    w.run(14)
    w.check("Then it is on the phone, with a dot",w.said("CarBox è sul tuo telefono") and w.tile()~=nil and w.dots[w.tile()]==true and w.save()=="b1|1|0|" and #w.news==2 and w.rings==2 and #w.notices==0)
    w.launch=true w.run(.4)
    w.check("It opens with the logo",#w.texts()==0 and w.has("logo.png\t0.") and w.has("8F6C00"))
    w.shot("splash-1") w.run(.4) w.shot("splash-2")
    w.pressed=0x0D w.run(.2) w.pressed=nil
    w.check("Nothing can be pressed meanwhile",#w.texts()==0 and w.save()=="b1|1|1|")
    w.run(.35) w.shot("splash-3") w.run(1)
    w.check("First start: the welcome page",w.has("logo-ink.png") and not w.has("8F6C00") and w.chosen()=="Guarda le auto" and w.reads("Chiamala quando la vuoi") and w.token==w.tile() and w.dots[w.tile()]==false)
    w.shot("hello-it")
    w.push("ok")
    w.check("Then the cars",w.reads("Cadillac V-Series R") and w.reads("$250,000") and w.save()=="b1|1|1|")
    w.shot("cars-it")
    w.push("ok") w.shot("car-it")
    w.check("The car",w.reads("360 km/h") and w.chosen()=="Acquista" and w.reads("Quando vuoi"))
    w.push("ok") w.shot("pay-it")
    w.check("Buttons stay dark, a yellow line shows the choice",w.chosen()=="Annulla" and not string.find(w.page,"rect\t24\t%d+\t464\t68\t14\tF2B705"))
    w.push("down") w.check("The line moves",w.chosen()=="Paga $250,000") w.shot("pay2-it") w.push("up")
    w.check("No button names at the bottom",not w.reads("Seleziona") and not w.reads("Chiudi") and not w.reads("Enter"))
    w.check("The bill",w.reads("Conferma l'ordine") and w.reads("$5,000,000") and w.reads("$4,750,000") and w.reads("Paga $250,000"))
    w.push("ok")
    w.check("The first choice is Cancel",w.reads("Acquista") and w.bank==5000000 and w.save()=="b1|1|1|")
    w.push("ok") w.push("down") w.push("ok")
    w.check("Paid once, the car in the save",w.bank==4750000 and w.paid==PRICE and w.save()=="b1|1|1|cadvsr23,done,0,0,250000,0,whelen-red")
    w.check("Its page says so",w.reads("È tua. Chiamala quando vuoi.") and w.chosen()=="Chiama" and w.reads("Tua") and not w.reads("Acquista") and not w.reads("$250,000")) w.shot("bought-it")
    w.run(5) w.check("Then the colours are there again",w.reads("Livrea")) w.shot("owned-it")
    w.push("back") w.check("And the list",w.reads("Tua") and not w.reads("$250,000")) w.shot("cars2-it")
    w.push("right") w.check("My cars",w.reads("Le mie auto  1") and w.reads("Chiama  ›")) w.shot("mine-it")
    w.push("ok") w.check("Opened from there",w.chosen()=="Chiama") w.push("back") w.check("Back there",w.reads("Chiama  ›"))
    w.push("left") w.push("ok")
    w.check("The same car is not sold twice",w.chosen()=="Chiama" and w.bank==4750000)
    local pages=w.pages w.run(20)
    w.check("A page that does not change is sent once",w.pages==pages and w.page~=nil and w.now-w.sent<.7)
    w.push("back") w.push("back")
    w.check("Closed by the player",w.token==0 and w.page==nil and w.tile()~=nil)
    w.start() w.home=false w.run(.2)
    w.check("Closed with the phone",w.token==0 and w.page==nil and not w.seen("error"))
end
do
    local w=ready({bank=249999}) toPay(w) w.push("down") w.push("ok")
    w.check("One dollar short: no order",w.reads("Non hai abbastanza soldi sul conto") and w.bank==249999 and w.save()=="b1|1|1|" and not w.reads("È tua"))
    w.shot("poor-it")
    w=ready() w.debit=-1 toPay(w) w.push("down") w.push("ok")
    w.check("The bank does not answer: no order",w.reads("Riprova tra poco") and w.save()=="b1|1|1|")
    w.debit=nil w.push("down") w.push("ok")
    w.check("Then it works",w.bank==4750000 and string.find(w.save(),",done,",1,true)~=nil)
    w=ready() w.debit=0 toPay(w) w.push("down") w.push("ok")
    w.check("The bank says no: no order",w.save()=="b1|1|1|" and w.reads("Non hai abbastanza"))
    w=ready({broken="VISE::_BANK_DEBIT"}) toPay(w) w.push("down") w.push("ok")
    w.check("No bank on this version: no order",w.save()=="b1|1|1|" and w.bank==5000000)
    w=ready() w.failWrite=true toPay(w) w.push("down") w.push("ok")
    w.check("The save refuses: no money taken",w.bank==5000000 and w.calls["VISE::_BANK_DEBIT"]==nil)
    w.failWrite=false w.run(3)
    w.check("And no order appears later",not string.find(w.save(),"done",1,true))
    w=ready() toPay(w) w.mission=true w.push("down") w.push("ok")
    w.check("Not during a mission",w.reads("Non disponibile durante una missione") and w.bank==5000000)
    w=ready() w.bank=-1 toPay(w) w.push("down") w.push("ok")
    w.check("An unknown balance buys nothing",w.calls["VISE::_BANK_DEBIT"]==nil)
end
do
    -- Money and order belong to the same save.
    local w=ready() toPay(w) w.push("down") w.push("ok")
    w.gen,w.saves[1],w.bank=1,"b1|1|1|",5000000 w.run(2)
    w.check("An older save has no order",w.token==0 and w.tile()~=nil)
    w.start() w.push("right")
    w.check("Its list is empty",w.reads("Non hai ancora auto"))
    w.shot("empty-it")
    w.gen=2 w.run(2)
    w.check("A save from before chapter 4 has no app",w.tile()==nil and w.token==0 and w.saves[2]==nil)
    w.saves[3]="something else" w.gen=3 w.run(3)
    w.check("An unreadable state is never written over",w.saves[3]=="something else" and w.tile()==nil)
    w=ready({saves={[0]="b1|1|1|"},reason="not_read"})
    w.check("Not read yet: it waits",w.tile()==nil and (w.writes or 0)==0)
    w.reason=nil w.run(2)
    w.check("Then goes on",w.tile()~=nil)
end
do
    local w=ready({noPlugin=true}) w.launch=true w.run(3)
    w.check("Without the plugin the phone still waits",w.token~=0)
    w.run(2)
    w.check("Then the app gives the phone back",w.token==0 and w.said("Non disponibile ora") and #w.notices==0 and not w.seen("error"))
    w=ready({noGlass=true}) w.launch=true w.run(1)
    w.check("A page that fails gives the phone back",w.token==0 and w.seen("cannot be shown: test"))
    w=ready({noClaim=true}) w.launch=true w.run(1)
    w.check("Somebody else has the glass",w.token==0 and w.page==nil)
    w=ready() w.run(1)
    w.check("Closed: the game keeps its buttons",next(w.held)==nil)
    w.start()
    w.check("Open: it does not get them",w.now-w.held[0x4CF871D0]<.1)
    w.check("Nor does the home screen: X and Y are off",w.now-w.held[0x6DB8C62F]<.1 and w.now-w.held[0xFBD7B3E6]<.1 and w.now-w.held[0x085E9AC1]<.1)
    w.check("Nor confirm, back and the directions",w.now-w.held[0x43DBF61F]<.1 and w.now-w.held[0x308588E6]<.1 and w.now-w.held[0xDD833287]<.1 and w.now-w.held[0x911CB09E]<.1)
    w.push("back") w.run(.3) local at=w.held[0x4CF871D0] w.run(1)
    w.check("And has them back",w.held[0x4CF871D0]==at and w.held[0x308588E6]==at)
    -- Back acts inside the app: one page at a time, then the home screen. The phone stays.
    for _,button in {0x08,0x02,0x52,"pad B"} do
        w=ready() toPay(w)
        w.check("On the page that asks",w.reads("Conferma"))
        w.pressed=button w.run(.1) w.pressed=nil w.run(.1)
        w.check("Back: the car",w.page~=nil and not w.reads("Conferma") and w.home)
        w.pressed=button w.run(.1) w.pressed=nil w.run(.1)
        w.check("Back: the list",w.page~=nil and w.token~=0 and w.home)
        w.pressed=button w.run(1)
        w.check("Back: the home screen, while the button is still down",w.page==nil and w.token==0 and w.home and not w.away)
        w.pressed=nil w.run(.5)
        w.check("The phone is still open",w.home and not w.away and w.seen("closed, by the player") and not w.seen("put away"))
        w.pressed=button w.run(.1) w.pressed=nil w.run(.1)
        w.check("Only back on the home screen puts it away",not w.home and w.away==1)
    end
    w=ready() w.launch=true w.run(.3) w.push("back")
    w.check("Back during the first picture",w.page==nil and w.token==0 and w.home and not w.away)
    w=ready() w.start() w.push("back") w.launch=true w.run(2)
    w.check("Opened again at once",w.page~=nil and w.token~=0)
    w.push("ok") w.check("And it reacts",w.reads("Acquista"))
    w.pressed="pad B" w.run(.1) w.pressed=nil w.run(.1) w.pressed="pad B" w.run(5)
    w.check("Held for long: the game gets its buttons in the end",w.now-w.held[0x4CF871D0]>1)
    w=ready() w.pressed=0x0D w.launch=true w.run(2)
    w.check("The press that opened it does not choose",w.reads("Auto") and not w.reads("Acquista"))
    w.pad=true w.pressed=nil w.run(.1) w.push("pad A") w.check("A pad works",w.reads("Acquista"))
    w.launch=true w.run(.3) w.check("A launch from below changes nothing",w.reads("Acquista") and w.seen("still hears the confirm button"))
    w.unload()
    w.check("Unload leaves nothing",w.tile()==nil and w.token==0 and w.page==nil)
end
do
    -- The phone is busy: the card comes later, and only then the buzz of our own.
    local w=hands(world({nodes={1,3,4}})) w.noCards=true app(w) cadillac(w) w.run(20)
    w.check("No card taken yet",#w.news==0 and w.offered>3 and w.buzz==0)
    w.noCards=false w.run(4)
    w.check("Both come once the phone is free",#w.news==2 and w.rings==2 and w.buzz==0 and #w.notices==0)
    w=hands(world({nodes={1,3,4},noCards=true})) app(w) cadillac(w) w.run(150)
    w.check("A phone without cards still gets the app",#w.news==0 and w.buzz==2 and w.tile()~=nil and w.dots[w.tile()]==true and not w.seen("error"))
end
do
    -- The wheel of the colours, with twelve of them.
    local looks={}
    for i,c in ipairs({"0B0C0E","2E3236","7E858C","C9CED3","F2F3F2","14233F","1D4FA8","5B2A86","1F4D33","B3161E","8A5A2B","E0701A"}) do table.insert(looks,{id="c"..i,name="Colour "..i,color=c}) end
    local card={model="testcar",name="Test Car",price=1000,order=0,room={wide=2,high=1.5,long=4.6},half=2.2,rest=.5,photo="mine/car.jpg",looks=looks}
    local w=ready({exports={["carbox.car.testcar"]=function() return card end}})
    -- Middle and size of the solid discs with that colour.
    local function discs(color)
        local out={}
        for line in string.gmatch(w.page or "","[^\n]+") do
            local f=string.split(line,"\t")
            if f[1]=="rect" and f[7]==color.."FF" and f[4]==f[5] then table.insert(out,{x=tonumber(f[2])+tonumber(f[4])/2,size=tonumber(f[4])}) end
        end
        return out
    end
    local function stands(i,x,size) local d=discs(looks[(i-1)%12+1].color)[1] return d~=nil and math.abs(d.x-x)<.2 and math.abs(d.size-size)<.2 end
    w.start() w.push("ok") w.run(.5)
    w.check("Wheel: the chosen one large in the middle",stands(1,256,76))
    w.check("Its neighbours at its sides, also past the end",stands(2,354,44) and stands(12,158,44))
    w.check("Those after them are blurred",#discs(looks[3].color)==0 and #discs(looks[11].color)==0 and w.has(looks[3].color) and w.has(looks[11].color))
    w.shot("wheel-1")
    local pages=w.pages w.run(1)
    w.check("At rest no new page is sent",w.pages==pages)
    w.pressed=0x27 w.run(.07) w.pressed=nil
    local d=discs(looks[2].color)[1]
    w.check("It turns instead of jumping",w.reads("Colour 2") and d~=nil and d.x>258 and d.x<353) w.shot("wheel-2")
    w.run(1) w.check("And comes to rest on the new one",stands(2,256,76) and stands(1,158,44)) w.shot("wheel-3")
    for i=3,14 do w.push("right") end w.run(1)
    w.check("Once round",w.reads("Colour 2") and stands(2,256,76))
    for _=1,3 do w.push("left") end w.run(1)
    w.check("Backwards past the first",w.reads("Colour 11") and stands(11,256,76) and stands(12,354,44) and stands(10,158,44)) w.shot("wheel-4")
    w.push("ok") w.push("back") w.run(.5) w.check("The same after the bill",stands(11,256,76))
end
do
    -- A car with colours.
    local looks={{id="red",name={en="Red",it="Rosso"},color="CC2222",items={0x11,0x22}},{id="blue",name={en="Blue",it="Blu"},color="2244CC",color2="FFFFFF",photo="mine/blue.jpg"},{id="black",name="Nero",color="111111"}}
    local card={model="testcar",name="Test Car",price=1000,order=0,room={wide=2,high=1.5,long=4.6},half=2.2,rest=.5,photo="mine/car.jpg",looks=looks}
    local w=ready({exports={["carbox.car.testcar"]=function() return card end}})
    w.start() w.push("ok")
    w.check("The first colour",w.reads("Colore  ·  Rosso") and w.has("mine/car.jpg") and w.has("CC2222FF")) w.shot("colour-it")
    w.push("right")
    w.check("Right: the next one, with its own photo",w.reads("Blu") and w.has("mine/blue.jpg") and w.chosen()=="Acquista")
    w.push("left") w.push("left") w.check("Left: round to the last",w.reads("Nero")) w.run(1) w.shot("colour3-it") w.push("left")
    w.push("ok") w.check("It is on the bill",w.reads("Colore") and w.reads("Blu")) w.shot("bill-it")
    w.push("down") w.push("ok")
    w.run(5) w.check("And with the car",w.save()=="b1|1|1|testcar,done,0,0,1000,0,blue" and w.has("2244CCFF"))
    local again=ready({saves=w.saves,exports=w.exports}) again.start() again.push("right")
    w.check("Still there after a restart",again.reads("Test Car") and again.has("2244CCFF") and again.save()==w.save())
    local function refused(l,why)
        local b=ready({exports={["carbox.car.bad"]=function() return {model="testcar",name="x",price=1,room={wide=2,high=1.5,long=4.6},half=2.2,rest=.5,looks=l} end}})
        b.start() return not b.reads("$1") and b.seen("refused: looks"..why)
    end
    w.check("A faulty colour is named",refused({{id="a b",name="x",color="112233"}}," 1: id") and refused({{id="a",name="x",color="red"}}," 1: color")
        and refused({{id="a",name="x",color="112233"},{id="a",name="y",color="112233"}}," 2: id") and refused({{id="a",name="x",color="112233",items={0}}}," 1: items"))
end
do
    -- Every page in every language.
    local codes={en=0x08659ED8,it=0x16E0B732,fr=0xAA176149,de=0x64CB58DA,es=0xC15B10C4,esmx=0xA39448F0,pt=0xBCC4F740,pl=0x0FFE1DB5,ru=0xCF079985,ja=0x8CC421EB,ko=0x05EB1317,zhs=0xB45136C5,zht=0x1A5A8ADA}
    local names={}
    for n in codes do table.insert(names,n) end
    table.sort(names)
    for _,n in names do
        local w=ready({lang=codes[n],saves={[0]="b1|1|0|"},bank=1000})
        w.start() if n~="it" then w.shot("hello-"..n) end
        w.push("ok") if n~="it" then w.shot("cars-"..n) end
        w.push("ok") if n~="it" then w.shot("car-"..n) end
        w.push("ok") w.push("down") w.push("ok") if n~="it" then w.shot("pay-"..n) end
        w.bank=9000000 w.push("down") w.push("ok") if n~="it" then w.run(5) w.shot("owned-"..n) w.push("back") w.push("right") w.shot("mine-"..n) end
        w.check("All pages in "..n,w.bank==9000000-PRICE and not w.seen("error"))
    end
end
do
    -- While testing the Cadillac costs nothing. The bank is not asked at all.
    local w=ready({testing=true,bank=12})
    w.start() w.check("The test price",w.reads("$0") and not w.reads("$250,000"))
    w.push("ok") w.push("ok") w.push("down") w.push("ok")
    w.check("Bought for nothing",w.bank==12 and w.paid==nil and w.reads("È tua") and w.save()=="b1|1|1|cadvsr23,done,0,0,0,0,whelen-red")
    w=ready() w.start() w.check("The price of a release",w.reads("$250,000") and not w.reads("$0"))
end
do
    -- A save from the time when the app was called BoxCar.
    local was="b1|1|1|cadvsr23,done,1,2,250000,0;testcar,way,1,9999999999,1000,0,blue"
    local w=ready({saves={},old={[0]=was}})
    w.check("The old orders are there, and stored under the new name",w.save()=="b1|1|1|cadvsr23,done,0,0,250000,0;testcar,done,0,0,1000,0,blue" and w.tile()~=nil and #w.news==0 and w.writes==1)
    w.run(5) w.check("Only once",w.writes==1 and w.oldReads==1)
    w=ready({saves={[0]="b1|1|1|"},old={[0]=was}})
    w.check("New orders go before old ones",w.save()=="b1|1|1|" and w.oldReads==nil)
    w=ready({saves={},old={[0]=was},oldUnread=true}) w.run(60)
    w.check("Old orders that cannot be read are not replaced by none",(w.writes or 0)==0 and w.tile()==nil and #w.news==0 and w.oldReads==1)
    w.gen=1 w.saves[1]="b1|1|1|" w.run(3) w.check("The next save is fine again",w.tile()~=nil)
    w=ready({saves={},old={[0]="something else"}})
    w.check("Nor are old ones that make no sense",(w.writes or 0)==0 and w.tile()==nil and w.oldReads==1)
end
-- The app is on the phone of whoever is played.
do
    local w=ready() w.home=false w.run(1)
    local first=w.tile()
    w.who="lucia" w.run(1)
    w.check("Lucia's phone gets the app as well",first~=nil and w.tile()~=nil and w.tile()~=first and w.seen("another phone, the app is put on it"))
    local second=w.tile() w.run(5)
    w.check("Once",w.tile()==second)
    w.home=true w.run(3)
    w.check("Nothing while her phone is open",w.tile()==second and not w.seen("not finished"))
    w.launch=true w.run(2)
    w.check("It opens there",w.page~=nil and w.token==second)
    w.push("back") w.push("back") w.home=false w.run(1)
    w.who="jason" w.run(1)
    w.check("And back on Jason's",w.tile()~=nil and w.tile()~=second)
    w.home,w.fill=true,true w.run(1)
    w.check("The game gets its time to finish the icons",w.fill)
    w.run(1)
    w.check("Icons never finished: added again",not w.fill and w.seen("the icons were not finished"))
    w.home=false w.run(1) w.home,w.appsOff=true,true w.run(3)
    w.check("Switched off by VISE: said once",w.seen("VISE has switched off the apps on the phone") and not w.seen("error"))
end
