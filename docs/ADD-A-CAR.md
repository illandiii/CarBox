# Add a car to CarBox

CarBox does not contain cars. Each car mod brings a **card**, and CarBox puts it in the shop. The app needs no change, and it does not matter which of the two is loaded first.

A working example is in [`examples/my-car`](../examples/my-car).

## 1. Hand over the card

In a VISE script of your car mod:

```luau
local card={
    model="mycar",
    name="My Car GT",
    price=450000,
    rest=.45,
}
vise.exports.provide("carbox.car."..card.model,function() return card end)
```

CarBox looks for every export whose name starts with `carbox.car.`. A card with a mistake is left out, and `vise.log` names the field. A car the game does not know (`IS_MODEL_VALID`) is left out as well.

## 2. The fields

| Field | Needed | Meaning |
| --- | --- | --- |
| `model` | yes | Spawn name. Letters, digits and `_`. Do not change it later: saves use it. |
| `name` | yes | Name in the app and on the map |
| `price` | yes | Whole dollars |
| `testPrice` | | Price while the app is being tested (`Core.testing` in `core.luau`). `0` is allowed: then no money is moved |
| `rest` | yes | Metres from the floor to the car's origin when it stands on its wheels |
| `maker` | | Second line on the detail page |
| `photo` | | `<folder below packages>/<file>`, PNG or JPG. 1024 × 576 is plenty. The middle is shown if the shape differs. |
| `looks` | | Colours or liveries to choose from, see [below](#4-colours-and-liveries) |
| `registration` | | `"free"`: what the shop takes for registering this car is given back. Leave it out for the game's normal fee |
| `facts` | | Up to four lines: `{"speed","310 km/h"}`. The first part is a key of `words.luau`: `speed`, `weight`, `seats`. |
| `order` | | Place in the list, small numbers first. 100 if left out |
| `room`, `half`, `days`, `container`, `yard`, `chosen` | | From the time when cars came in a container. Still allowed, not used |

`maker` and the values in `facts` can be one text or a table by language: `{en="...",it="..."}`.

## 3. Measure `rest`

Place the car on flat ground and subtract the ground's height from the height of `GET_ENTITY_COORDS`. The app reads the size of the car from its model.

## 4. Colours and liveries

`looks` is a list of up to 12. The buyer picks one with left and right, sees its photo, and gets the car that way.

| Field | Needed | Meaning |
| --- | --- | --- |
| `id` | yes | Letters, digits, `_` and `-`. Do not change it later: saves use it. |
| `name` | yes | One text, or a table by language |
| `color` | yes | `RRGGBB` of the dot in the app |
| `color2` | | Second colour, a small dot inside the first |
| `photo` | | Its own picture. Without one the photo of the car is used |
| `paints` | | Only with a complete livery: up to 8 colours `RRGGBB` that lead to this look, instead of `color` |
| `was` | | The `id` this look had in an older version, so that saves still find it |
| `items` | | Up to 8 item hashes of the game that are fitted to the car: paints, wheels, any part it has |

There are three ways to colour a car.

**With the game's own paint.** The usual case. Name the paint items and nothing else is needed. Pay 'n' Spray and the workshops go on working as with any car.

```luau
looks={
    {id="red",name={en="Red",it="Rosso"},color="B3202A",items={0x12345678}},
    {id="night",name="Night blue",color="142A5A",color2="C0C4CA",items={0x23456789,0x3456789A}},
},
```

**With a script of your own.** Leave `items` out. Every time the car is called, CarBox sends the event `carbox:look` with `{model, look, car}`. `car` is the handle of the car as hexadecimal text.

**With a complete livery.** For cars whose paint is a picture, like a race car. Your mod changes it by itself, so it also works while the app is off. Copy into your package:

- `kit/livery-swap.asi` to `plugins/`, and name it under `plugins` in `vise.mod.json`
- `kit/livery.luau`, and `core.luau`, `words.luau` and `cards.luau` of the app, to `scripts/lib/`
- what [`main.luau` of the Cadillac](https://github.com/illandiii/Cadillac-V-Series-R/blob/main/cadvsr23/mod/scripts/main.luau) does: it calls `Livery.tick` and listens to `carbox:painted`, the event `{model, look, item}` that the app sends every time the car is called

Every livery is that picture in the game's own texture format, as a packed file:

```luau
paint="livery",
liveries="my-car/assets/looks",     -- holds <id>.pack of every look
factory={0x1CA3BA07},               -- the paint items the car can leave the factory with
without={"F4F4F2"},                 -- colours without a livery of their own: these paints change nothing
```

- `livery-swap.asi` exchanges the texture on the graphics card while a car of that model is near. It writes only into a texture whose smaller version matches, byte for byte, one of the car's own liveries. If it finds none it changes nothing and says so in the log.
- Every file holds the bytes of the texture exactly as they lie in the model, with the same size and format, packed by Windows. [`pack.py`](https://github.com/illandiii/Cadillac-V-Series-R/blob/main/cadvsr23/liveries/pack.py) does that. VISE takes no package above 32 MB, and a livery of 2048 pixels has 2.8 MB unpacked. The first look must be exactly the one in the model, and no two may be the same picture.
- A livery can change more than the paint. Put a folder for each part next to the `.pack` files, named after what it is and its format: `glass.bc3` (colour with transparency), `finish.bc5` (metal and roughness) or any other name with `.bc1`, `.bc3` or `.bc5`. It holds `<id>.pack` for the looks with a picture of their own and `other.pack` for all the rest. One of them must be exactly the one in the model.
- Sizes: 512, 1024 or 2048 pixels square, with all smaller levels. A plain part needs a picture in the model too, and one that no other texture of the game or of another car looks like. See `parts.py` in the link below: it hides a small mark in it.
- **Painting the car changes the livery**, at a Pay 'n' Spray or anywhere else: the look whose `paints` (or `color`) hold the nearest colour to the new paint is used. The factory paint brings back the one that was bought.
- All cars of one model share the picture. Two of them always wear the same livery.
- How the Cadillac's are drawn and encoded: [`cadvsr23/liveries`](https://github.com/illandiii/Cadillac-V-Series-R/tree/main/cadvsr23/liveries).
