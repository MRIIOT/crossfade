# How blocks follow the song

Every song used to get the same blocks. The native Quest game now builds them from each song's own sounds.

Test the native code on a PC, and compare the songs in a folder (needs Visual Studio's C++ tools and ffmpeg):

```powershell
pwsh tools/test-rhythm.ps1 -Songs "$HOME/Music" -Level Normal
```

## What was wrong

A fixed list of two-bar patterns and positions repeated in the same order in every chart. Beat detection supplied the tempo, beat times and swing, but nothing about which drums played or how busy the song was.

## How it works now

`unreal/Source/Crossfade/Core/CrossfadePattern.cpp`:

1. Measures the overall attack, kick and snare at every eighth note on Easy, and every sixteenth on Normal and Hard.
2. Estimates the first beat of the bar from the kicks and snares, and splits the song into two-bar rows from there.
3. Groups rows that sound alike at a similar level. They share one rhythm, with the sabers swapped on each repeat.
4. Puts blocks on the strongest steps in each row. Busy rows get more, quiet rows fewer. Silence gets none.
5. Uses a step between beats only if the song has a sound there. A block moves up to 25 ms to sit on its sound, and an offbeat may move to about two thirds of the beat when that is where the sound is.
6. Puts kicks low, snares high and other sounds in between. The biggest accents use both sabers where there is room.
7. Gives each block a cut. A saber swings back the way it came, so down follows up. Kicks go straight, snares lean inward and other sounds vary with their place in the bar. In quick runs the angle turns at most 45 degrees at a time. After a rest, a kick starts downward and a snare upward.

Limits on spacing, on cuts by one saber and on the balance between sabers keep it playable. Pulse training, and audio without a pulse, still use the fixed patterns.

## Blocks without a sound

Blocks used to fill straight half beats whether or not anything was played there. US VS THEM has almost nothing on its half beats, so many of its blocks felt off although the tempo was right. These are the shares of blocks that don't clearly stand out from the music around them, on Hard with arrows, swing scoring, fast notes, energy and trails off:

| | Before | Now | Blocks before | Now |
|---|---|---|---|---|
| US VS THEM | 37% | 8% | 797 | 533 |
| INTROVERSION 2.0 | 14% | 5% | 302 | 256 |
| Whatever Floats Your Boat | 13% | 9% | 676 | 601 |

Songs with little percussion, such as "can't breathe" (42%), still have blocks on beats without a clear sound.

## Measurements

These were taken before that change.

These measurements used six local songs and two sabers.

| | Easy | Normal | Hard |
|---|---|---|---|
| Same block, saber or rest at the same step, between two songs | 38% | 60% | 47% |
| Blocks on the song's strongest sounds | 82% | 81% | 83% |
| Expected from random placement | 58% | 39% | 55% |
| Link between block density and how busy the music is (1 is perfect) | 0.95 | 0.93 | 0.92 |

Normal and Hard count sixteenth steps, and many of those are rests in every song.

### The first version

These older levels were easier: their Hard is now Easy. Before is the fixed patterns.

| | Easy, before → now | Normal | Hard |
|---|---|---|---|
| Same block, saber or rest at the same step, between two songs | 100% → 68% | 100% → 47% | 100% → 38% |
| Same positions as well | 100% → 64% | 100% → 40% | 100% → 24% |
| Blocks on the song's strongest sounds | 28% → 61% | 49% → 73% | 56% → 82% |
| Expected from random placement | 22% → 23% | 37% → 41% | 48% → 58% |
| Strongest sounds with no block | 72% → 39% | 51% → 27% | 44% → 18% |
| Link between block density and how busy the music is (1 is perfect) | 0.02 → 0.82 | 0.13 → 0.92 | 0.00 → 0.95 |

The targets for Normal were at least 70% on strong sounds, under 65% agreement and a clear link to energy.

- Agreement on Easy stays high because most steps are rests in every song.
- Results vary by song. On Normal, two of the test songs had 52% and 89% of their blocks on the strongest sounds.
- "Strongest" means the loudest attacks across all frequencies. Block choice also weighs kicks and snares, so it differs from this measure on purpose.
- The first beat of the bar is an estimate. Syncopated songs can start on another beat.
