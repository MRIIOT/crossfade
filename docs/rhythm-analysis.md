# Why songs feel alike

Measured on the six songs in `og_sounds`. Repeat it with ffmpeg installed:

```powershell
node tools/analyze-rhythm.mjs og_sounds normal
```

## Finding

Every song gets the same blocks. The song sets only when each step happens.

`PHRASES` in `src/game.js` holds a fixed list of two-bar patterns for each difficulty, and `PATH` a fixed list of eight positions. Every chart starts at the first of each and repeats them in order. The C++ port does the same. Beat detection supplies the tempo, beat times and swing, but nothing about which drums or notes play, or how busy the song is.

## Measurements

| | Easy | Normal | Hard |
|---|---|---|---|
| Same block, saber or rest at the same step, between any two songs | 100% | 100% | 100% |
| Same positions as well | 100% | 100% | 100% |
| Different two-bar patterns in a whole song | 3 | 6 | 8 |
| Blocks on the song's strongest sounds | 28% | 49% | 56% |
| Expected from random placement | 22% | 37% | 48% |
| Reachable with the same number of blocks per two bars | 77% | 79% | 80% |
| Strongest sounds with no block | 72% | 51% | 44% |
| Link between block density and how busy the music is (1 is perfect) | 0.02 | 0.13 | 0.00 |

- **The songs differ; the charts don't.** The songs' average grooves barely resemble each other (correlation 0.17). Putting the same number of blocks on each song's strongest sounds would make two songs agree on 58% of steps on Normal. Unrelated patterns this dense agree on about 54%.
- **Timing isn't the problem.** Blocks land on the beat, and usually on some sound. They miss the sounds that stand out.
- **Quiet and loud sections play the same.**

"Strongest" means the loudest attacks across all frequencies on the eighth-note grid, counting as many steps as there are blocks. It is a stand-in for what a listener notices. It can't separate vocals from drums. Few strong sounds fall between eighth notes (3% on Normal, 7% on Hard), so the grid itself is adequate.

## Recommendation

Build each chart from the song, and keep the fixed patterns as playability rules only.

1. Return the strength of the kick, snare and overall attack at each step from the tempo analysis. It is already computed, then discarded.
2. Choose blocks by strength, with limits on spacing and on repeats for each saber.
3. Vary the number of blocks with the energy of each section.
4. Reuse a pattern when the music repeats, so that choruses feel familiar.
5. Choose saber, height and chords from the sound. For example, put kicks low, snares high and the largest accents on both sabers.

The analysis finds beats but not the first beat of the bar. Finding it would let patterns line up with musical phrases.

Check the result with the same tool. On Normal, aim for at least 70% of blocks on strong sounds, under 65% agreement between songs, and a clear link between density and energy.
