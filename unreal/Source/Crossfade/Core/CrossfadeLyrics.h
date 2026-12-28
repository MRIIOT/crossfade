#pragma once
// Fits published lyrics, which are timed for the album, to the recording being played.
#include "CrossfadeClean.h"

namespace crossfade
{
struct LyricLine { double Start = 0, End = 0; std::string Text; };

/** Lines from the common "[01:23.45] words" format, in order. A line lasts until the next one begins. */
std::vector<LyricLine> ReadLyrics(const std::string& Text);

constexpr double VoiceRate = 50;
/** How strongly the voice comes in at each moment, from the loudness of the separated voice at VoiceRate. */
std::vector<float> VoiceStarts(std::vector<float> Loudness);

struct LyricFit
{
	double Score = 0;            // For each line
	double Chance = 0;           // What a wrong fit scores
	std::vector<double> Shift;   // Seconds to add to each line
	bool bVoice = false;         // The voice was listened to as well
	/** Without the voice, enough words must have been recognized. With it, the song may be in any language. */
	bool IsSure() const { return Shift.size() >= 8 && Score >= (bVoice ? 0.28 : 0.6) && Score >= (bVoice ? 1.4 : 2) * Chance; }
	double Total() const { return Score * double(Shift.size()); }
};
/**
 * A video can start late or have an extra break, so each line may move by a different
 * amount, but they stay in order. Heard is what the speech model made out, however
 * badly. Starts may be empty.
 */
LyricFit FitLyrics(const std::vector<LyricLine>& Lines, const std::vector<Word>& Heard, const std::vector<float>& Starts, double Duration);

/**
 * The same, partway through hearing the song: only the lines sung before To are fitted. With
 * less to go on, a short song is only trusted if its lyrics hardly have to move. Longer is how
 * much the published length differs from the song's.
 */
LyricFit FitSoFar(const std::vector<LyricLine>& Lines, const std::vector<Word>& Heard, double To, double Longer, bool& bSure);

/** Where the chorus is sung each time, going by the lines that come back together. Empty if none do. */
std::vector<Span> FindChoruses(const std::vector<LyricLine>& Lines);
/** The lines of fitted lyrics, from the words TimeLyrics made. */
std::vector<LyricLine> LinesOf(const std::vector<Word>& Words);

/** Time each word of the fitted lines. The first word of a line begins with a line feed. */
std::vector<Word> TimeLyrics(const std::vector<LyricLine>& Lines, const LyricFit& Fit, const std::vector<Word>& Heard, double Duration);
}
