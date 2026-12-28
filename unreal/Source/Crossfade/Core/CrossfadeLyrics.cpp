#include "CrossfadeLyrics.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace crossfade
{
namespace
{
constexpr double Reach = 60, Step = 0.1, Jump = 6;
constexpr int Shifts = int(2 * Reach / Step + 0.5) + 1;

/** Letters and digits in lower case, without accents, so that a word matches however it was written. */
std::string Plain(const std::string& Text)
{
	std::string Out;
	for (size_t I = 0; I < Text.size(); I++)
	{
		const unsigned char C = static_cast<unsigned char>(Text[I]);
		if (std::isalnum(C)) Out += char(std::tolower(C));
		else if (C == 0xC3 && I + 1 < Text.size())
		{
			// From À to ÿ
			const char Base = "aaaaaaaceeeeiiiidnooooo.ouuuuypsaaaaaaaceeeeiiiidnooooo.ouuuuypy"[static_cast<unsigned char>(Text[++I]) & 63];
			if (Base != '.') Out += Base;
		}
	}
	return Out;
}

std::vector<std::string> Split(const std::string& Text)
{
	std::vector<std::string> Out;
	for (size_t At = 0; (At = Text.find_first_not_of(" \t\r", At)) != std::string::npos;)
	{
		const size_t End = std::min(Text.find_first_of(" \t\r", At), Text.size());
		Out.push_back(Text.substr(At, End - At));
		At = End;
	}
	return Out;
}

/** How long the words take to sing, when the next line is a long way off. */
double Sung(const LyricLine& Line, size_t Words) { return std::min(Line.End - Line.Start, 0.42 * double(Words) + 0.3); }

struct Sound
{
	std::unordered_map<std::string, std::vector<double>> Words;
	std::vector<float> Starts;
};

struct Lyric { double Start, Long; std::vector<std::string> Words; };

double Follow(const std::vector<Lyric>& Lines, const Sound& Heard, double Duration, std::vector<double>* Path)
{
	std::vector<float> Best(Shifts), Next(Shifts), Here(Shifts), Hits(Shifts), Top(Shifts);
	std::vector<int> From(Shifts);
	std::vector<std::vector<short>> Back;
	for (size_t N = 0; N < Lines.size(); N++)
	{
		const Lyric& L = Lines[N];
		std::fill(Here.begin(), Here.end(), 0.f);
		for (size_t W = 0; W < L.Words.size(); W++)
		{
			const auto Found = Heard.Words.find(L.Words[W]);
			if (Found == Heard.Words.end()) continue;
			std::fill(Hits.begin(), Hits.end(), 0.f);
			const double At = L.Start + L.Long * double(W) / double(L.Words.size());
			// Short words are often heard by mistake.
			const float Worth = std::min(1.f, float(L.Words[W].size()) / 4);
			for (const double When : Found->second)
			{
				const int Low = std::max(0, int(std::ceil((When - At - 1.6 + Reach) / Step))), High = std::min(Shifts - 1, int((When - At + 1.6 + Reach) / Step));
				for (int S = Low; S <= High; S++)
				{
					// A line is rarely sung as evenly as this, so near is almost as good as exact.
					const double Off = std::abs(When - At + Reach - S * Step);
					Hits[size_t(S)] = std::max(Hits[size_t(S)], Worth * float(std::clamp(1.6 - Off, 0.0, 1.0) * (1 - 0.3 * Off)));
				}
			}
			for (size_t S = 0; S < Here.size(); S++) Here[S] += Hits[S];
		}
		for (int S = 0; S < Shifts; S++)
		{
			const double Shift = S * Step - Reach, When = L.Start + Shift;
			float& Each = Here[size_t(S)];
			Each = std::min(Each, 5.f) - 0.012f * float(std::abs(Shift));
			const size_t Frame = size_t(std::max(0.0, When) * VoiceRate);
			if (When < 0.2 || When > Duration - 0.5) Each -= 1;
			else if (Frame < Heard.Starts.size()) Each += 0.5f * Heard.Starts[Frame];
		}
		if (!N) { Best = Here; continue; }
		// The best of every earlier shift that wouldn't put this line before the last one.
		for (int S = 0; S < Shifts; S++)
		{
			const bool bNew = !S || Best[size_t(S)] > Top[size_t(S - 1)];
			Top[size_t(S)] = bNew ? Best[size_t(S)] : Top[size_t(S - 1)];
			From[size_t(S)] = bNew ? S : From[size_t(S - 1)];
		}
		const int Gap = int(std::max(0.0, L.Start - Lines[N - 1].Start) / Step);
		std::vector<short>& Came = Back.emplace_back(size_t(Shifts));
		for (int S = 0; S < Shifts; S++)
		{
			const size_t Last = size_t(std::min(Shifts - 1, S + Gap));
			const bool bStay = Best[size_t(S)] >= Top[Last] - float(Jump);
			Next[size_t(S)] = (bStay ? Best[size_t(S)] : Top[Last] - float(Jump)) + Here[size_t(S)];
			Came[size_t(S)] = short(bStay ? S : From[Last]);
		}
		std::swap(Best, Next);
	}
	int At = int(std::max_element(Best.begin(), Best.end()) - Best.begin());
	const double Score = double(Best[size_t(At)]) / double(Lines.size());
	if (Path)
	{
		Path->assign(Lines.size(), 0);
		for (size_t N = Lines.size(); N-- > 0;)
		{
			(*Path)[N] = At * Step - Reach;
			if (N) At = Back[N - 1][size_t(At)];
		}
	}
	return Score;
}
}

std::vector<LyricLine> ReadLyrics(const std::string& Text)
{
	std::vector<LyricLine> All;
	for (size_t At = 0; At < Text.size();)
	{
		const size_t End = std::min(Text.find('\n', At), Text.size());
		std::string Line = Text.substr(At, End - At);
		At = End + 1;
		// A repeated line can have several times in front of it.
		std::vector<double> Times;
		while (!Line.empty() && Line[0] == '[')
		{
			const size_t Close = Line.find(']');
			int Minutes = 0;
			float Seconds = 0;
			if (Close == std::string::npos || std::sscanf(Line.c_str(), "[%d:%f]", &Minutes, &Seconds) != 2) break;
			Times.push_back(Minutes * 60 + double(Seconds));
			Line.erase(0, Close + 1);
		}
		// Some have a time for each word too.
		for (size_t Open; (Open = Line.find('<')) != std::string::npos;)
		{
			const size_t Close = Line.find('>', Open);
			if (Close == std::string::npos) break;
			Line.erase(Open, Close - Open + 1);
		}
		std::string Neat;
		for (const std::string& W : Split(Line)) Neat += (Neat.empty() ? "" : " ") + W;
		for (const double Time : Times) if (Time >= 0 && Time < 3600) All.push_back({ Time, Time + 5, Neat });
	}
	std::stable_sort(All.begin(), All.end(), [](const LyricLine& A, const LyricLine& B) { return A.Start < B.Start; });
	std::vector<LyricLine> Out;
	for (size_t I = 0; I < All.size(); I++)
	{
		if (I + 1 < All.size()) All[I].End = All[I + 1].Start;
		// An empty line only says when the one before it is over.
		if (std::any_of(All[I].Text.begin(), All[I].Text.end(), [](char C) { return std::isalnum(static_cast<unsigned char>(C)) || (static_cast<unsigned char>(C) >= 0xC3 && static_cast<unsigned char>(C) != 0xE2); })) Out.push_back(All[I]);
	}
	return Out;
}

std::vector<float> VoiceStarts(std::vector<float> Loudness)
{
	const size_t Count = Loudness.size();
	if (Count < 100) return {};
	const float Floor = *std::max_element(Loudness.begin(), Loudness.end()) * 0.004f + 1e-9f;
	for (float& Each : Loudness) Each = std::log10(std::max(Each, Floor));
	std::vector<double> Sum(Count + 1);
	for (size_t I = 0; I < Count; I++) Sum[I + 1] = Sum[I] + Loudness[I];
	constexpr size_t Look = 17; // A third of a second
	std::vector<float> Out(Count);
	double Mean = 0, Square = 0;
	for (size_t I = 0; I < Count; I++)
	{
		const size_t Before = I > Look ? I - Look : 0, After = std::min(Count, I + Look);
		Out[I] = float((Sum[After] - 2 * Sum[I] + Sum[Before]) / Look);
		Mean += Out[I];
		Square += double(Out[I]) * Out[I];
	}
	Mean /= double(Count);
	const double Spread = std::sqrt(std::max(1e-12, Square / double(Count) - Mean * Mean));
	for (float& Each : Out) Each = std::min(2.5f, float((Each - Mean) / Spread));
	return Out;
}

LyricFit FitLyrics(const std::vector<LyricLine>& Lines, const std::vector<Word>& Heard, const std::vector<float>& Starts, double Duration)
{
	LyricFit Out;
	if (Lines.empty() || Duration < 30) return Out;
	std::vector<Lyric> Lyrics;
	for (const LyricLine& Each : Lines)
	{
		Lyric L{ Each.Start, 0, {} };
		for (const std::string& W : Split(Each.Text)) if (const std::string P = Plain(W); !P.empty()) L.Words.push_back(P);
		L.Long = Sung(Each, L.Words.size());
		Lyrics.push_back(std::move(L));
	}
	Sound Real;
	for (const Word& W : Heard) if (const std::string P = Plain(W.Text); !P.empty()) Real.Words[P].push_back(W.Start);
	Real.Starts = Starts;
	Out.bVoice = !Starts.empty();
	Out.Score = Follow(Lyrics, Real, Duration, &Out.Shift);
	// Turn the song around to somewhere wrong, to see how well any lyrics would fit it.
	for (const double Turn : { 0.35 * Duration, 0.48 * Duration })
	{
		Sound Wrong = Real;
		for (auto& Each : Wrong.Words) for (double& Time : Each.second) Time = std::fmod(Time + Turn, Duration);
		if (Wrong.Starts.size()) std::rotate(Wrong.Starts.begin(), Wrong.Starts.end() - std::ptrdiff_t(std::min(Wrong.Starts.size(), size_t(Turn * VoiceRate))), Wrong.Starts.end());
		Out.Chance = std::max(Out.Chance, Follow(Lyrics, Wrong, Duration, nullptr));
	}
	return Out;
}

LyricFit FitSoFar(const std::vector<LyricLine>& Lines, const std::vector<Word>& Heard, double To, double Longer, bool& bSure)
{
	std::vector<LyricLine> Sung;
	for (const LyricLine& Each : Lines) if (Each.Start < To - 3) Sung.push_back(Each);
	std::vector<Word> Known;
	for (const Word& Each : Heard) if (Each.Start < To) Known.push_back(Each);
	LyricFit Out = FitLyrics(Sung, Known, {}, To);
	bool bSteady = !Out.Shift.empty();
	for (const double Shift : Out.Shift) bSteady &= std::abs(Shift) <= 2.5 && std::abs(Shift - Out.Shift[0]) < 0.45;
	bSure = Out.IsSure() || (bSteady && Out.Shift.size() >= 4 && Out.Score >= 0.6 && Out.Score >= 1.15 * Out.Chance && std::abs(Longer) <= 4);
	return Out;
}

std::vector<LyricLine> LinesOf(const std::vector<Word>& Words)
{
	std::vector<LyricLine> Out;
	for (const Word& W : Words)
	{
		if (Out.empty() || (!W.Text.empty() && W.Text[0] == '\n')) Out.push_back({ W.Start, W.End, "" });
		Out.back().End = W.End;
		Out.back().Text += (Out.back().Text.empty() ? "" : " ") + (W.Text.empty() ? W.Text : W.Text.substr(W.Text[0] == '\n' || W.Text[0] == ' '));
	}
	return Out;
}

std::vector<Span> FindChoruses(const std::vector<LyricLine>& Lines)
{
	const size_t Count = Lines.size();
	// Each word becomes a number, which is quicker to compare.
	std::unordered_map<std::string, int> Known;
	std::vector<std::vector<int>> Said(Count);
	for (size_t I = 0; I < Count; I++)
	{
		for (const std::string& W : Split(Lines[I].Text)) if (const std::string P = Plain(W); !P.empty()) Said[I].push_back(Known.try_emplace(P, int(Known.size())).first->second);
		std::sort(Said[I].begin(), Said[I].end());
	}
	// The same words, give or take a few.
	std::vector<std::vector<char>> Same(Count, std::vector<char>(Count));
	for (size_t A = 0; A < Count; A++)
		for (size_t B = A; B < Count; B++)
		{
			size_t Both = 0;
			for (size_t I = 0, J = 0; I < Said[A].size() && J < Said[B].size();)
			{
				if (Said[A][I] == Said[B][J]) { Both++; I++; J++; }
				else if (Said[A][I] < Said[B][J]) I++;
				else J++;
			}
			Same[A][B] = Same[B][A] = Both && 2.0 * double(Both) >= 0.7 * double(Said[A].size() + Said[B].size());
		}
	auto Until = [&](size_t From, size_t Size) { const LyricLine& L = Lines[From + Size - 1]; return L.Start + Sung(L, Said[From + Size - 1].size()); };
	std::vector<Span> Best;
	double Most = 0;
	for (size_t From = 0; From < Count; From++)
		for (size_t Size = 2; Size <= 16 && From + Size <= Count; Size++)
		{
			const double Long = Until(From, Size) - Lines[From].Start;
			if (Long < 8) continue;
			if (Long > 45) break;
			std::vector<Span> Times;
			for (size_t At = 0; At + Size <= Count;)
			{
				size_t Alike = 0;
				for (size_t I = 0; I < Size; I++) Alike += size_t(Same[From + I][At + I]);
				const double Took = Until(At, Size) - Lines[At].Start;
				if (Same[From][At] && 4 * Alike >= 3 * Size && Took < 1.5 * Long && Long < 1.5 * Took) { Times.push_back({ Lines[At].Start, Lines[At].Start + Took }); At += Size; }
				else At++;
			}
			// Coming back often says more than being long.
			const double Value = (double(Times.size()) - 0.7) * std::min(Long, 26.0) * (1 - 0.1 * double(Long < 12));
			if (Times.size() >= 2 && Value > Most) { Most = Value; Best = std::move(Times); }
		}
	// A chorus sung twice in a row is one.
	std::vector<Span> Out;
	for (const Span& Each : Best)
	{
		if (!Out.empty() && Each.Start < Out.back().End + 5) Out.back().End = Each.End;
		else Out.push_back(Each);
	}
	return Out;
}

std::vector<Word> TimeLyrics(const std::vector<LyricLine>& Lines, const LyricFit& Fit, const std::vector<Word>& Heard, double Duration)
{
	std::vector<Word> Out;
	for (size_t N = 0; N < Lines.size() && N < Fit.Shift.size(); N++)
	{
		const std::vector<std::string> Texts = Split(Lines[N].Text);
		const double Start = Lines[N].Start + Fit.Shift[N];
		double End = Start + Sung(Lines[N], Texts.size());
		if (N + 1 < Lines.size()) End = std::min(End, std::max(Start + 0.3, Lines[N + 1].Start + Fit.Shift[N + 1]));
		if (Texts.empty() || Start < -0.5 || Start > Duration - 0.3) continue;
		// Longer words take longer.
		double Letters = 0;
		std::vector<double> At;
		for (const std::string& T : Texts) { At.push_back(Letters); Letters += double(T.size()) + 2; }
		for (double& Each : At) Each = Start + (End - Start) * Each / Letters;
		// Use the moment a word was heard, where it was, and move those around it to suit.
		const std::vector<double> Guess = At;
		std::vector<std::pair<size_t, double>> Known;
		for (size_t W = 0; W < Texts.size(); W++)
		{
			const std::string P = Plain(Texts[W]);
			double Near = 0.7;
			const Word* Match = nullptr;
			if (P.size() > 1)
				for (const Word& H : Heard)
					if (std::abs(H.Start - Guess[W]) < Near && (Known.empty() || H.Start > Known.back().second + 0.05) && Plain(H.Text) == P) { Near = std::abs(H.Start - Guess[W]); Match = &H; }
			if (Match) Known.push_back({ W, Match->Start });
		}
		for (size_t W = 0, K = 0; W < Texts.size() && Known.size(); W++)
		{
			while (K < Known.size() && Known[K].first < W) K++;
			if (K < Known.size() && Known[K].first == W) { At[W] = Known[K].second; continue; }
			const double Before = K ? Known[K - 1].second - Guess[Known[K - 1].first] : Known[0].second - Guess[Known[0].first];
			const double After = K < Known.size() ? Known[K].second - Guess[Known[K].first] : Before;
			const double A = K ? Guess[Known[K - 1].first] : Guess[W], B = K < Known.size() ? Guess[Known[K].first] : Guess[W] + 1;
			At[W] = Guess[W] + Before + (After - Before) * (B > A ? (Guess[W] - A) / (B - A) : 0);
		}
		for (size_t W = 0; W < Texts.size(); W++)
		{
			double When = std::max(0.0, At[W]);
			if (!Out.empty()) When = std::max(When, Out.back().Start + 0.02);
			if (!Out.empty()) Out.back().End = std::min(Out.back().End, When);
			Out.push_back({ When, W + 1 < Texts.size() ? std::max(When + 0.05, At[W + 1]) : std::max(When + 0.3, End), (W ? " " : "\n") + Texts[W] });
		}
	}
	return Out;
}
}
