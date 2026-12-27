// Beat detection, cube charts and cutting. Plain C++, so that Tests/rhythm.cpp
// can check it without Unreal.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace jigga
{
constexpr double CubeSize = 0.30;
constexpr double HitZ = -0.85;
constexpr double Speed = 4;
constexpr double Lead = 2;
constexpr double Window = 0.16;

// How suddenly the music, its kicks and its snares get louder in each frame.
constexpr int SoundRate = 200;
struct Sounds { std::vector<float> Flux, Kick, Snare; };

struct Tempo
{
	double Bpm = 120, Offset = 0, Swing = 0.5;
	std::vector<double> Beats;
	Sounds Heard; // Empty without a clear pulse to follow
};

struct Options;
// The beats that blocks may use: neither rushed nor far apart.
std::vector<double> PlayableBeats(const Options& Setup);

// Channels point at Count samples each, in the range -1 to 1.
Tempo AnalyzeTempo(const std::vector<const float*>& Channels, size_t Count, double SampleRate);

enum class Difficulty { Easy, Normal, Hard };
enum Hand { Left = 0, Right = 1 };

struct Options
{
	double Duration = 60;
	Tempo Beat;
	int Sabers = 2;
	Hand Solo = Right;
	Difficulty Level = Difficulty::Normal;
};

// Metres relative to the player's eyes: x right, y up, z towards the player.
struct Vec { double X = 0, Y = 0, Z = 0; };
struct Note { int Id; double Time; Hand Side; Vec Position; };
struct Blade { Hand Side; Vec Base, Tip; };

std::vector<Note> MakeChart(const Options& Setup);

struct Event
{
	bool bHit;
	jigga::Note Note;
	Hand BladeSide = Left;
	int Points = 0;
	const char* Rating = "miss";
	double Delta = 0;
};

class Game
{
public:
	explicit Game(const Options& Setup);
	std::vector<Event> Update(double Time, const std::vector<Blade>& Blades);
	void ClearBlades() { bHasPrevious[0] = bHasPrevious[1] = false; }
	int Accuracy() const { return Hits + Misses ? int(100.0 * Hits / (Hits + Misses) + 0.5) : 0; }
	int Multiplier() const { return Combo / 8 >= 3 ? 4 : 1 + Combo / 8; }

	std::vector<Note> Notes, Visible;
	int Score = 0, Combo = 0, MaxCombo = 0, Hits = 0, Misses = 0, Perfect = 0, Great = 0, Good = 0;
	bool bFinished = false;

private:
	double Duration;
	int SoloHand;
	size_t Next = 0;
	double Last = -1e300;
	Blade Previous[2];
	bool bHasPrevious[2] = {};
};
}
