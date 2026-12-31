# The game's radio

Build 1.0.2.1. From Real Garages VI's research, VISE's docs (v1.2.1: `docs/ui/radio.md`, `docs/re-deep/explosions-radio-weapons-1.0.2.1.md`)
and reading GTA6 Custom Radio 1.7.3. Tried in game: what says so. Addresses are absolute, image base 0x140000000.

## Adding a station

**VISE can already add one**: `vise.gameui.radio.station_add(label, picture?)` from Luau. In v1.2.1 its docs say byte-checked and tested
offline, "not yet run in game". **Tried by us (2026-12-30, `spikes/station`): it works**: the station is on the wheel with its
name, and can be tuned to. Its limits:

- It **takes the place of a stock station** (WKTT first), and it can't be taken off the wheel again before a restart.
- **It's silent**: the sound is up to us. Changing its picture later doesn't show until a restart.
- It copies 80 bytes of the station's description, but WKTT's is longer (32 track lists of 12 bytes from +0x40).

**Beside the stock stations** is possible: VISE's docs describe it from another mod, ViceRadio, and Custom Radio does it too.
On `audRadioAudioEntity` (pointer at 0x14AB5CDF8):

| Offset | What |
| --- | --- |
| +0x8, +0x10, +0x12 | Table of names and pictures, its count and room (u16). 0x18 bytes each: `{u32 station, u32 label, u64 texture, u32 0, u32 0}` |
| +0x40 | Table of station pointers, 256 entries |
| +0x840 | How many stations (u32, 141) |
| +0x964 | How many are on the wheel (u32, 22). The game counts this itself |
| +0x978 | Set to 1: the game sorts the list again |

- A station is 0x660 bytes, with its description at +0x360 (hash at +0x8, order key at +0xC). VISE makes one with the game's own allocator
  (0x14F97130), constructor (0x141984410) and initializer (0x14242ECB0), under the title lock.
- **The game's update** (0x14245D970, read in Ghidra) counts the visible stations each time. If that's not +0x964, or +0x978 is 1, it sorts all of
  +0x40 by order key (0x1410460C0) and writes the new count to +0x964. So a new pointer after the last and `count` + 1 are enough.
- Visible: `(flags & 0x30) != 0x10 && (flags & 0xC) != 4`, flags being the u32 at +0x1 of the description. A hidden one sorts 100,000 or 2,000,000 later.
- **Read from the running game (2026-12-30):** the 22 on the wheel have keys 1000 to 23000 in steps of 1000 (17000 is a hidden one). Track lists:
  count at +0x3C, then 12 bytes each. `2D31AB60` (14000) and `ACBC6409` (23000, last on the wheel) have one, WKTT (`8AA15692`, 22000) has 32.
- **Ours** (`plugin/src/core/station_table.hpp`): hash `5ABB00C5`, key 23500, described like the last one on the wheel, so no
  stock station changes place. The name is `vise.gameui.text_set` under that hash: the description's hash is also its label.
- **It works in game (2026-12-30):** 23 on the wheel, ours last, every stock station where it was. The first try, on an earlier build, faulted while
  making the station (caught, list unchanged). The next try worked, with a check added that the thread has the game's data. Whether that
  was the cause isn't known: 0 of 300 ticks failed the check. The log now names step and address if it happens again.
- **The name** comes from the table at +0x8, not from the station: 24 entries, station and label the same hash in all but one. Without an entry the tile
  is blank. We give the game a longer copy, from its own allocator, and leave the old one alone.
- **The picture** is the u64 in that entry: the key of a picture given to VISE, which answers for it when the wheel asks. The plugin gives VISE the cover
  itself (`plugin/src/game/pictures.hpp`: `vise_core_get_gameui_api`, `picture_rgba` at +592 of the table in v1.2.1), 256 x 256, and then sets +0x978 so the
  wheel is made again. Two names in turn, as VISE says a picture in use may keep its old pixels under the same key. Seen in game: the cover shows, and changes with the book (user, 2026-12-30).
- **The sound:** a station with a stock one's track list plays that track (heard in game). Two ways to stop it:
  - +0x10 of the description, a volume in decibels (stock: -2 to 1). **Tried at -100: the track still plays.** It only goes to two side sounds
    (0x14245E260), not to the track.
  - **No track lists** (+0x3C = 0), what we do now. 0x1402199C0 starts sounds only if 0x144F22990 finds a track list that's unlocked and not empty.
    Tuning in still works (0x142433B00), and the retune check (0x1451C3B50) doesn't look at tracks. A stock hidden station has none either.
    The two side sounds (+0x24, +0x28) are behind the same test, or +0x5EC of the station not 0: read live on ours, it's 0.
    **Tried in game: silent.** It's set when the station is made, so one that's on the wheel already keeps its track until the game restarts.
