#pragma once
// Finds swear words in what a speech model heard, and hides them in a song.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace crossfade
{
struct Word { double Start = 0, End = 0; std::string Text; };
struct Span { double Start = 0, End = 0; };

bool IsSwear(const std::string& Text);
/** A word to show on screen, with swearing starred out. Slurs always are, because the model can mishear one. */
std::string Shown(const std::string& Text, bool bClean);
/** Short lines to sing along to. Each is a first word and one past its last. */
std::vector<std::pair<size_t, size_t>> LyricLines(const std::vector<Word>& Words);
/** Where to hide words, padded for late or early timings, in order and never overlapping. */
std::vector<Span> SwearSpans(const std::vector<Word>& Words);
/** Silence interleaved stereo between two times, without a click. */
void Mute(std::vector<int16_t>& Stereo, int Rate, const Span& Where);
/** Part of a stereo song as the 16 kHz mono that the speech model needs. */
std::vector<float> ForListening(const std::vector<int16_t>& Stereo, int Rate, double Start, double End);
}
