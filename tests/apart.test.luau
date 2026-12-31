-- Every car is a mod of its own that can be switched off, and so is the app.
do
    -- The Cadillac without the app: its liveries still follow the paint.
    local w=hands(world({saves={[0]="b1|1|1|"},nodes={4}}))
    w.paints={[0x222]={20,60,200}}
    w.cars.CCCCCCCCCCCCCCCC={model="mm_cadvsr23",x=0,y=-480,z=5,yaw=0,at=-9}
    cadillac(w) w.run(5)
    local car=w.cars.CCCCCCCCCCCCCCCC
    w.check("without the app: the first livery",w.livery=="whelen-red" and w.tile()==nil)
    car.paint=0x222 w.run(1.3)
    w.check("and the paint shop changes it",w.livery=="wtr-blue")
    w.liverySaves[3]="cadvsr23,wtr-black,715FD87B" w.gen=3 car.paint=0x715FD87B w.livery=nil w.run(4)
    w.check("what was picked in the app earlier is kept",w.livery=="wtr-black" and w.liverySaves[3]=="cadvsr23,wtr-black,715FD87B")
end
do
    -- The app without any car.
    local w=hands(world({nodes={1,3,4}})) app(w) w.run(150)
    w.check("the app comes on its own",w.tile()~=nil and not w.seen("error"))
    w.start() w.push("ok") w.push("ok")
    w.check("and says that there are no cars yet",w.reads("Ancora nessuna auto") and not w.seen("error"))
end
do
    -- The car was switched off after it was bought. It stays the player's.
    local mine="b1|1|1|cadvsr23,done,0,0,250000,0,wtr-blue"
    local w=hands(world({saves={[0]=mine},nodes={4}})) app(w) w.run(30)
    w.check("no news about a car that is not there",#w.news==0 and w.saves[0]==mine and w.car()==nil and not w.seen("error"))
    w.start() w.push("right")
    w.check("it is still listed",w.reads("cadvsr23") and w.reads("La mod di quest'auto non è installata") and not w.seen("error")) w.shot("gone-it")
    w.push("ok") w.check("but cannot be opened",w.reads("Le mie auto") and w.car()==nil and not w.seen("error"))
    cadillac(w) w.run(5)
    w.check("switched on again: it can be called",w.reads("Cadillac V-Series R") and w.reads("Chiama  ›") and w.saves[0]==mine)
end