- 0x142430B90 empties the list and frees every station in it, 0x141DFF060 fills it. So look again now and then, and add ours when it's gone.
- Not known: whether a car's station is saved by hash, and what the game does with ours in a save once the mod is gone. Try it before a release.
- The docs' way: new pointers after the last station, `count` raised, `unlocked` (+0x964) not; an order key above the stock ones; then the rebuild byte.
- Two mods that both change these tables have to put up with each other: check what's there before every write, never assume 141 and 22.

## The wheel's two small lines

Song and artist, by `_FIND_ENTITY_RADIO_SONG_TEXT` and `_ARTIST_TEXT` (inside: 0x144C0BBD0 and 0x144C0BD00, `u32(entity*)`), read in Ghidra:

- The station's current track (0x145103030) has a text number (0x142462C30). The key is the hash of "<number>S" for the song, "<number>A" for the artist.
  No track, or a number of 0 or 1: the key is 0. That's ours, as it has no tracks.
- Nothing in the exe but the two natives makes these keys, so a game script brings them to the wheel.
- **Ours** (`plugin/src/game/wheel.hpp`): a hook on each runs the game's code first. Only if that says 0 and 0x144C08790 says the car is on our station
  does it give a key of ours. The words are `vise.gameui.text_set` under it: the chapter, then the book. The hooks went in while the game ran
  (2026-12-30). **It works in game**: both lines, in the wheel's own font, the song above the artist (user's screenshot).
