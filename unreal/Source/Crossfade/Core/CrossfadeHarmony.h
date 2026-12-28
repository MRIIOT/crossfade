#pragma once
// Which notes a song is playing, so that cutting a block can play along with it.
#include <array>
#include <cstdint>
#include <vector>

namespace crossfade
{
/** What sounds just after one moment. */
struct Chord
{
	std::array<uint8_t, 12> Notes{}; // How strong each of the twelve notes is, from C. The strongest is 255
	uint8_t Lead = 0;                // The key number of the clearest single note, or 0. Middle C is 60
};

struct Harmony
{
	static constexpr double Step = 0.1; // Seconds between chords
	static constexpr int Lowest = 60, Highest = 84; // What a block may play
	std::vector<Chord> Chords;
	float Cents = 0;  // How far the song is tuned from A at 440 Hz, up to half a semitone either way
	int Root = 0;     // The home note, from C
	bool bMinor = false;
	bool IsEmpty() const { return Chords.empty(); }
	/** Whether a note belongs to the song's key. */
	bool Fits(int Note) const;
	/**
	 * The note for a block. It is one that the song is playing then, near the one before it.
	 * Way is above zero to go up and below to go down. With another block at the same time,
	 * With is its note, and the two make a pair that sounds good together. Same is how many
	 * times in a row the last note has already played.
	 */
	int Pick(double Time, int Before, int Way, int With = 0, int Same = 1) const;
};

Harmony FindHarmony(const std::vector<const float*>& Channels, size_t Count, double SampleRate);
}
