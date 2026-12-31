-- Registering a car from the app is free: the shop takes its fee, the app gives it back.
local function drive(opt)
    local w=hands(world(opt or {saves={[0]="b1|1|1|"},nodes={4}}))
    w.cars.CCCCCCCCCCCCCCCC={model="mm_cadvsr23",x=-630,y=-250,z=6,yaw=0,at=0}
    w.seat="CCCCCCCCCCCCCCCC"
    app(w) cadillac(w)
    w.run(5)
    return w
end
do
    local w=drive()
    w.check("the shop's words say that it is free",w.labels[0xC54DE3F2]=="Register (rimborsata)" and w.count(w.labels)==3)
    w.bank-=40 w.run(4)
    w.check("a repair is paid as usual",w.bank==4999960 and not w.credits)
    w.bank-=11900 w.run(6)
    w.check("the fee comes back to the bank",w.bank==4999960 and w.credits==1)
    w.check("and the phone says so",w.said("Registrazione gratuita: $11,900 rimborsati"))
    w.run(20)
    w.check("only once",w.bank==4999960 and w.credits==1 and (w.wallet or 0)==0)
    w.cars[w.seat].x=0 w.run(1)
    w.check("away from the shop the words are the game's own",next(w.labels)==nil)
end
do
    local w=drive()
    w.wallet=5000 w.run(1)
    w.wallet=0 w.run(.3) w.bank-=6900 w.run(6)
    w.check("a fee from both pockets goes back to both",w.wallet==5000 and w.bank==5000000)
end
do
    local w=drive()
    w.credit=-1 w.bank-=11900 w.run(8)
    w.check("a busy bank is asked again",w.credits>3 and w.bank==4988100 and (w.wallet or 0)==0)
    w.credit=nil w.run(3)
    w.check("until it takes the money",w.bank==5000000)
end
do
    local w=drive()
    w.credit=0 w.bank-=11900 w.run(8)
    w.check("a full account: cash instead",w.wallet==11900)
end
do
    local w=drive()
    w.cars[w.seat].speed=20 w.bank-=11900 w.run(8)
    w.check("nothing for money that goes while driving by",not w.credits)
    w.cars[w.seat].speed=0 w.bank-=400000 w.run(8)
    w.check("nothing for a sum no shop asks",not w.credits)
    w.cars[w.seat].x=-500 w.run(1) w.bank-=11900 w.run(8)
    w.check("nothing outside the shop",not w.credits)
end
do
    local w=drive()
    w.cars[w.seat].model="mm_testcar" w.run(1)
    w.check("other cars pay",next(w.labels)==nil)
    w.bank-=11900 w.run(8)
    w.check("and get nothing back",not w.credits)
end
do
    local w=drive()
    w.bank-=11900 w.run(.3) w.gen=1 w.saves[1]="b1|1|1|" w.run(8)
    w.check("another save has nothing to get back",not w.credits)
end
do
    local w=drive({saves={[0]="b1|1|1|"},nodes={4},broken="VISE::_GET_TEXT_LABEL"})
    w.check("a fault ends it and leaves the app",w.seen("registration is not free this time") and w.tile()~=nil and not w.seen("error "))
end
