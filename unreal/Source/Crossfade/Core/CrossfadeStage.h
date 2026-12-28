// Walls, bombs and slower playback. Plain C++, like CrossfadeCore.
#pragma once

#include "CrossfadeCore.h"

#include <cstdint>

namespace crossfade
{
// Keeps blocks from touching, and the arrow of each in sight behind the ones before it.
void Arrange(const Options& Setup, Chart& Out);

// Adds walls and bombs to a chart, and moves blocks out of the walls.
void AddStage(const Options& Setup, const std::vector<double>& Grid, Chart& Out);

// Metres between a blade and a point.
double Distance(const Blade& B, const Vec& P);

// Makes interleaved stereo last Factor times as long at the same pitch.
std::vector<int16_t> Stretch(const std::vector<int16_t>& In, double Factor);
}
