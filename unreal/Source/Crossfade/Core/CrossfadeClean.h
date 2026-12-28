#pragma once
// Finds swear words in what a speech model heard, and hides them in a song.
#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace crossfade
{
struct Word { double Start = 0, End = 0; std::string Text; };
struct Span { double Start = 0, End = 0; };

bool IsSwear(const std::string& Text);
/** Whether any word of a line is one. */
bool HasSwear(const std::string& Line);
/**
 * The model can hear a song's own title as swearing: "rock your body" is one. Puts the title's word back where the words
 * after it, or on both sides of it, are the title's as well. Title can be a file's name. Returns whether anything changed.
 */
bool FixTitle(std::vector<Word>& Words, const std::string& Title);
/**
 * What was heard, without the swear words that fitted lyrics say were never sung. bClean is whether no published version
 * of the song has any. A version can also be censored, so when much more was heard than was printed, the model is believed.
 */
std::vector<Word> Believed(std::vector<Word> Heard, const std::vector<Word>& Published, bool bClean);
/** A word to show on screen, with swearing starred out. Slurs always are, because the model can mishear one. */
std::string Shown(const std::string& Text, bool bClean);
/** Short lines to sing along to. Each is a first word and one past its last. */
std::vector<std::pair<size_t, size_t>> LyricLines(const std::vector<Word>& Words);
/** Where to hide words, padded for late or early timings, in order and never overlapping. */
std::vector<Span> SwearSpans(const std::vector<Word>& Words, const std::vector<Word>& Published = {});
/** Each swear word on its own, almost without padding, for cutting or reversing the voice. The words around it stay as they are. */
std::vector<Span> SwearWords(const std::vector<Word>& Words, const std::vector<Word>& Published = {});
/** When each swear word is said, once each. A model misses many in fast songs, so published lyrics are used as well. */
std::vector<double> SwearStarts(const std::vector<Word>& Words, const std::vector<Word>& Published);
/** Silence interleaved stereo between two times, without a click. */
void Mute(std::vector<int16_t>& Stereo, int Rate, const Span& Where);
/** Play everything between two times backwards, without a click. */
void Reverse(std::vector<int16_t>& Stereo, int Rate, const Span& Where);
/** Given a stretch of a song and the same stretch without its voice, put the voice back in backwards. */
void ReverseVoice(const std::vector<int16_t>& Whole, std::vector<int16_t>& Music);
/** How loud interleaved stereo sounds, in LUFS as in ITU-R BS.1770: most new music is near -8, and an old video can be -23. */
double Loudness(const std::vector<int16_t>& Stereo, int Rate);
/** What to multiply a song by so that it's as loud as the others. */
double LevelGain(double Loudness);
/** Turns a boosted song down just before each peak, so that none of them are clipped. */
struct Limiter
{
	static constexpr int Ahead = 240; // Samples
	static constexpr float Most = 0.89f;
	/** How loud the song will be, Ahead of now. Returns the gain for now. */
	float Next(float Peak)
	{
		const float Needed = Peak > Most ? Most / Peak : 1;
		if (Needed < Goal) { Goal = Needed; Step = std::max(Step, (Gain - Goal) / Ahead); }
		if (Needed < 1 && Needed < Goal * 1.05f) Hold = Ahead + 1;
		if (Hold > 0) { Hold--; Gain = std::max(Goal, Gain - Step); }
		else { Goal = 1; Step = 0; Gain += (1 - Gain) * 0.00035f; Goal = Gain; }
		return Gain;
	}
	float Gain = 1, Goal = 1, Step = 0;
	int Hold = 0;
};
/** Part of a stereo song as the 16 kHz mono that the speech model needs. */
std::vector<float> ForListening(const std::vector<int16_t>& Stereo, int Rate, double Start, double End);
}
