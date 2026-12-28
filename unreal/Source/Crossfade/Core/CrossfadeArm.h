#pragma once

#include "CrossfadeCore.h"
#include <algorithm>
#include <cmath>

namespace crossfade
{
// Where a hand is while the headset's cameras can't see its controller. The
// controller always knows how it is turned, but its place is only guessed, and the
// guess drifts or stands still. A forearm turns about its elbow, so while the hand is
// in view this learns where the elbow is, and out of view it swings the hand around it.
class Arm
{
public:
	double Unseen = 0;  // Seconds since the cameras last saw it
	double Loose = 0;   // Metres it may be wrong by
	double Guess = 0;   // From 0, where the headset says, to 1, where the elbow says
	double Jump = 0;    // How far it moved on coming back, in the last call

	void Forget() { *this = Arm(); }

	// Along is the way the controller points, and has a length of one.
	Vec Find(const Vec& Eye, const Vec& Hand, const Vec& Along, bool bSeen, double Dt)
	{
		Dt = std::clamp(Dt, 1e-4, 0.1);
		const Vec Said = Sub(Hand, Eye), Elbow = Sub(Said, Scale(Along, Forearm));
		Jump = 0;
		if (!bReady) { Joint = Elbow; Before = Said; Pointed = Along; bReady = true; }
		const double Turned = Size(Sub(Along, Pointed)) * Forearm / Dt, Moved = Size(Sub(Said, Before)) / Dt;
		if (bSeen)
		{
			// Back in view, its real place can be far from the guess. Glide there.
			if (Unseen > 0 && (Jump = Size(Sub(Said, Before))) > 0.05) Fix = Add(Fix, Scale(Sub(Before, Said), 1 - Guess));
			Unseen = Stuck = 0;
			const double K = 1 - std::exp(-Dt / 0.12);
			Joint = Add(Joint, Scale(Sub(Elbow, Joint), K));
			Loose *= std::exp(-Dt / 0.12);
		}
		else
		{
			Unseen += Dt;
			// Turning without moving means that the headset has stopped guessing.
			if (Turned > 0.5) Stuck = std::clamp(Stuck + (Moved < 0.3 * Turned ? Dt : -Dt), 0.0, 0.05);
			if (Size(Said) > 1.1) Stuck = 0.05;
			Loose = std::min(0.14, 0.04 + 0.3 * Unseen);
		}
		Guess = std::clamp(Guess + (Stuck >= 0.025 ? Dt : -Dt) / 0.05, 0.0, 1.0);
		Fix = Scale(Fix, std::exp(-Dt / 0.05));
		Before = Said;
		Pointed = Along;
		return Add(Eye, Add(Fix, Add(Scale(Said, 1 - Guess), Scale(Add(Joint, Scale(Along, Forearm)), Guess))));
	}

private:
	static constexpr double Forearm = 0.32;
	Vec Joint{}, Before{}, Pointed{}, Fix{};
	double Stuck = 0;
	bool bReady = false;

	static Vec Add(const Vec& A, const Vec& B) { return { A.X + B.X, A.Y + B.Y, A.Z + B.Z }; }
	static Vec Sub(const Vec& A, const Vec& B) { return { A.X - B.X, A.Y - B.Y, A.Z - B.Z }; }
	static Vec Scale(const Vec& A, double K) { return { A.X * K, A.Y * K, A.Z * K }; }
	static double Size(const Vec& A) { return std::sqrt(A.X * A.X + A.Y * A.Y + A.Z * A.Z); }
};
}
