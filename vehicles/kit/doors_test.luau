-- luau doors_test.luau: the doors' script with a car and a player made here.
local CAR,OTHER,PED=string.rep("\1",16),string.rep("\2",16),string.rep("\3",16)
local into,soon,is,sitting,seatno,broken,far,model,fault=nil,nil,nil,false,-1,false,0,"0x0A1B",false
local log,angle,way,rough,block={},{},{},0,0
local wound=0
local pull=nil -- the game shutting the door itself: where it has it
vise={joaat=function(s) return s end,mm3_64=function() return "0xa1b" end,log=function(s) fault=s end,native={available=function() return true end,handle_valid=function(e) return e~=nil and e~="" end}}
local M=DOORS({call=function(n,_,a,b,c,d)
    if n=="PLAYER::PLAYER_PED_ID" then return PED elseif n=="PED::GET_VEHICLE_PED_IS_ENTERING" then return into or (b and soon or nil)
    elseif n=="PED::GET_VEHICLE_PED_IS_USING" then return is or into elseif n=="PED::IS_PED_IN_VEHICLE" then return is~=nil and b==is elseif n=="PED::GET_SEAT_PED_IS_TRYING_TO_ENTER" then return seatno
    elseif n=="PED::IS_PED_SITTING_IN_VEHICLE" then return sitting elseif n=="VEHICLE::GET_PED_IN_VEHICLE_SEAT" then return if b==seatno then PED else nil
    elseif n=="ENTITY::GET_ENTITY_MODEL" then return if a==CAR then model else "0x77" elseif n=="VEHICLE::_IS_VEHICLE_DOOR_BROKEN" then return broken
    elseif n=="VEHICLE::ROLL_UP_WINDOW" then if a~=CAR then error("another car's window") end wound+=1 return elseif n=="PAD::DISABLE_CONTROL_ACTION" then return
    elseif n=="ENTITY::GET_ENTITY_COORDS" then return if a==PED then far else 0,0,0
    elseif n=="VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO" then return pull or math.max(angle[b] or 0,block)
    elseif n=="VEHICLE::SET_VEHICLE_DOOR_SHUT" then if block>0 then table.insert(log,"FORCED") end table.insert(log,"shut"..b) rough=math.max(rough,angle[b] or 0) angle[b],way[b]=0,nil return
    elseif n=="VEHICLE::SET_VEHICLE_DOOR_CONTROL" then
        local was=angle[b] or 0 rough=math.max(rough,math.abs(math.max(d,block)-math.max(was,block))) angle[b]=d
        local now=if d>was then "up" elseif d<was then "down" else way[b] if now~=way[b] then way[b]=now table.insert(log,now..b) end return end error(n) end})
local bad=0
local function check(what,want) local got=table.concat(log," ") print((if got==want then "PASS " else "FAIL ")..what..(if got==want then "" else " ["..got.."]")) if got~=want then bad+=1 end table.clear(log) end
local tick=M.new("m",{left=0,right=2})
local function run(s) for i=1,math.floor(s*30+.5) do tick(1/30) end end
run(1) check("on foot: nothing","")
into=CAR run(1) check("getting in: opens","up0") if wound>0 then print("FAIL windows wound from outside") bad+=1 end print("     open: "..angle[0])
into,is,sitting=nil,CAR,true run(.2) check("sat down: still open","") run(.4) check("then it closes","down0") run(1) check("into the lock","shut0")
wound=0 run(20) check("driving: nothing","") print(if wound==1800 then "PASS windows kept up" else "FAIL windows "..wound) if wound~=1800 then bad+=1 end
sitting=false run(.1) check("getting out: opens","up0") run(3.5) check("slowly out: it stays open","")
is=nil far=1.2 run(1) check("standing beside it: open","") far=2.4 run(1.2) check("stepped away: closes","down0 shut0")
into=CAR run(.2) into=nil far=1.2 run(2) check("changed their mind: closes","up0 down0 shut0")
is,sitting=CAR,true run(1) sitting=false run(.7) is=nil far=2.4 run(.8) into,far=CAR,1.2 run(1) check("back in while it closes: opens again","up0 down0 up0") into=nil run(2) check("and closes","down0 shut0")
is,sitting,seatno=CAR,true,0 run(1) sitting=false run(.1) check("passenger's side: the other door","up2") is=nil run(1.4) check("stays beside it","") run(1.8) check("closes after a while","down2 shut2")
is,sitting,seatno=CAR,true,-1 run(1) sitting=false run(.7) broken=true run(.2) check("torn off while open: left alone","up0") broken,is=false,nil run(3) check("and nothing after","") angle[0],way[0]=0,nil
is,sitting,seatno=CAR,true,-1 run(1) sitting=false run(.7) is,far=nil,2.4 run(.7) block=.7 run(.9) check("somebody under it: up again","up0 down0 up0") block=0 run(3) check("they left: shut","down0 shut0")
is,sitting=CAR,true run(1) sitting=false run(.7) is=nil run(.7) block=.7 run(20) check("never free: given up, never forced","up0 down0 up0 down0 up0 down0 up0 down0") block=0 angle[0],way[0]=0,nil
broken,seatno,into=true,-1,CAR run(1) check("no door left: nothing","") broken=false into=nil run(1)
local function shuts() for i=1,14 do pull=1-i/14 tick(1/30) end end
into=CAR run(1) shuts() run(.3) check("the game shuts it behind somebody getting in: once","up0 shut0") into,is,sitting=nil,CAR,true run(3) check("and it stays shut","") pull=nil angle[0],way[0]=0,nil
sitting=false run(1) is=nil far=1.0 shuts() run(3) check("the game shuts it behind somebody getting out: once","up0 shut0") pull=nil angle[0],way[0]=0,nil
into=CAR run(1) for i=1,8 do pull=1-i/14 tick(1/30) end into,is,sitting=nil,CAR,true rough,angle[0]=0,.43 pull=nil local keep=rough run(3) check("it gives up half way: led down from there","up0 down0 shut0") rough=math.max(rough,keep)
sitting=false run(1) is=nil far=1.0 for i=1,8 do pull=1-i/14 tick(1/30) end pull=nil angle[0]=.43 into=CAR run(1) check("back in while the game shuts it: opens"..(if angle[0]>.99 then "" else " NOT"),"up0") is,sitting,into=CAR,true,nil run(2) check("then as always","down0 shut0") is,sitting,far=nil,false,0 run(1)
far=6 soon=CAR run(1) check("on their way, still far: nothing","") far=3 run(1) check("coming near: opens before they are there","up0") far=1.2 into=CAR run(.5) check("at the door: it is open","") into,soon,is,sitting=nil,nil,CAR,true run(2) check("sat down: closes","down0 shut0")
is,sitting=nil,false far=3 soon=CAR run(1) soon=nil run(2) check("turned round on the way: closes","up0 down0 shut0") soon=OTHER run(1) check("on their way to another car: nothing","") soon=nil far=0
into=OTHER run(1) check("another car: nothing","") into=nil
into=CAR run(.2) into=nil CAR=nil run(2) check("the car is gone: no fault","up0 down0 shut0")
print(if rough<.12 then "PASS moves gently" else "FAIL jumps by "..rough) if rough>=.12 then bad+=1 end
print(if fault then "FAIL "..tostring(fault) else "PASS no fault") if fault then bad+=1 end
check("ordinary doors: no script",if M.new("m",false)==nil then "" else "x")
if bad>0 then error("FAILED") end
print("ALL PASSED")
