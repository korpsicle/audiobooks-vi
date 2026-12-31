# Audiobooks VI

A radio station for GTA VI that plays your own audiobooks.

It sits on the radio wheel beside the game's own stations and plays through the game's radio: out of the car's speakers, or your headphones on foot.
Switch the radio off or get out and the book waits. Every book remembers its place, also after you quit the game.

- **Speed from 0 to 3.0x** in steps of 0.1, with the voice at its own pitch. 0 is a pause. One speed for all books.
- **On the wheel:** the chapter, the book and its cover.
- **A book list** by author that stays open and slows time while you choose.
- **Quiet books are made as loud** as the radio's music.
- **Nothing in your saves:** the mod keeps places in a file of its own. Your audiobook files are only read, never changed.

## What you need

- GTA VI, game build **1.0.2.1**. On another build the station stays off.
- [VISE](https://github.com/letilav0/VISE). Made and tested with 1.2.1, on Darner Native.
- Audiobooks as mp3, m4b, m4a, mp4, aac, flac, wav or wma, without copy protection. Audible's aax and aa files don't play.
  Windows N editions also need Microsoft's Media Feature Pack.

## Install

1. Copy the zip's `plugins` and `scripts` folders into the folder that holds VISE's `vise.log` (on Darner Native, `native`).
2. Start the game once. The mod makes the folder `plugins\audiobooks-vi`, with your settings in `audiobooks-vi.ini`.
3. Put your books in `plugins\audiobooks-vi\books`, or set `books` in that file to the folder you keep them in. Then restart the game.
4. Get in a vehicle and pick **Audiobooks VI**, the last station on the wheel. It's added about 5 seconds after you're in the world.

A book can be one file, or a folder with a file for each part. Folders in folders are fine.

## Buttons

Hold the radio wheel open on Audiobooks VI:

| Controller | Keyboard | |
| --- | --- | --- |
| D-pad up / down | Arrow up / down | Faster / slower |
| X / B | , / . | 30 seconds back / on. Held: a chapter, or 5 minutes in a book without chapters |
| Y | / | The book list |

In the list: D-pad to move, LB and RB for a page, A to open or play, B to go back. On a keyboard: the arrows, Q and E, Enter and Backspace.
The keyboard hasn't been tested in game yet.

On a PlayStation controller X, B, Y and A are Square, Circle, Triangle and Cross, and LB and RB are L1 and R1.

A car left running plays on, and stops when you're about 30 m away.

## Settings

In `plugins\audiobooks-vi\audiobooks-vi.ini`, read when the game starts:

- `books`: the folder with your audiobooks. A full path, or one inside `plugins\audiobooks-vi`.
- `boost`: louder or quieter than the radio's music, in dB, from -12 to 12.
- `buttons`: the buttons the hints show, `auto`, `xbox` or `playstation`. `auto` goes by the controller VISE sees. Some setups don't say which one it is: set it yourself there. A file from 0.1.0 doesn't have this line yet: add `buttons = playstation`.
- `volume`: `media`, `music` or `none`. Only for when the game's radio can't take the book and it plays through Windows: the slider it follows.

## Remove it

Delete `plugins\audiobooks-vi.asi` and `scripts\audiobooks.luau`. The folder `plugins\audiobooks-vi` holds your places and settings, and the `books`
folder if you used it: **take your audiobooks out before you delete that one.**

Not tested yet: loading a save that has a car tuned to this station after the mod is removed. Changing the car's station before your last save avoids it.

## If something's wrong

Look for lines with `audiobooks` in `vise.log`. They say how many books were found, and why one can't be played.
Not tested together with other mods that add radio stations.

## Building

Needs Visual Studio's C++ build tools and a VISE checkout beside this one (`../VISE`, the commit in `plugin/toolchain.txt`).

```bat
plugin\build.cmd
```

`tools/package.ps1` then makes the zip. How it works inside: [docs/research](docs/research/README.md).

## Credits

- [VISE](https://github.com/letilav0/VISE) by letilav0 (MIT): the script engine and SDK this runs on.
- PlayStation buttons in the hints: [Dr-Doombledore](https://github.com/Dr-Doombledore), pull request [#1](https://github.com/korpsicle/audiobooks-vi/pull/1).

MIT licence, see [LICENSE](LICENSE). It covers this mod's code only, not GTA VI or anything from it.
