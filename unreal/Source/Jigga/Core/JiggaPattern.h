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
	double Hold = 0; // Seconds of trail
	bool bCall = false, bEcho = false;
	int Row = 0, Slot = 0, Lean = 0;
	bool bDown = false;
};

// Grid holds the playable beats. Steps begin on its fifth.
std::vector<Step> SongPattern(const Options& Setup, const std::vector<double>& Grid);

// Four beats each. Energy 1 is the average of the song.
struct Bar { double Time, End, Energy; };
std::vector<Bar> SongBars(const Options& Setup, const std::vector<double>& Grid);
// How the song's energy rises and falls, from -1 at its calmest to 1.
struct Pacing { std::vector<std::pair<double, double>> Points; double At(double Time) const; };
Pacing SongPacing(const Options& Setup, const std::vector<double>& Grid);
// Setup's choruses, from when the music arrives, which can be a little before the singer.
std::vector<std::pair<double, double>> SongChoruses(const Options& Setup, const std::vector<double>& Grid);
std::vector<Drop> FindDrops(const Options& Setup, const std::vector<double>& Grid);
// When the song's biggest part begins, or -1 if it hardly changes.
double FindPeak(const Options& Setup, const std::vector<double>& Grid);

// Which of every four beats, counted from the fifth, opens a bar.
int FirstBeat(const Options& Setup, const std::vector<double>& Grid);
}
