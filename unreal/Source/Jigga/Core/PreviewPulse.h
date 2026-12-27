#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace jigga
{
// Keep the current beat interval intact while the next analysis window takes over.
inline void JoinPreview(std::vector<double>& Beats, std::vector<double> Grid, double Time)
{
	auto Join = std::upper_bound(Beats.begin(), Beats.end(), Time);
	if (Join != Beats.end()) ++Join; // Keep both ends of the current interval.
	if (Join != Beats.end() && Join != Beats.begin())
	{
		const double Cut = (*Join + *(Join-1)) * .5;
		Grid.erase(Grid.begin(), std::lower_bound(Grid.begin(), Grid.end(), Cut));
		auto First = std::upper_bound(Beats.begin(), Join, Time);
		if (First != Beats.begin()) --First;
		// Preserve the phase of the full three-nod sequence across windows.
		First -= (First - Beats.begin()) % 6;
		Grid.insert(Grid.begin(), First, Join);
	}
	Beats.swap(Grid);
}

inline float PreviewFrame(const std::vector<double>& Beats, double Time)
{
	auto Next = std::upper_bound(Beats.begin(), Beats.end(), Time);
	if (Next == Beats.begin() || Next == Beats.end()) return 0;
	const double Phase = (Time - *(Next-1)) / (*Next - *(Next-1));
	// Three forward reaches and three recoveries in the 40-frame reference.
	constexpr int Keys[] = {6, 14, 19, 27, 34, 41, 46};
	const auto I = (Next - Beats.begin() - 1) % 6;
	return float(std::fmod(Keys[I] + (Keys[I+1] - Keys[I]) * Phase, 40.));
}

struct HeadPose { float X, Y, Tilt; };

inline HeadPose PortraitPose(float Frame)
{
	// Measured displacements in the 196 x 144 reference crop, relative to frame 0.
	struct Sample { int Lx, Ly, Rx, Ry, EarX, EarY, MouthX, MouthY; };
	static constexpr Sample Track[40] = {
		{0,0,0,0,0,0,0,0}, {-2,-1,-2,-1,-3,0,-2,-1}, {0,0,0,0,0,0,0,0}, {3,2,3,2,3,1,3,2},
		{7,4,7,4,7,4,7,4}, {9,5,9,5,10,5,9,5}, {11,5,11,6,11,6,10,5}, {10,5,10,5,11,6,10,5},
		{9,5,9,4,9,6,9,4}, {6,4,6,3,7,5,7,4}, {3,3,3,3,3,5,4,3}, {0,3,0,2,0,4,1,2},
		{-2,2,-2,1,-3,3,-1,1}, {-2,1,-2,1,-3,2,-2,1}, {-2,0,-2,1,-2,0,-2,0}, {0,1,0,1,0,0,0,1},
		{3,2,3,4,3,1,2,3}, {5,4,6,6,6,3,4,5}, {8,5,8,6,9,4,7,5}, {9,5,9,6,10,4,8,5},
		{9,4,9,5,10,4,8,4}, {8,3,8,4,9,3,8,4}, {6,4,7,4,7,4,6,4}, {4,4,4,4,5,4,4,4},
		{1,3,1,3,2,3,1,3}, {-1,1,0,2,0,2,-1,1}, {-1,0,-1,0,-1,0,-2,0}, {-1,-1,-1,0,0,-2,-2,-1},
		{1,-1,1,1,2,-2,0,0}, {4,1,5,3,6,-1,3,2}, {8,4,9,6,10,2,7,5}, {12,6,13,8,15,4,11,7},
		{15,6,16,8,18,4,14,7}, {17,5,18,6,19,4,16,6}, {18,4,19,5,20,3,17,4}, {17,3,18,4,19,4,17,4},
		{16,3,16,4,17,4,15,3}, {13,2,14,3,15,3,13,2}, {11,0,11,1,12,1,10,0}, {10,-1,10,1,10,-1,9,-1},
	};
	auto Pose = [](const Sample& S) -> HeadPose {
		return {(S.Lx + S.Rx + S.EarX + S.MouthX) * .25f,
			(S.Ly + S.Ry + S.EarY + S.MouthY) * .25f,
			(S.Ry - S.EarY) / 107.f};
	};
	const int I = int(Frame);
	const auto A = Pose(Track[I % 40]), B = Pose(Track[(I + 1) % 40]);
	const float T = Frame - I;
	return {A.X + (B.X-A.X)*T, A.Y + (B.Y-A.Y)*T, A.Tilt + (B.Tilt-A.Tilt)*T};
}
}
