// Beat detection, cube charts and cutting. Plain C++, so that Tests/rhythm.cpp
// can check it without Unreal.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace jigga
{
constexpr double CubeSize = 0.30;
constexpr double HitZ = -0.85;
constexpr double Lead = 2;
constexpr double Window = 0.16;
constexpr double BleepClear = 0.55; // Seconds without anything else around a censored word
constexpr double BleepEvery = 4;

// How suddenly the music, its kicks and its snares get louder in each frame.
constexpr int SoundRate = 200;
// Level is how loud it is overall.
struct Sounds { std::vector<float> Flux, Kick, Snare, Level; };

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

// The beat a player tapped, lined up with the nearest sounds in the song.
struct Tapped { enum EResult { Unclear, Same, Moved, Retimed } Result = Unclear; Tempo Beat; };
constexpr int TapsWanted = 16;
Tapped TapBeats(const Tempo& Found, const std::vector<double>& Taps, double Duration);

enum class Difficulty { Easy, Normal, Hard };
enum Hand { Left = 0, Right = 1 };

// What the player can switch, whatever the difficulty.
struct Modifiers
{
	bool bArrows = true;    // Blocks show which way to cut
	bool bStrict = true;    // A cut against the arrow doesn't count
	bool bSwings = true;    // Points for the swing and the centre, not only timing
	bool bQuick = true;     // Sixteenth notes
	bool bDoubles = true;   // Both sabers at once
	int Pace = 1;           // Block speed: 0 slow, 1 medium, 2 fast
	bool bWalls = true;     // Lean and duck
	bool bBombs = false;    // Leave these alone
	bool bEnergy = true;    // The song ends if it runs out
	bool bTrails = true;    // Follow long sounds after cutting their block
	bool bDrop = true;      // Thin out the build-up, then use both sabers
	bool bMemory = false;   // Repeat a phrase without seeing its blocks
	bool bBleeps = true;    // Slash a censored word with every saber
};
Modifiers UsualFor(Difficulty Level);

// How one song is adjusted by ear. The player sets these while it plays.
struct Tuning
{
	double Shift = 0;     // Seconds that everything comes later
	double Amount = 1;    // How many blocks, against the usual
	double Offbeats = 0;  // Where they fall within a beat, or 0 to follow the song
	bool bHalf = false;   // Count every second beat
	bool bSteady = false; // Keep to the beat, even without a sound there
	bool operator==(const Tuning&) const = default;
};

struct Options
{
	double Duration = 60;
	Tempo Beat;
	int Sabers = 2;
	Hand Solo = Right;
	Difficulty Level = Difficulty::Normal;
	std::optional<Modifiers> Chosen; // Otherwise the usual ones
	double Slow = 1;    // How many times longer everything takes
	double StartAt = 0; // In slowed time. Leave out what comes before
	Tuning Tune;
	std::vector<double> Swears; // When words that will be hidden begin
	Modifiers Mods() const { return Chosen ? *Chosen : UsualFor(Level); }
};

// Metres relative to the player's eyes: x right, y up, z towards the player.
struct Vec { double X = 0, Y = 0, Z = 0; };
// Cuts are eighths of a turn, counterclockwise from right: 2 is up, 6 is down.
constexpr int AnyWay = -1;
struct Note { int Id; double Time; Hand Side; Vec Position; int Cut = AnyWay; double Speed = 4; bool bWrongWay = false;
	int Flow = AnyWay;           // Which way a good player goes, arrow or not
	double Hold = 0; Vec End;    // Seconds to follow its trail, and where that ends
	bool bCall = false, bEcho = false; // A phrase to remember, and its hidden repeat
	int Bleep = 0;               // Blocks sharing a number are one censored word
};
Vec Direction(int Cut);
struct Blade { Hand Side; Vec Base, Tip; };

// Side is -1 to block the left half, 1 the right half or 0 for above.
struct Wall { double From, To; int Side; };
constexpr double WallEdge = 0.06, WallBottom = -0.18, HeadSize = 0.08;
struct Bomb { int Id; double Time; Vec Position; double Speed = 4; };
constexpr double BombSize = 0.12;
// The build-up starts at From, and lands at Time.
struct Drop { double From, Time, To; };
struct Chart { std::vector<Note> Notes; std::vector<Wall> Walls; std::vector<Bomb> Bombs; std::vector<Drop> Drops; };

Chart MakeLevel(const Options& Setup);
// How far the music at each time stands out from what is around it. A usual moment is 1.
std::vector<double> Clearness(const Sounds& Heard, const std::vector<double>& Times);
std::vector<Note> MakeChart(const Options& Setup);
// Where a trail crosses the cutting distance.
Vec Follow(const Note& N, double Time);
// Where the head of a player who avoids every wall would be.
Vec DodgeWell(const std::vector<Wall>& Walls, double Time);
// Where a player who cuts every block well would hold this saber.
Blade PlayWell(const std::vector<Note>& Notes, Hand Side, double Time);

struct Event
{
	enum EKind { Block, Trail, Bomb, Wall, Bleep } Kind = Block;
	bool bHit = false;
	jigga::Note Note{}; // A bomb has only its position here
	Hand BladeSide = Left;
	int Points = 0; // With the multiplier
	int Quality = 0; // Up to 40 for timing, 40 for the swing and 20 for the centre
	const char* Rating = "miss";
	double Delta = 0;
};

class Game
{
public:
	explicit Game(const Options& Setup);
	std::vector<Event> Update(double Time, const std::vector<Blade>& Blades, const Vec* Head = nullptr);
	// Use other blocks from here on, keeping the score and what is about to arrive.
	void Retune(Chart Made, double From);
	struct Slash { double Time; Hand Side; double Delta; };
	std::vector<Slash> Cuts;
	// How late the last couple of dozen cuts were, in seconds. Early is negative.
	double AverageDelta() const;
	bool bForgiving = false; // Misses cost nothing while the player is adjusting the song
	void ClearBlades() { for (int H = 0; H < 2; H++) { bHasPrevious[H] = false; Swings[H].clear(); } }
	int AverageCut() const { return Hits ? int(double(Quality) / Hits + 0.5) : 0; }
	int Accuracy() const { return Hits + Misses ? int(100.0 * Hits / (Hits + Misses) + 0.5) : 0; }
	int Multiplier() const { return Combo / 8 >= 3 ? 4 : 1 + Combo / 8; }

	struct Trail { jigga::Note Note; double Held = 0, Paid = 0; bool bOn = false; };

	std::vector<Note> Notes, Visible;
	std::vector<Trail> Trails; // Being followed now
	std::vector<Wall> Walls;
	std::vector<Bomb> Bombs;   // Still to come or on the way
	std::vector<Drop> Drops;
	double Energy = 0.6;
	int BleepsHit = 0, BleepsLost = 0;
	int BombsHit = 0, WallsHit = 0, TrailsHeld = 0, TrailsLost = 0;
	bool bFailed = false, bInWall = false;
	int Score = 0, Combo = 0, MaxCombo = 0, Hits = 0, Misses = 0, Perfect = 0, Great = 0, Good = 0;
	bool bFinished = false;

private:
	struct Moment { double Time; Vec Along; };
	double SwingBefore(const Blade& Now) const;

	void Spend(double Amount);
	// How many blocks of each censored word are left to cut. Below zero, it was missed.
	std::vector<int> BleepsLeft;

	double Duration;
	Modifiers Mods;
	Difficulty Level;
	int LastWall = -1;
	long long Quality = 0;
	std::vector<Moment> Swings[2];
	size_t Next = 0;
	double Last = -1e300;
	Blade Previous[2];
	bool bHasPrevious[2] = {};
};
}
