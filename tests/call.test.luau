-- Calling a car that was bought.
local LOOKS={{id="red",name={en="Red",it="Rosso"},color="CC2222",items={0x11,0x22}},{id="blue",name={en="Blue",it="Blu"},color="2244CC",items={0x33}}}
local TEST={model="testcar",name="Test Car",price=1000,order=0,rest=.5,photo="mine/car.jpg",looks=LOOKS}
local BOTH="b1|1|1|testcar,done,0,0,1000,0,red;cadvsr23,done,0,0,250000,0,whelen-red"
local function ready(opt)
    opt=opt or {}
    opt.saves=opt.saves or {[0]=BOTH}
    opt.exports={["carbox.car.testcar"]=function() return TEST end}
    local w=hands(world(opt)) app(w) cadillac(w)
    w.run(3)
    return w
end
-- From the closed phone to the page of a car.
local function page(w,name)
    w.home=true w.start() w.push("right")
    for _=1,2 do
        w.push("ok") if w.reads(name) and w.chosen()~="" then return end
        w.push("back") w.push("down")
    end
    error("no page of "..name)
end
local function cars(w,model) local n,one=0,nil for h,e in w.cars do if e.model=="mm_"..model then n+=1 one=h end end return n,one end
local function blip(w) for _,b in w.blips do return b end return nil end
local function away(w,c) return math.sqrt((c.x-w.x)^2+(c.y-w.y)^2) end
do
    local w=ready() page(w,"Test Car")
    w.check("The button",w.chosen()=="Chiama" and w.reads("Rosso"))
    w.push("ok")
    w.check("On its way",w.reads("Sta arrivando") and w.chosen()=="Sta arrivando") w.shot("coming-it")
    w.push("ok") w.run(2.5)
    local n,h=cars(w,"testcar") local c=w.cars[h]
    w.check("One car, however often it is pressed",n==1 and w.carsMade==1)
    w.check("On the road, at its right side",c.x>31.5 and c.x+.98<35 and math.abs(c.yaw)<.01 and away(w,c)>9 and away(w,c)<90)
    local x,y=c.x-w.x,c.y-w.y+3
    w.check("Where the player does not look",y<=0 or math.abs(x/y)>1.05)
    w.check("In its colour, unlocked, whole",table.concat(c.items,",")=="17,34" and c.lock==1 and c.fixed==1 and w.look.look=="red" and w.painted.look=="red")
    w.check("The phone says so",w.reads("La tua Test Car è parcheggiata qui vicino") and w.save()==BOTH) w.shot("near-it")
    w.check("And the map",blip(w)~=nil and math.abs(blip(w).x-c.x)<.1 and blip(w).text=="Test Car")
    w.x,w.y=c.x-2,c.y w.run(1) w.check("The marker stays beside it",blip(w)~=nil)
    w.seat=h w.run(1.2) w.check("And goes once the player is in",blip(w)==nil)
    -- In use: it is repaired where it is.
    c.x,c.y=200,900 w.x,w.y=200,900
    w.push("right") w.run(1) w.push("ok") w.run(1)
    w.check("Called while driving it: repaired and painted, not moved",c.fixed==2 and c.x==200 and c.y==900 and w.carsMade==1 and table.concat(c.items,",")=="17,34,51" and w.reads("è come nuova")) w.shot("fixed-it")
    w.check("The colour is kept",w.save()==string.gsub(BOTH,"red;","blue;"))
    w.seat=nil w.x=210 w.run(5) w.push("ok") w.run(1)
    w.check("Beside it as well",c.fixed==3 and c.x==200 and w.carsMade==1)
    -- Far away: the same car comes.
    w.x,w.y=0,-500 w.run(5) w.push("ok") w.run(5)
    w.check("From far away the same car comes",w.carsMade==1 and c.fixed==4 and away(w,c)<90 and c.x>31.5)
    -- Another one.
    w.push("back") w.push("back") w.run(1) page(w,"Cadillac V-Series R") w.push("ok") w.run(6)
    local m,k=cars(w,"cadvsr23")
    w.check("Another car: both are there",m==1 and cars(w,"testcar")==1 and w.carsMade==2)
    w.check("Not on top of each other",math.sqrt((w.cars[k].x-c.x)^2+(w.cars[k].y-c.y)^2)>4.5)
    c.wreck=true w.push("back") w.push("back") w.run(1) page(w,"Test Car") w.push("ok") w.run(6)
    w.check("A wreck is replaced",w.carsMade==3 and cars(w,"testcar")==2 and not w.seen("error"))
end
do
    -- With the phone in the pocket the news comes as a card.
    local w=ready() page(w,"Test Car") w.push("ok") w.home=false w.run(8)
    w.check("Closed at once: it comes anyway",cars(w,"testcar")==1 and w.said("La tua Test Car è parcheggiata qui vicino"))
