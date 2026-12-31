# Audio formats and speed

2026-12-30. Read from Windows' settings on one Windows 11 PC and the libraries' pages, then built and measured (`tests/player_test.cpp`). Plays in game since 2026-12-30.

## Formats

| File | Windows' Media Foundation opens it by name |
| --- | --- |
| mp3, m4a, mp4, aac, flac, wav, wma | Yes |
| **m4b** | **No handler.** It's the same MP4 inside: open it as a byte stream and give the type `audio/mp4`, which has one |
| ogg, opus | No handler. Later, with a decoder of our own |
| aax, aa (Audible) | Protected. Not supported, and we don't remove protection: say so in the list instead of failing silently |

- Windows N editions need the Media Feature Pack.
- **MP3: our own index of every frame**, made when a book opens, and Windows' MP3 decoder fed frame by frame. No guessing, whatever the bit rate.
  On six real books of 2 to 26 hours the place matches ffmpeg decoding from the start to the sample (books with an encoder table: 25 ms of
  padding apart, which ffmpeg cuts off). Opening and seeking took 0.1 to 0.6 s, up to 1.5 GB, with the file already in Windows' cache; a cold
  or slow disk hasn't been measured. Media Foundation's own MP3 seeking wasn't tried.
- m4b opened as `audio/mp4` works: length, places and chapters are right in the made-up one. No real m4b has been tried.
- Chapters: MP4 has them as a chapter track or a `chpl` box, MP3 as ID3v2 `CHAP` frames. Media Foundation doesn't hand them over: we read them.
- A book can be one file or a folder with a file a chapter. Sort names by number (2 before 10).

## Speed

- 0 to 3.0 in steps of 0.1: 31 settings. Store tenths as a whole number (0 to 30), never a float.
- **0 is a pause**, not a stretch: no library can play at 0. Remember the speed before it, so resuming goes back to it.
- The voice keeps its pitch: that takes a time stretcher, not faster samples.
- **Ours (`core/stretch.hpp`, WSOLA)**: 25 to 60 ms of the recording as it is, joined by 8 ms crossfades where the sound best goes on. By
  measurement the place is within 0.1 s at all 30 speeds and the pitch stays; under 1% of a core. "Good enough" (user, 2026-12-30).
- The first version (40 ms pieces, half over half) was "fine?", and a phone app "way better" at 1.5x (user, 2026-12-30). It blended nearly all the
  time. At 1.5x 42% of what came out was the recording itself, now 79%; at 2.5x 14%, now 56%. Cutting out single vibrations of the voice
  (PICOLA) was tried too: no better at 1.5x, worse from 2x up. How cleanly voiced sound repeats is no use as a measure: smearing raises it.
- If it isn't good enough: **Sonic** (Apache-2.0, small C, made for speech) and **Signalsmith Stretch** (MIT, C++ headers). Neither has been tried.
  Below about 0.5 expect artefacts from any of them.
- 1.0 goes past the stretcher untouched.
- The place in the book counts **source** time: what has been heard, not what was decoded ahead, or every resume skips a bit.
