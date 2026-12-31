# How a phone app works in GTA VI

Notes from building CarBox on game version 1.0.2.1. We learned the method from two mods, [Vice All You Can Buy](https://github.com/lucz-dev/ViceAllYouCanBuy) by lucz-dev and PandaMart by Leering. See [Credits](../CREDITS.md).

A phone app is two separate things: a **tile** on the home screen, which VISE can make, and a **page** on the glass, which it cannot.

## The tile

| Step | Call |
| --- | --- |
| Load the picture | `vise.gameui.picture_load("@/assets/icon.png", name)` gives a key |
| Add the tile | `phone.app_add(key, label, icon)` gives an id |
| Was it opened? | `phone.app_poll(id)` returns the id once per launch |
| Take the screen | `phone.overlay_set(id, true, label)`. `false` if somebody else has it |
| Give it back | `phone.overlay_set(id, false)` |
| Still in front? | `phone.screen_state()`: `home_active`, and `overlay_token` is still your id |
| Red dot | `phone.app_dot(id, true)` |

- If `app_poll` answers `"not_found"`, the tile is gone. Add it again.
- A tile added while the phone is open appears the next time the home screen fills.
- Give the screen back on every way out: back button, phone put away, script unloaded, error.

## A notification

`VISE::_PHONE_NOTIFY` shows a card on the phone, as the game's own apps do. It takes the app, the title, the text, the picture and how long it stays (8000 ms). The sound is a call of its own, `VISE::_PHONE_PLAY_SOUND`. A text on the left of the screen is something else: that is the game's place for help.

- The game takes no card while it is busy (cutscene, another card). `notify.luau` offers it again every second, for up to a minute.
- The phone's own notification sound is `0x175D347A`.
- If no card can be shown at all, the red dot on the tile still says that there is news.

## The page

VISE (0.9.8 to 0.9.10) has no call to draw on the phone. The phone's screen is a texture the game draws every frame: **512 × 1024**, RGBA8. `phone-canvas.asi` puts a finished picture over it:

1. It exchanges three entries in Direct3D 12's own method tables: `ID3D12GraphicsCommandList7::Barrier`, `ID3D12GraphicsCommandList::Reset` and `ID3D12CommandQueue::ExecuteCommandLists`. The game's own code is not touched, so this part does not depend on addresses inside the game.
2. When the game has finished drawing the phone, a texture barrier takes the texture out of the render-target (or copy) layout. That moment is recognised by the texture's size and format.
3. Right before that barrier it records a copy of our picture into the same command list, then lets the game go on.

`Reset` and `ExecuteCommandLists` are only there to find command lists that use another method table than the first one.

The picture is drawn beforehand with Direct2D and DirectWrite, in memory and on a thread of its own. The game's threads only copy it. Upload buffers are used in a ring of twelve, because the graphics card may still read an older one.

Without a page on show, each barrier call costs one comparison. The hook is not even installed before the first page.

### What can go wrong

- **Another texture with the same size and format** would be painted over as well while the app is open.
- **A game update that changes the phone's texture** means no copy happens. The plugin reports it after two seconds and the app closes. Nothing is bought that way: the pay button only works once its page was really shown.
- **Two mods that hook the same methods** (PandaMart, Vice All You Can Buy, an upscaler) should work in a chain. This is not tested.

## The page format

A script sends `vise.events.emit("phone_canvas:show", {app=..., page=..., parts={...}})`. Any mod can use the plugin this way.

`page` is a number that goes up with every new page. `parts` is a list of texts, because VISE limits one text to 4 KiB and one event to 32 KiB. Each line of a part is one instruction, with **tabs** between the values:

```
fill    colour
rect    x  y  w  h  radius  colour
grad    x  y  w  h  radius  colour-top  colour-bottom
image   x  y  w  h  radius  file-below-packages  [opacity 0 to 1]
text    x  y  w  h  size  weight  l|c|r  colour  lines  the text
```

- The page is 512 × 1024 with 0,0 at the top left. Colours are `RRGGBBAA`.
- Later instructions are drawn over earlier ones. At most 400 a page.
- A picture fills its place and is cut to fit. A missing one becomes a grey area.
- A single line that is too long is set smaller, down to 70 %, and then ends in dots. With `lines` above 1 it wraps.

| Event | Direction | Meaning |
| --- | --- | --- |
| `phone_canvas:show` | to the plugin | Draw and show this page |
| `phone_canvas:hold` | to the plugin | `{app, page}`, still wanted. Send it every half second. After 2.5 s of silence the screen goes back to the game |
| `phone_canvas:hide` | to the plugin | `{app}`, done |
| `phone_canvas:shown` | to the scripts | `{app, page}`, it is on the glass |
| `phone_canvas:failed` | to the scripts | `{app, page, why}` |

`package/carbox/scripts/lib/glass.luau` does all of this and can be copied into another mod.

### Buttons

While a page is on show, `glass.luau` switches off the game's own reactions to the phone's buttons, 161 controls in all. Without that the home screen under the app hears them too: X opens the reminders there, and B puts the whole phone away.

After the app has closed they stay off until every button was let go (`settle`). Otherwise the press that leaves the app would also close the phone.

Back (B, R, Backspace or the right mouse button) goes one page back, and from the first page to the home screen.

## Money

`VISE::_BANK_DEBIT` takes the amount from the bank through the game's own booking. It returns the amount, `0` if there is not enough, and `-1` if it cannot answer right now. CarBox writes the car into the save **before** it asks for the money and takes it out again if the bank refuses. Both happen in the same tick.

## Saves

`vise.gameui.save_get` and `save_set` keep up to 4096 bytes in the player's own save. The generation number changes when another save is loaded. CarBox checks it again before anything that cannot be undone. A state it cannot read is left as it is.
