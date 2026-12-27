// Turns the sounds of a song into steps to cut. Plain C++, like JiggaCore.
#pragma once

#include "JiggaCore.h"

namespace jigga
{
struct Step
{
	double Time = 0;
	int Side = 0;   // 0 left, 1 right
	int Lane = 0;   // -1, 0 or 1
	double Width = 0, Height = 0;
	int Cut = AnyWay;
};

// Grid holds the playable beats. Steps begin on its fifth.
std::vector<Step> SongPattern(const Options& Setup, const std::vector<double>& Grid);

// Which of every four beats, counted from the fifth, opens a bar.
int FirstBeat(const Options& Setup, const std::vector<double>& Grid);
}
