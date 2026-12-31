// Beat detection, cube charts and cutting. Plain C++, so that Tests/rhythm.cpp
// can check it without Unreal.
#pragma once

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace crossfade
{
constexpr double CubeSize = 0.36;
constexpr double HitZ = -0.85;
constexpr double SpeedRange = 0.14; // How far the music moves the blocks' speed
constexpr double Lead = 2;
constexpr double Window = 0.16;
// A block brushed against its arrow before the beat, by a hand winding up, waits this much longer for the real cut.
constexpr double Second = 0.08;
constexpr double BleepClear = 0.55; // Seconds without anything else around a censored word
constexpr double BleepEvery = 4;

// How suddenly the music, its kicks and its snares get louder in each frame.
constexpr int SoundRate = 200;
// Level is how loud it is overall. Voice is zero except where a syllable of the
// singing begins, or a note of whatever carries the tune. An average one is 1.
struct Sounds { std::vector<float> Flux, Kick, Snare, Level, Voice; };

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

// Where the music begins and ends. Talking or silence around it, as in many videos, is left out.
// Quiet introductions and endings that fade away are music. Without a clear answer it is the whole song.
struct Extent { double From, To; };
constexpr double LongestTalk = 60; // Never leave out more than this at either end
Extent FindMusic(const Tempo& Found, double Duration);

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
	std::vector<std::pair<double, double>> Choruses; // When each is sung, if the lyrics are known
	Modifiers Mods() const { return Chosen ? *Chosen : UsualFor(Level); }
};

// Metres relative to the player's eyes: x right, y up, z towards the player.
struct Vec { double X = 0, Y = 0, Z = 0; };
// Cuts are eighths of a turn, counterclockwise from right: 2 is up, 6 is down.
constexpr int AnyWay = -1;
struct Note { int Id; double Time; Hand Side; Vec Position; int Cut = AnyWay; double Speed = 4; bool bWrongWay = false;
	int Flow = AnyWay;           // Which way a good player goes, arrow or not
	double Hold = 0; Vec End;    // Seconds to follow its trail, and the block where that ends
	int EndFlow = AnyWay;        // Which way that block is cut
	double SwayX = 0, SwayY = 0; // How far its path swings to the side and up, and back
	int Bleep = 0;               // Blocks sharing a number are one censored word
	double Until = Window;       // Seconds after the beat that it can still be cut
	double WrongAt = 0;          // When a wrong swing touched it, from the beat
	double Touched = 0, Turned = 0; // The fastest a blade touched it, and how far from the arrow a wrong swing was
};
Vec Direction(int Cut);
// Blocks with a diagonal arrow stand on a corner.
inline bool IsTilted(int Cut) { return Cut >= 0 && Cut % 2; }
// Loose is how far, in metres, the headset may be wrong about where it is.
struct Blade { Hand Side; Vec Base, Tip; double Loose = 0; };

// Side is -1 to block the left half, 1 the right half or 0 for above.
struct Wall { double From, To; int Side; double Speed = 4; };
// How near its path a saber has to be to feel it at all, and to feel all of it.
constexpr double TrailReach = 0.42, TrailCore = 0.06, TrailShare = 0.3;
// Seconds that a ribbon carries on past the cutting distance, beside the player.
constexpr double TrailPast = 0.12;
// A trail counts between the swings through its two blocks.
constexpr double TrailStart = 0.25, TrailStop = 0.3;
constexpr double WallEdge = 0.06, WallBottom = -0.18, HeadSize = 0.08;
struct Bomb { int Id; double Time; Vec Position; double Speed = 4; };
constexpr double BombSize = 0.12;
// The build-up starts at From, and lands at Time.
struct Drop { double From, Time, To; };
// Where the middle of the blocks is over time, so the player moves with the song.
struct Way { std::vector<std::pair<double, double>> Points; double At(double Time) const; };
// Where a block still is from its place, as it swoops in from the side or from above.
// Once there it comes straight on, at the height where it is cut.
constexpr double Arrival = 0.5;
inline Vec Entry(const Note& N, double Eta)
{
	const double Left = std::clamp(1 - (Lead - Eta) / Arrival, 0.0, 1.0), Off = Left * Left * Left, Out = N.Side == Right ? 1 : -1;
	switch ((N.Id >= 0 ? N.Id / 2 : 0) % 3)
	{
	case 0: return { Out * 3.4 * Off, 0.9 * Off, 0 };
	case 1: return { Out * 1.2 * Off, 3.0 * Off, 0 };
	default: return { Out * 2.6 * Off, 2.2 * Off, 0 };
	}
}
struct Chart { Way Middle; std::vector<Note> Notes; std::vector<Wall> Walls; std::vector<Bomb> Bombs; std::vector<Drop> Drops; std::vector<double> Bars;
	// How loud and busy the song is over time, from 0 at its calmest to 1, and when its biggest moment begins. Below zero, it has none.
	Way Mood; double Peak = -1;
	std::vector<std::pair<double, double>> Choruses; };

