-- A car as a mod of its own: its card for the CarBox app and the F3 menu, and the name that
-- shops and services use for it.
if type(vise)~="table" then return end
local card=require("@/card")
local Shop=require("@/shop")
local wing=require("@/wing").new(card.model,require("@/wing_data"))
local crash=require("@/crash").new(card.model,require("@/crash_data"))
local doors=require("@/doors").new(card.model,require("@/doors_data"))
vise.exports.provide("carbox.car."..card.model,function() return card end)
vise.on_tick(function(dt)
    Shop.tick(dt)
    if wing then wing(dt) end
    crash(dt)
    if doors then doors(dt) end
end)
vise.log("["..card.name.."] card ready")
