#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace jigga
{
// Keep the current beat interval intact while the next analysis window takes over.
inline void JoinPreview(std::vector<double>& Beats, std::vector<double> Grid, double Time)
{
	auto Join = std::upper_bound(Beats.begin(), Beats.end(), Time + .5);
	if (Join != Beats.end() && Join != Beats.begin())
	{
		const double Cut = (*Join + *(Join-1)) * .5;
		Grid.erase(Grid.begin(), std::lower_bound(Grid.begin(), Grid.end(), Cut));
		auto First = std::upper_bound(Beats.begin(), Join, Time);
		if (First != Beats.begin()) --First;
		Grid.insert(Grid.begin(), First, Join);
	}
	Beats.swap(Grid);
}

inline float PreviewPulse(const std::vector<double>& Beats, double Time)
{
	auto Next = std::upper_bound(Beats.begin(), Beats.end(), Time);
	if (Next == Beats.begin() || Next == Beats.end()) return 0;
	const double Phase = (Time - *(Next-1)) / (*Next - *(Next-1));
	// Quick drop onto the beat, then a slower return.
	const double F = Phase < .62 ? Phase / .62 : (1 - Phase) / .38;
	return float(.5 + .5 * std::cos(3.141592653589793 * F));
}
}
