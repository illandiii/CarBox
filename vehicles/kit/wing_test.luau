-- luau wing_test.luau: the wing's script with a car made here.
local speed,inside,model,valid,sent,fault=0,true,"0x0A1B",true,{},false
local CAR,OTHER=string.rep("\1",16),string.rep("\2",16)
local using=CAR
vise={mm3_64=function() return "0xa1b" end,log=function(s) fault=s end,events={emit=function(n,p) assert(n=="cadillac_engine:wing") p.at=os.clock() table.insert(sent,p) end},
    native={available=function() return true end,handle_valid=function(e) return e~=nil and e~="" and valid end}}
local M=WING({call=function(n)
    if n=="PLAYER::PLAYER_PED_ID" then return "ped" elseif n=="PED::GET_VEHICLE_PED_IS_USING" then return if inside then using else nil
    elseif n=="ENTITY::GET_ENTITY_MODEL" then return model elseif n=="ENTITY::GET_ENTITY_SPEED" then return speed end error(n) end})
local bad=0
local function check(what,ok) print((if ok then "PASS " else "FAIL ")..what) if not ok then bad+=1 end end
local data={turns=1,carries=8,stays=282,rest=.4955,up=.15}
check("a car without a wing has no script",M.new("m",false)==nil)
local tick=M.new("m",data)
local function run(s,v) if v then speed=v/3.6 end for _=1,math.floor(s*30+.5) do tick(1/30) end end
local function up() local p=sent[#sent] return p and tonumber(p.up,16)/1e6 end
run(1,0)
check("sitting down: once at rest",#sent>=1 and up()==0 and sent[1].rest=="00078F8C" and sent[1].turns=="00000001" and sent[1].carries=="00000008" and sent[1].stays=="0000011A" and sent[1].car==string.rep("01",16))
run(1,100) check("100 km/h: down",up()==0)
local n=#sent run(.3,115) check("115 km/h: on its way, softly",up()>0 and up()<.15 and #sent>n+4)
run(1) check("then up, 15 cm",up()==.15)
n=#sent run(3) check("up: one order a frame, for the tilt",#sent-n>=89 and #sent-n<=91)
run(1,75) check("braking down to 75: still up",up()==.15)
run(2,60) check("60 km/h: down",up()==0)
n=#sent run(3) check("down: no needless orders",#sent-n>=2 and #sent-n<=4)
local most,last=0,0 speed=130/3.6 for _=1,60 do tick(1/30) local u=up() most=math.max(most,math.abs(u-last)) last=u end
check("no jumps",most<.015 and up()==.15)
inside=false run(.5) check("jumped out at 130: stays up while it rolls",up()==.15)
run(2,20) check("and goes down when it is slow",up()==0)
n=#sent run(3) check("then it is left alone",#sent==n)
inside=true using=OTHER run(.5,0) check("another car of the model starts at rest",sent[#sent].car==string.rep("02",16) and up()==0)
run(2,200) valid=false n=#sent run(2) check("car gone: silence",#sent==n)
valid=true model="0x0A1C" run(2) check("another model: silence",#sent==n)
model="0x0A1B" vise.events.emit=function() error("broken") end run(1,0) check("an error switches it off and says so",type(fault)=="string") fault=false run(1,200) check("only once",fault==false)
valid,inside,using=true,true,CAR vise.events.emit=function(_,p) table.insert(sent,p) end
tick=M.new("m",{turns=1,carries=8,stays=282,rest=.4955,up=.1,back=.25,behind=1.9})
run(2,200) local p=sent[#sent] check("a wing that moves back: 10 cm up, 25 cm back",up()==.1 and tonumber(p.back,16)==250000 and tonumber(p.behind,16)==1900000)
run(3,20) p=sent[#sent] check("and home again",up()==0 and tonumber(p.back,16)==0)
tick=M.new("m",{turns=1,carries=8,stays=282,rest=.4955,swing=math.rad(60),ahead=.102,above=.214,behind=1.9})
local function low(h) local v=tonumber(h,16) return (if v>=2147483648 then v-4294967296 else v)/1e6 end
run(2,200) p=sent[#sent] check("a bracket that swings: 24 cm back and 2 cm lower",math.abs(low(p.back)-.2363)<.001 and math.abs(low(p.up)+.0187)<.001 and math.abs(low(p.swing)-math.rad(60))<1e-5)
run(3,20) p=sent[#sent] check("and folded in",low(p.up)==0 and low(p.back)==0 and low(p.swing)==0)
if bad>0 then error("FAILED") end print("ALL PASSED")