end
do
    local w=ready({noStreet=true}) page(w,"Test Car") w.push("ok") w.run(6)
    local _,h=cars(w,"testcar") local c=w.cars[h]
    w.check("No road: right in front",c~=nil and math.abs(c.x)<1 and c.y>w.y+5 and away(w,c)<13)
    w=ready({noStreet=true}) w.inside=true page(w,"Test Car") w.push("ok") w.run(3)
    w.check("Not inside a house",w.carsMade==nil and w.reads("Qui non c'è posto per un'auto")) w.shot("noroom-it")
    w=ready() w.inside=true page(w,"Test Car") w.push("ok") w.run(6)
    w.check("From inside a house it waits on the street",cars(w,"testcar")==1)
    w=ready() w.sea=true page(w,"Test Car") w.push("ok") w.run(3)
    w.check("Not on water",w.carsMade==nil and w.reads("Qui non c'è posto"))
    w=ready({things={{25,35,-600,-400,4,9}}}) page(w,"Test Car") w.push("ok") w.run(8)
    _,h=cars(w,"testcar")
    w.check("A blocked road: in front",h~=nil and w.cars[h].x<20)
    w=ready() w.yaw=-math.pi/2 w.x=10 page(w,"Test Car") w.push("ok") w.run(6)
    _,h=cars(w,"testcar") local e=w.cars[h]
    local x,y=rot(e.x-w.x,e.y-w.y+3,-w.yaw)
    w.check("Looking at the road: beside the picture",y<=0 or math.abs(x/y)>1.05)
end
do
    local w=ready() page(w,"Test Car") w.mission=true w.push("ok") w.run(1)
    w.check("Not during a mission",w.reads("Non disponibile durante una missione") and w.carsMade==nil)
    w.mission=false w.opt.neverLoads="mm_testcar" w.run(5) w.push("ok") w.run(22)
    w.check("A car that does not load: said",w.carsMade==nil and w.reads("La consegna non è riuscita") and not w.seen("error"))
    w.opt.neverLoads=nil w.run(5) w.push("ok") w.run(6) w.check("And tried again",w.carsMade==1)
    w.cars={} w.gen=5 w.saves[5]=BOTH w.home=false w.run(3)
    w.check("Another save: the marker is gone",blip(w)==nil)
    page(w,"Test Car") w.push("ok") w.run(6) w.check("And the car is a new one",w.carsMade==2 and not w.seen("error"))
end
do
    -- A car that was registered belongs to the garage.
    local w=ready() page(w,"Cadillac V-Series R") w.push("ok") w.run(6)
    local _,h=cars(w,"cadvsr23") local c=w.cars[h]
    w.push("back") w.push("back") w.home=false
    c.x,c.y,c.z=-630,-250,6 w.seat=h w.run(5) w.bank-=11900 w.run(6)
    w.check("Registered for free",w.credits==1 and w.bank==5000000 and w.seen("was registered, left to the game"))
    w.seat=nil w.x,w.y=0,-500 page(w,"Cadillac V-Series R") w.push("ok") w.run(6)
    w.check("The next call brings another one",w.carsMade==2 and c.x==-630 and c.fixed==1)
end
do
    -- What was ordered with the version that had the port.
    local w=ready({saves={[0]="b1|1|1|cadvsr23,way,1,9999999999,250000,0,wtr-blue;testcar,port,1,2,1000,3;cadvsr23,done,1,2,250000,0"}})
    w.start() w.push("right")
    w.check("Every order is a car now",w.reads("Le mie auto  2") and w.reads("Test Car") and w.reads("Cadillac V-Series R")) w.shot("mine2-it")
    -- Q and E turn the pages like the arrows, though the game reports Q as a button of the pad as well.
    w.push(0x51) w.check("Q goes back",w.reads("Tua") and not w.reads("Chiama")) w.shot("q-it") w.push(0x45) w.check("E goes on",w.reads("Test Car"))
    w.push("ok") w.push("ok") w.run(6)
    w.check("And can be called",w.carsMade==1 and w.livery=="wtr-blue" and w.save()=="b1|1|1|cadvsr23,way,1,9999999999,250000,0,wtr-blue;testcar,port,1,2,1000,3;cadvsr23,done,1,2,250000,0")
    w.push("right") w.run(1) w.push("ok") w.run(1)
    w.check("Stored in the short form",string.find(w.save(),"^b1|1|1|cadvsr23,done,0,0,250000,0,[%w_%-]+;testcar,done,0,0,1000,0$")~=nil)
end
do
    -- The save has room for all of them.
    local lines={}
    for i=1,64 do table.insert(lines,string.format("a_rather_long_model_%02d,done,0,0,2000000000,0,a-long-look",i)) end
    local w=ready({saves={[0]="b1|1|1|"..table.concat(lines,";")}})
    w.check("64 cars fit",#w.save()<=4096 and w.tile()~=nil)
    w.start() w.push("right") w.push("up") w.check("The last one can be reached",w.reads("a_rather_long_model_64")) w.shot("long-it")
end
