-- The bumper's script with a car made here.
local inside,model,valid,fault,broken=true,"0x0A1B",true,false,{}
local v,p,f={0,0,0},{0,0,0},{0,1,0}
local touched,list=true,{}
local deaf=0 -- how many times the game does not listen
local CAR=string.rep("\1",16)
vise={mm3_64=function() return "0xa1b" end,joaat=function(n) return ({bumper_f=11,bumper_r=22,wing_lf=31,wing_rf=32,headlight_l=41,headlight_r=42,mirror_l=51,mirror_r=52})[n] end,log=function(s) fault=s end,
    native={available=function() return true end,handle_valid=function(e) return e~=nil and valid end}}
local joint={[11]=25,[22]=41,[31]=60,[32]=61,[41]=70,[42]=71,[51]=80,[52]=81}
local REST={l={-.8,1.8,.2},r={.8,1.8,.2}}
local drawn={[70]={-.8,1.8,.2},[71]={.8,1.8,.2}}
local M=CRASH({debug=false,call=function(n,sig,a,b)
    if n=="PLAYER::PLAYER_PED_ID" then return "ped" elseif n=="PED::GET_VEHICLE_PED_IS_USING" then return if inside then CAR else nil
    elseif n=="ENTITY::GET_ENTITY_MODEL" then return model elseif n=="ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME" then return joint[b]
    elseif n=="ENTITY::GET_ENTITY_VELOCITY" then return v[1],v[2],v[3] elseif n=="ENTITY::GET_ENTITY_COORDS" then return p[1],p[2],p[3]
    elseif n=="ENTITY::GET_ENTITY_FORWARD_VECTOR" then return f[1],f[2],f[3] elseif n=="ENTITY::HAS_ENTITY_COLLIDED_WITH_ANYTHING" then return touched
    elseif n=="ENTITY::_GET_LAST_DRAWN_POSITION_OF_ENTITY_BONE" then return drawn[b][1],drawn[b][2],drawn[b][3]
    elseif n=="ENTITY::_IS_FRAGMENT_BONE_BROKEN" then return broken[b]==true
    elseif n=="ENTITY::_BREAK_ENTITY_FRAGMENT_AT_BONE" then if deaf>0 then deaf-=1 else broken[b]=true end table.insert(list,b) return end error(n) end})
local bad=0
local function check(what,ok) print((if ok then "PASS " else "FAIL ")..what) if not ok then bad+=1 end end
local tick=M.new("m",REST)
local rate=60
local function run(s) for _=1,math.floor(s*rate+.5) do for k=1,3 do p[k]+=v[k]/rate end tick(1/rate) end end
-- From one velocity to another within `time`.
local function blow(from,to,time) local was=table.clone(broken) v={from[1],from[2],from[3]} run(1) list={} broken=was -- the jump to `from` is not part of the test
    local n=math.max(1,math.floor(time*rate+.5))
    for i=1,n do for k=1,3 do v[k]=from[k]+(to[k]-from[k])*i/n end run(1/rate) end run(1) return list end
local function whole() broken={} end
local r=blow({0,36,0},{0,-2,0},.05) check("130 km/h into a wall: the front one, once",#r==1 and r[1]==25)
check("another blow: already off",#blow({0,36,0},{0,0,0},.05)==0)
whole() check("repaired: comes off again",#blow({0,36,0},{0,0,0},.05)==1)
whole() check("50 km/h: the game's own way",#blow({0,13.9,0},{0,0,0},.05)==0)
check("full brakes from 300: nothing",#blow({0,83,0},{0,0,0},6)==0)
check("a hard launch: nothing",#blow({0,0,0},{0,30,0},2.4)==0)
r=blow({0,-30,0},{0,0,0},.05) check("backwards: the rear one",#r==1 and r[1]==41)
whole() r=blow({0,5,0},{0,27,0},.06) check("run into from behind: the rear one",#r==1 and r[1]==41)
whole() check("hit in the side: nothing",#blow({0,20,0},{22,18,0},.05)==0)
check("landing after a jump: nothing",#blow({0,30,-20},{0,28,0},.05)==0)
v={0,40,0} run(1) list={} p={900,0,50} v={0,0,0} run(1) check("taken somewhere else: nothing",#list==0)
touched=false check("speed taken away without touching: nothing",#blow({0,40,0},{0,0,0},.02)==0) touched=true
rate=20 r=blow({0,36,0},{0,0,0},.05) check("20 frames a second: still felt",#r==1) rate=60
whole() f={1,0,0} r=blow({40,0,0},{0,0,0},.05) check("driving east: the front one",#r==1 and r[1]==25) f={0,1,0}
whole() inside=false check("nobody inside: nothing",#blow({0,36,0},{0,0,0},.05)==0)
inside=true model="0x0A1C" check("another model: nothing",#blow({0,36,0},{0,0,0},.05)==0) model="0x0A1B"
whole() deaf=3 check("the game does not listen at first: asked again until it goes",#blow({0,36,0},{0,0,0},.05)==4 and broken[25]==true)
run(1) whole() deaf=99 blow({0,36,0},{0,0,0},.05) run(6) local n=0 for _,b in ipairs(list) do if b==25 then n+=1 end end check("it never listens: asked a few times, then left",n==M.tries) deaf=0
whole() deaf=99 blow({0,36,0},{0,0,0},.05) valid=false list={} run(3) check("the car is gone meanwhile: nothing",#list==0) valid=true deaf=0
inside=true
local function lamp(side,x,y,z) local q=REST[side] drawn[if side=="l" then 70 else 71]={q[1]+x,q[2]+y,q[3]+z} end
whole() v={0,0,0} run(1) list={} run(3) check("a whole car standing: nothing",#list==0)
lamp("r",.02,.09,-.03) run(3) check("a dented wing: stays on",#list==0)
lamp("r",-.17,.75,0) run(.2) lamp("r",0,0,0) run(2) check("only for a moment: stays on",#list==0)
lamp("r",-.17,.75,0) run(3) check("the right wing torn open: falls, once, and the mirror with it",#list==2 and list[1]==61 and list[2]==81)
run(3) check("already gone: not asked again",#list==2)
whole() list={} lamp("l",-.07,.38,.13) deaf=2 run(3) check("both open, the game does not listen at first: both go",broken[60]==true and broken[61]==true and broken[80]==true and broken[81]==true) deaf=0
broken={[81]=true} list={} run(3) check("the mirror already off: only the wings and the other mirror",#list==3)
whole() list={} drawn[70]={0,0,0} drawn[71]={0,0,0} run(3) check("nothing drawn yet: nothing",#list==0)
lamp("l",0,0,0) lamp("r",0,0,0) run(1) check("repaired: nothing",#list==0)
lamp("r",.3,.3,0) tick=M.new("m",false) run(3) check("headlights not on the wings: nothing",#list==0)
check("no fault",fault==false)
if bad>0 then error("FAILED") end print("ALL PASSED")
