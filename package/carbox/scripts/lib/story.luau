-- Has the player reached a chapter? Only the story graph is read, nothing is changed.
-- A loaded campaign can have hundreds of active nodes: 64 are read at a time.
local Core=require("@/core")
local S={}
local wait,seen,scan,nodes,why=2,0,nil,nil,nil
function S.reset() wait,seen,scan=2,0,nil end
-- True once the chapter was seen twice in a row, in free roam.
function S.reached(chapter,dt)
    wait-=dt
    if wait>0 then return false end
    if not nodes then
        nodes={}
        for _,m in vise.story.list_missions() do if m.category=="Story" then nodes[m.node]=m.chapter end end
    end
    if not scan then
        wait=4
        if not Core.free() or vise.story.flow_refresh()~=true then seen=0 return false end
        wait,scan=.35,{pos=0,high=0}
        return false
    end
    if not scan.total then
        local count,reason=vise.story.flow_active_count()
        if type(count)~="number" or count<1 or count>100000 then
            if why~=reason then why=reason Core.log("story not readable: "..tostring(reason)) end
            seen,wait,scan=0,4,nil
            return false
        end
        scan.total=count
    end
    for i=scan.pos,math.min(scan.pos+63,scan.total-1) do
        scan.high=math.max(scan.high,nodes[vise.story.flow_active_node(i)] or 0)
    end
    scan.pos+=64
    if scan.pos<scan.total then return false end
    seen=if scan.high>=chapter and Core.free() then seen+1 else 0
    if S.high~=scan.high then S.high=scan.high Core.log("story: chapter "..scan.high) end
    wait,scan=4,nil
    return seen>=2
end
return S
