-- The game's own body paints, the ones Pay 'n' Spray uses too, as colours of a card.
--     looks("my-car", "red", "blue")      the first one is the colour the car comes in
local paints={
    white={"Bianco","White","F4F4F4",0xBF536A49},
    silver={"Argento","Silver","B4B4B4",0xD25216A1},
    grey={"Grigio Nardo","Nardo grey","858585",0xB92D25D9},
    dark={"Grigio scuro","Dark grey","404243",0x2F0DE63E},
    black={"Nero","Black","0D0D0D",0xCD483452},
    red={"Rosso","Red","9C000E",0x31CF6D0F},
    bright={"Rosso acceso","Bright red","D40000",0x3FEFF3E4},
    orange={"Arancione","Orange","E05707",0xE3C925CD},
    yellow={"Giallo","Yellow","FFDA04",0x7D045893},
    lime={"Verde lime","Lime","BFBA17",0x2D25E1B9},
    green={"Verde acceso","Bright green","4BC415",0x8C52D264},
    racing={"Verde corsa","Racing green","04451A",0x27E2751E},
    teal={"Verde petrolio","Teal","0E4B4F",0x903994B7},
    sky={"Azzurro","Sky blue","5BA3F0",0x4FFAA0C6},
    blue={"Blu","Blue","2058C5",0x06C50DFF},
    navy={"Blu notte","Navy blue","112D69",0x0A5CB938},
    purple={"Viola","Purple","50398B",0x360CC493},
    bronze={"Bronzo","Bronze","784D18",0xDF67417B},
}
return function(model,...)
    local t={}
    for _,id in ipairs({...}) do
        local p=paints[id]
        table.insert(t,{id=id,name={it=p[1],en=p[2]},color=p[3],items={p[4]},photo=model.."/assets/cars/"..model.."-"..id..".jpg"})
    end
    return t
end