- **The wheel is up** while the game asks for these lines, about 17 times a second, and not at other times. Next to it the HUD context `AF1BD607` goes on and
  off (table at `*(0x14A02D008)`, VISE's hud-visibility notes). We use the asking.
- The hooks were swapped with the plugin in the running game without trouble (2026-12-30).

## Making it heard

**Through the game's radio** (built 2026-12-30, `plugin/src/game/radio_sound.hpp`). Read in Ghidra, our own finding:

1. A car or headphones ("speaker") on a station adds itself to it: pointers at station +0x358, how many at +0x354. A speaker's state is at +0x38C:
   0 off, 1 starting, 2 and 3 playing, 4 held, 5 stopping.
2. While a speaker wants it, the game gives the station one of **eight slots** (0x1450E5900): number at station +0x61C, -1 for none. Tracks aren't
   asked for, so ours gets one too.
3. Each slot has four submixes, made in 0x1425A8140, numbers in tables of eight i16: `RadioDSP_n` (0x14AA341B8, 6 channels) into `RadioDjSc_n`
   (0x14AA341A8, 3) into **`Radio_S_n` (0x14AA341D8, stereo)** into `Radio_M_n` (0x14AA341C8, mono) and on.
4. The mixer (`*0x14A924088`) has its submixes at +0x18, 0x820 bytes each, count at +0x14. In one: channel buffers +0x670, channels +0x7D0, own number
   +0x7D4, +0x7FC 0 for samples (1: frequencies). A block is 256 floats a channel at 48 kHz.
5. For every submix and block the sound thread runs 0x144E59680, which first asks 0x144E597A0 "is it silent?", its only caller. **Our one hook is there:**
   for our slot's `Radio_S_n` it adds the book and says no. After that come the game's effects, the car's place, muffling and volume.

**Heard in game (user, 2026-12-30): works, but quiet**, also with Media at 10. The user's books measure -20 to -23 LUFS, music is about -10. So
`plugin/src/core/loudness.hpp` brings a book to -8, with a limiter (-12 was still too quiet; -8 is right, user, 2026-12-30); `boost` in our ini adds or takes dB.

The book moves only while the game takes blocks and a speaker is in state 2 or 3, so off is off. Only if a speaker is in state 2 or 3 for
2 s and no block was ever taken, the book goes to Windows' own output. Not for a radio that's off: after a live swap that played through Windows. `vise.log` says which, and logs slot, speakers and state.

Other ways, not taken: a hook in the audio decoder (Custom Radio 2.x, ViceRadio; differs between runners), and the game's `audExternalStreamSound`
(vtable 0x1465F7F30, given a ring buffer by 0x141AD06B0; samples read in 0x1454CEB60), where making and placing the sound would be ours.

## Natives (all under `AUDIO::`)

| Native | Handler | Signature |
| --- | --- | --- |
| `_GET_PLAYER_RADIO_STATION_HASH` | 0x144BF48C0 | `->u32` (0: off). Tried in game: follows the wheel at once, also for a new station |
| `_GET_LOCAL_PLAYER_RADIO_IS_ON` | 0x144BF4590 | `->b`. **Not the car's radio**: one the player carries (+0xFA0 of the entity). Off while a car plays our station (tried in game) |
| `_GET_ENTITY_RADIO_STATION` | 0x144BF40D0 | `h->u32` (0: none) |
| `_GET_ENTITY_RADIO_IS_ON` | 0x144BF3FF0 | `h,b->b` (true: the flag itself) |
| `_CHANGE_ENTITY_RADIO_STATION` | 0x144BF27C0 | `h,u32,b,b->b` |
| `_TURN_ENTITY_RADIO_ON`, `_OFF` | 0x144BFA5C0, 0x144BFA550 | `h,b->b` |
| `IS_RADIO_RETUNING` | 0x144BF66A0 | `->b` |
| `_SET_ENTITY_RADIO_VOLUME` | 0x144BF8A10 | `h,f32,b->b` |
| `DOES_PLAYER_VEH_HAVE_RADIO` | 0x144BF3610 | `->b` |
| `GET_NUM_UNLOCKED_RADIO_STATIONS`, `GET_RADIO_STATION_NAME` | 0x144BF4630, 0x144BF4A40 | `->i32`, `i32->u32` (a hash, not text) |
| `_FIND_ENTITY_RADIO_SONG_TEXT`, `_ARTIST_TEXT` | 0x144BF3A10, 0x144BF39B0 | `h->` a label's hash. The wheel shows the two as its small lines: a place for the book and chapter |

- `_CHANGE_ENTITY_RADIO_STATION`'s last flag stays false: true files it under an owner whose entries can be cleared when the car
  becomes the player's (0x1406E2F30).
- Turned on without a station, the radio picks one itself: set the station first.

## Why a radio changes by itself

This can take the player off our station in the middle of a book.

- The radio is vehicle component `6E24E5B7`, +0x70: station +0x1C0, on +0x3D7, state +0x38C (1 start, 2 playing, 3 retune, 5 stop).
- **Retune:** 0x144E7D6D0, while playing, asks 0x140300540; if true, the next station (0x142433A50) and state 3. True when the station is
  locked, or its signal (station +0x644) is 0.0. The signal starts at 1.0 (0x141984410) and audio rules write it (0x1407ABA20). A guess: those
  follow the place you're in. So keep our station's signal at 1.0 and check it isn't locked.
- 0x144E7D710 is checked while playing; one failure (radio off, no power) stops the sound and it starts again. Don't take a short gap for "tuned away".
- **A new car has a radio of its own:** 0x140224C20 picks on or off, and the station comes with the car.

## When a book may play, and how loud

- Paused: `MISC::_GET_PAUSE_STATE_FLAGS` (`->b`, 0x143E86BE0). In a car: `PED::IS_PED_IN_ANY_VEHICLE`. Its radio on: `_GET_ENTITY_RADIO_IS_ON` on that car.
- **Out of the car** (`reason_on_foot` in the script), as the user tells it: got out as usual the car and its radio go off, so the book waits. After a double
  press of the exit button the car plays on: the same two natives on that car (`_GET_ENTITY_RADIO_IS_ON`, `_STATION`), quieter with distance, silent at 30 m.
  Headphones: `_GET_LOCAL_PLAYER_RADIO_IS_ON` with the player's station being ours. Both work in game (2026-12-30: headphones by the user and the log, the car left running by the log); the log says "on foot: ..".
- Through the game's radio ("Making it heard") distance, muffling and volume are the game's: our own level and the slider below are only for Windows' output.
- The script asks for the next 0.8 s, four times a second. So the book also stops when the game stops ticking or the script is gone.
- **The game's volume sliders**, read from the running game: whole numbers 0 to 10 in the settings object. `*(0x14AAD3CE0)` +8 is a pointer to it, its
  vtable +0x48 gives the settings (0x145073A10: object + 0x848). **+0x40 is Music, +0x44 is Media** (the user moved both, 2026-12-30). The others
  from +0x34 to +0x48 aren't named yet. `plugin/src/game/volume.hpp` reads them, and never writes.
- **The car radio follows Media** (heard by the user on a stock station, 2026-12-30), and so does the book. `volume` in our ini can pick Music.
- Looked for in Ghidra without luck: the code that applies them. 0x141E777E0 also reads a +0x40 of a settings object, but for the screen's gamma.
- Slider to level: squared (5 is a quarter, -12 dB). The game's own curve isn't known.
