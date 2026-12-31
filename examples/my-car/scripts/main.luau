-- The smallest car mod that CarBox can sell. The car itself (model, handling, vehicle
-- registry) comes from your own mod. This script only hands over its card.
-- Every field is explained in docs/ADD-A-CAR.md.
local card={
    model="mycar",                      -- the spawn name of the car
    name="My Car GT",
    maker="My Brand",
    price=450000,
    photo="my-car/assets/photo.jpg",    -- <folder below packages>/<file>
    facts={{"speed","310 km/h"},{"weight","1,350 kg"},{"seats","2"}},
    rest=.45,                           -- height of the car's origin above the floor
}
vise.exports.provide("carbox.car."..card.model,function() return card end)
vise.log("[My Car] card ready")
