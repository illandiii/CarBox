-- The livery follows the paint the car has in the game.
local PAINTS={[0x111]={200,20,30},[0x222]={20,60,200},[0x333]={250,200,40},[0x444]={5,5,5},[0x555]={190,195,200},[0x666]={255,60,150},[0x777]={250,250,250},[0x888]={240,120,20},[0x999]={40,120,200},[0xAA1]={0x9E,0,0},[0xAA2]={0x80,0x81,0x81},[0xAA3]={0x61,0x81,0x5E},[0xAA4]={0,0x6F,0x9D},[0xAA5]={0x23,0x23,0x23},[0xAA6]={110,50,160},[0xAA7]={245,190,210},[0xAA8]={90,58,30},[0xAA9]={190,150,50},[0xAAA]={214,196,160},[0xAAB]={150,200,60}}
local FACTORY=0x715FD87B
-- `without` is on no card at the moment. These cars have it.
local BARE={"FAFAFA","6E32A0"}
local function garage(opt)
    local w=hands(world(opt or {saves={[0]="b1|1|1|"},nodes={4}}))
    w.paints=PAINTS w.without=opt and opt.without
    w.cars.CCCCCCCCCCCCCCCC={model="mm_cadvsr23",x=0,y=-480,z=5,yaw=0,at=-9}
    app(w) cadillac(w)
    w.run(5)
    return w,w.cars.CCCCCCCCCCCCCCCC
end
do
    local w,car=garage()
    w.check("as it left the factory: the first livery",w.livery=="whelen-red")
    for paint,look in pairs({[0x222]="wtr-blue",[0x333]="cadillac-yellow",[0x444]="wtr-black",[0x555]="wtr-silver",[0x666]="cadillac-pink",[0x111]="whelen-red",[0x777]="cadillac-white",[0x888]="cadillac-yellow",[0x999]="wtr-blue",
        -- The five seen in the game, then violet, a pale pink, brown, gold, beige and lime.
        [0xAA1]="whelen-red",[0xAA2]="wtr-silver",[0xAA3]="jota-champagne",[0xAA4]="wtr-blue",[0xAA5]="wtr-black",[0xAA6]="wtr-purple",[0xAA7]="cadillac-pink",[0xAA8]="jota-gold",[0xAA9]="jota-gold",[0xAAA]="jota-gold",[0xAAB]="jota-champagne"}) do
        car.paint=paint w.run(1.3)
        w.check(string.format("paint %X gives %s",paint,look),w.livery==look)
    end
    car.paint=FACTORY w.run(1.3)
    w.check("factory paint again: the first one",w.livery=="whelen-red")
    local asked=w.asks car.paint=0x222 w.run(3)
    w.check("a colour is read once",w.asks==asked)
    local n=w.liveries w.run(10)
    w.check("asked for about once a second, not every tick",w.liveries-n>=9 and w.liveries-n<=11)
    car.paint=0xABC w.run(1.3)
    w.check("paint without a colour: stays as it is",w.livery=="wtr-blue")
    car.x=900 w.run(2) n=w.liveries w.run(5)
    w.check("nobody asks when no such car is near",w.liveries==n)
end
do
    -- Where white and violet have no livery the car keeps the one it wears, also after loading.
    local w,car=garage({saves={[0]="b1|1|1|"},nodes={4},without=BARE})
    car.paint=0x222 w.run(1.3)
    car.paint=0x777 w.run(1.3)
    w.check("white changes nothing",w.livery=="wtr-blue" and w.liverySaves[0]=="cadvsr23=wtr-blue,00000777")
    car.paint=0x333 w.run(1.3) w.check("the next colour does",w.livery=="cadillac-yellow" and w.liverySaves[0]=="")
    car.paint=0xAA6 w.run(1.3) w.check("violet changes nothing",w.livery=="cadillac-yellow")
    w.liverySaves[3]=w.liverySaves[0] w.saves[3]="b1|1|1|" w.livery=nil w.gen=3 w.run(4)
    w.check("still there after loading",w.livery=="cadillac-yellow")
    local stores=w.liverySaves[3] w.run(5) w.check("and stays",w.livery=="cadillac-yellow" and w.liverySaves[3]==stores)
    car.paint=0xAA2 w.run(1.3) w.check("grey is still silver",w.livery=="wtr-silver")