Chart MakeLevel(const Options& Setup);
// How far the music at each time stands out from what is around it. A usual moment is 1.
std::vector<double> Clearness(const Sounds& Heard, const std::vector<double>& Times);
std::vector<Note> MakeChart(const Options& Setup);
// Where a trail crosses the cutting distance.
Vec Follow(const Note& N, double Time);
// How much room there is between two blocks that pass at the same distance. Below zero, they touch.
double Room(const Note& A, const Note& B);
double FromRibbon(const Note& N, const Blade& B, double Time);
// Where the head of a player who avoids every wall would be.
Vec DodgeWell(const std::vector<Wall>& Walls, double Time);
// Where a player who cuts every block well would hold this saber.
Blade PlayWell(const std::vector<Note>& Notes, Hand Side, double Time);

struct Event
{
	enum EKind { Block, Trail, Bomb, Wall, Bleep } Kind = Block;
	bool bHit = false;
	crossfade::Note Note{}; // A bomb has only its position here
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
	struct Swipe { double Time; Hand Side; double Delta; };
	std::vector<Swipe> Cuts;
	// How late the last couple of dozen cuts were, in seconds. Early is negative.
	double AverageDelta() const;
	bool bForgiving = false; // Misses cost nothing while the player is adjusting the song
	void ClearBlades() { for (int H = 0; H < 2; H++) { bHasPrevious[H] = false; Swings[H].clear(); } }
	int AverageCut() const { return Hits ? int(double(Quality) / Hits + 0.5) : 0; }
	int Accuracy() const { return Hits + Misses ? int(100.0 * Hits / (Hits + Misses) + 0.5) : 0; }
	int Multiplier() const { return Combo / 8 >= 3 ? 4 : 1 + Combo / 8; }
	/** How many times a combo has changed the world: once for every 50 in a row, for as long as it lasts.
	 *  Each change is larger than the one before, up to the last of the Stages. */
	static constexpr int StageLength = 50, Stages = 5;
	static int StageOf(int Combo) { return Combo > 0 ? Combo / StageLength : 0; }

	struct Trail { crossfade::Note Note; double Held = 0, Paid = 0, Grip = 0, Off = 0, Seen = 0; bool bOn = false; }; // Grip fades from 1 to 0 across its reach

	std::vector<Note> Notes, Visible;
	std::vector<Trail> Trails; // Being followed now
	std::vector<Wall> Walls;
	std::vector<Bomb> Bombs;   // Still to come or on the way
	std::vector<Drop> Drops;
	Way Middle;
	std::vector<double> Bars;  // When each one begins
	Way Mood;                  // How big the world should feel, from 0 to 1
	double Peak = -1;
	std::vector<std::pair<double, double>> Choruses;
	double Late = 0;           // Seconds after the beat, summed over all hits
	double Energy = 0.6;
	int BleepsHit = 0, BleepsLost = 0;
	int BombsHit = 0, WallsHit = 0, TrailsHeld = 0, TrailsLost = 0;
	bool bFailed = false, bInWall = false;
	int Score = 0, Combo = 0, MaxCombo = 0, Hits = 0, Misses = 0, Perfect = 0, Great = 0, Good = 0;
	bool bFinished = false;

private:
	struct Moment { double Time; Vec Along; Blade Held; };
	double SwingBefore(const Blade& Now) const;

	void Spend(double Amount);
	// How many blocks of each censored word are left to cut. Below zero, it was missed.
	std::vector<int> BleepsLeft;
	int Slipping = 0; // Misses lately. Each hit takes one back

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
	int Behind[2] = {}; // Blocks in a row that each hand swung at the wrong way
};
}
