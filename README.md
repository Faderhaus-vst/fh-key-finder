# FH Key Finder

Finds the key of a song, by Faderhaus. VST3 for Windows, built with JUCE.

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/Z6C22C3YPM)

Put it on a track or the master, press play: it listens along and tells you the key. Or drop an audio file on
the window. The audio passes through untouched (bit-exact, zero latency).

The main view shows just what you need: a big **Listen** button, the key in large type with a small confidence
meter, Camelot / Open Key / relative key, a keyboard with the scale and **Sync key**. Everything else sits under
**Details** (closed by default).

## Features

- **Listen** to what goes through the plugin, optionally only while the host transport is playing
  (**Follow transport**), and analyse the last **30 s / 1 / 2 / 5 / 10 minutes** of the recording
- **Audio files:** drag a WAV, AIFF, FLAC, OGG or MP3 file onto the window or use **Load file**
- **Key** shown large with **confidence**, the **relative key**, and the next **candidates** with percentages
- **Camelot** (8A) and **Open Key** (1m) notation for DJs
- **Tuning:** deviation from A4 = 440 Hz in cents, and the reference pitch (e.g. A4 = 443.0 Hz)
- **Tempo** estimate in BPM
- **Circle of fifths** with the energy of all 12 pitch classes, the notes of the key highlighted
- **Keyboard** with the scale and the tonic, scale as text
- **Key changes** over time (modulations) as a timeline
- **Copy** key / scale to the clipboard
- **Sync key:** send the key and scale to other Faderhaus plugins in the same session (FH Key Link, e.g. FH Tune
  can follow it); **Auto sync** sends every new key once it has been stable for a few seconds
- Light and dark mode, English and German

## How it works

The input is down-sampled to ~11–12 kHz and analysed with an 8192-point FFT. Spectral peaks between 50 Hz and
2.1 kHz are interpolated and collected in a fine pitch histogram (5 cents per bin). The tuning is the peak of
that histogram folded onto one semitone. The tuning-corrected chroma is correlated with 24 key profiles
(the average of the Krumhansl-Kessler and Temperley profiles, expanded by the harmonics each note produces).
Key changes come from 14-second windows smoothed with a Viterbi pass; the tempo from the autocorrelation of an
onset envelope.

Only features are stored, not audio: ten minutes of listening take a few megabytes.

## Build

```powershell
git submodule update --init
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release
```