end
do
    -- The one from the app is not forgotten on the way over white.
    local w,car=garage({saves={[0]="b1|1|1|",[3]="b1|1|1|"},nodes={4},without=BARE})
    w.liverySaves[3]="cadvsr23,wtr-black,715FD87B"
    w.gen=3 w.run(4)
    car.paint=0x777 w.run(1.3) w.check("white on a car from the app",w.livery=="wtr-black")
    car.paint=0x111 w.run(1.3) w.check("then red",w.livery=="whelen-red")
    car.paint=FACTORY w.run(1.3) w.check("and back",w.livery=="wtr-black" and w.liverySaves[3]=="cadvsr23,wtr-black,715FD87B")
end
do
    -- A save from the time when white had none: now the car gets the white one.
    local w,car=garage({saves={[0]="b1|1|1|",[3]="b1|1|1|"},nodes={4}})
    w.liverySaves[3]="cadvsr23=wtr-blue,00000777" car.paint=0x777
    w.gen=3 w.run(4)
    w.check("white from an older save",w.livery=="cadillac-white" and w.liverySaves[3]=="")
end
do
    local w,car=garage()
    w.seat="CCCCCCCCCCCCCCCC" w.run(1.2)
    car.paint=0x333 w.run(.3)
    w.check("at the wheel, in the shop: at once",w.livery=="cadillac-yellow")
end
do
    -- Picked in the app, kept with the save, until the car is painted.
    local w,car=garage({saves={[0]="b1|1|1|",[3]="b1|1|1|"},nodes={4}})
    w.liverySaves[3]="cadvsr23,vice,715FD87B"
    w.gen=3 w.run(4)
    w.check("the one from the app, by the id it had before",w.livery=="cadillac-pink")
    car.paint=0x222 w.run(1.3)
    w.check("painted: goes by the paint",w.livery=="wtr-blue")
    car.paint=FACTORY w.run(1.3)
    w.check("only looked at another colour: back",w.livery=="cadillac-pink")
    w.gen=0 w.run(4)
    w.check("another save knows nothing of it",w.livery=="whelen-red")
    w.liverySaves[5]="cadvsr23,wtr-black,00000000\nnonsense\nother,x,12" w.saves[5]="b1|1|1|" w.gen=5 w.run(4)
    w.check("delivered before its paint could be read",w.livery=="wtr-black" and w.liverySaves[5]=="cadvsr23,wtr-black,715FD87B")
end
do
    -- From the app to the street: the car comes in the colour that was picked, and changes it when it is called in another.
    local w=hands(world({saves={[0]="b1|1|1|cadvsr23,done,0,0,3,0,wtr-silver"},nodes={4}}))
    app(w) cadillac(w) w.run(3)
    w.start() w.push("ok") w.push("ok") w.run(8)
    w.check("called in the livery that was picked last",w.car()~=nil and w.livery=="wtr-silver" and w.liverySaves[0]=="cadvsr23,wtr-silver,715FD87B")
    w.push("right") w.run(1) w.push("ok") w.run(3)
    w.check("called in the next one",w.carsMade==1 and w.livery~="wtr-silver" and w.saves[0]~="b1|1|1|cadvsr23,done,0,0,3,0,wtr-silver" and string.find(w.liverySaves[0],w.livery,1,true)~=nil)
end
do
    local w,car=garage({saves={[0]="b1|1|1|"},nodes={4},broken="VEHICLE::_GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE"})
    w.check("a fault ends it and leaves the app",w.seen("liveries do not follow the paint this time") and w.tile()~=nil and not w.seen("error "))
end
do
    local w=garage({saves={[0]="b1|1|1|"},nodes={4},oldLiveries={[0]="cadvsr23,vice,715FD87B"}})
    w.check("the livery from the time of BoxCar",w.livery=="cadillac-pink" and w.liverySaves[0]=="cadvsr23,vice,715FD87B")
end
