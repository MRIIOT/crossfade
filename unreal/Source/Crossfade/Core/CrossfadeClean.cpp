#include "CrossfadeClean.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace crossfade
{
namespace
{
constexpr double Pi = 3.14159265358979323846;
}

bool IsSwear(const std::string& Text)
{
	std::string W;
	bool bStarred = false, bSound = false;
	for (const char C : Text)
	{
		if (std::isalpha(static_cast<unsigned char>(C))) W += char(std::tolower(static_cast<unsigned char>(C)));
		else if (C == '*') (W.empty() ? bSound : bStarred) = true;
	}
	if (bSound) return W.empty() && std::count(Text.begin(), Text.end(), '*') > 1; // "****" hides a word, but "*music*" describes a sound
	// The model sometimes censors a word itself, as in "f***".
	if (bStarred) return true;
	// These can be anywhere in a word: "motherfuckers", "bullshit".
	for (const char* Part : { "fuck", "fuckin", "shit", "bitch", "nigga", "nigger", "cunt", "asshole", "dickhead", "pussy", "whore", "faggot", "goddamn", "motherf", "jackass", "dumbass", "badass" })
		if (W.find(Part) != std::string::npos) return true;
	// These have to be the whole word: "class", "Dickens" and "hello" are fine.
	for (const char* Whole : { "ass", "asses", "dick", "dicks", "cock", "cocks", "damn", "damned", "dammit", "hoe", "hoes", "slut", "sluts", "bastard", "bastards",
		"fag", "fags", "tits", "titties", "piss", "pissed", "pissing", "prick", "pricks", "wanker", "twat", "niggas", "bih", "biatch", "fuk", "fck", "sht" })
		if (W == Whole) return true;
	return false;
}

bool HasSwear(const std::string& Line)
{
	for (size_t At = 0; At < Line.size();)
	{
		const size_t End = std::min(Line.find(' ', At), Line.size());
		if (IsSwear(Line.substr(At, End - At))) return true;
		At = End + 1;
	}
	return false;
}

bool FixTitle(std::vector<Word>& Words, const std::string& Title)
{
	auto Plain = [](const std::string& Text)
	{
		std::string Out;
		for (const char C : Text) if (std::isalnum(static_cast<unsigned char>(C))) Out += char(std::tolower(static_cast<unsigned char>(C)));
		return Out;
	};
	// Leave out a file's id and ending. An empty word is a break, which nothing matches: brackets, and " - " after the artist.
	std::vector<std::string> Name;
	std::string Piece;
	auto Take = [&] { if (Piece.size()) Name.push_back(Plain(Piece)); Piece.clear(); };
	const size_t Id = Title.rfind('['), Dot = Title.rfind('.');
	for (const char C : Title.substr(0, Id != std::string::npos ? Id : Dot != std::string::npos && Title.size() - Dot < 6 ? Dot : Title.size()))
	{
		if (C == ' ' || C == '(' || C == ')') Take();
		else Piece += C;
		if (C == '(' || C == ')') Name.push_back({});
	}
	Take();
	std::vector<std::string> Said;
	for (const Word& W : Words) Said.push_back(Plain(W.Text));
	auto Same = [&](size_t N, size_t S) { return N < Name.size() && S < Said.size() && Name[N].size() && Name[N] == Said[S]; };
	auto Put = [&](size_t S, const std::string& Right)
	{
		std::string& Text = Words[S].Text;
		auto IsLetter = [](char C) { return std::isalpha(static_cast<unsigned char>(C)) || C == '*'; };
		const size_t From = size_t(std::find_if(Text.begin(), Text.end(), IsLetter) - Text.begin());
		const size_t To = size_t(Text.rend() - std::find_if(Text.rbegin(), Text.rend(), IsLetter));
		Text.replace(From, To - From, Right);
	};
	struct Slip { std::string Heard, Right, Next; };
	std::vector<Slip> Slips;
	for (size_t S = 0; S < Said.size(); S++)
	{
		if (!IsSwear(Words[S].Text)) continue;
		for (size_t N = 0; N < Name.size(); N++)
		{
			if (Name[N].empty() || IsSwear(Name[N]) || !Same(N + 1, S + 1)) continue;
			if (!Same(N + 2, S + 2) && !(N && S && Same(N - 1, S - 1))) continue;
			Slips.push_back({ Said[S], Name[N], Name[N + 1] });
			Put(S, Name[N]);
			break;
		}
	}
	// Having got it wrong once, the model does so where the title is only half sung too: "rock you" for "rock your body".
	for (size_t S = 0; S + 1 < Said.size(); S++)
		for (const Slip& Each : Slips)
			if (Said[S] == Each.Heard && IsSwear(Words[S].Text) && Said[S + 1].size() > 2 && Each.Next.starts_with(Said[S + 1])) Put(S, Each.Right);
	return Slips.size() > 0;
}

std::vector<Word> Believed(std::vector<Word> Heard, const std::vector<Word>& Published, bool bClean)
{
	auto Swears = [](const Word& W) { return IsSwear(W.Text); };
	const auto Count = std::count_if(Heard.begin(), Heard.end(), Swears), Printed = std::count_if(Published.begin(), Published.end(), Swears);
	if (Published.empty() || !Count) return Heard;
	// Lyrics without any swearing are only trusted if no other version has some, and the model heard little.
	if (!Printed && (!bClean || Count > 8 || Count * 50 > std::ptrdiff_t(Heard.size()))) return Heard;
	std::erase_if(Heard, [&](const Word& W)
	{
		if (!Swears(W)) return false;
		// Something else has to be printed for that moment. Shouts are often left out.
		bool bCovered = false;
		for (const Word& P : Published)
		{
			const double Off = std::abs(P.Start - W.Start);
			if (Off < 4 && Swears(P)) return false;
			bCovered |= Off < 0.6;
		}
		return bCovered;
	});
	return Heard;
}

std::string Shown(const std::string& Text, bool bClean)
{
	const size_t From = Text.find_first_not_of(" \n");
	std::string Out = From == std::string::npos ? std::string() : Text.substr(From);
	std::string Low;
	for (const char C : Out) Low += char(std::tolower(static_cast<unsigned char>(C)));
	const bool bSlur = Low.find("nigg") != std::string::npos || Low.find("fag") == 0;
	if (!bSlur && !(bClean && IsSwear(Out))) return Out;
	bool bFirst = true;
	for (char& C : Out)
		if (std::isalpha(static_cast<unsigned char>(C)))
		{
			if (!bFirst) C = '*';
			bFirst = false;
		}
	return Out;
}

std::vector<std::pair<size_t, size_t>> LyricLines(const std::vector<Word>& Words)
{
	std::vector<std::pair<size_t, size_t>> Lines;
	size_t Letters = 0;
	for (size_t I = 0; I < Words.size(); I++)
	{
		bool bNew = Lines.empty();
		if (!bNew)
		{
			const std::string& Before = Words[I - 1].Text;
			const bool bStop = !Before.empty() && std::string(".?!").find(Before.back()) != std::string::npos;
			bNew = Words[I].Text[0] == '\n' || Words[I].Start - Words[I - 1].End > 0.8 || Letters + Words[I].Text.size() > 34 || (bStop && I - Lines.back().first >= 3);
		}
		if (bNew) { Lines.push_back({ I, I }); Letters = 0; }
		Lines.back().second = I + 1;
		Letters += Words[I].Text.size();
	}
	return Lines;
}

std::vector<double> SwearStarts(const std::vector<Word>& Words, const std::vector<Word>& Published)
{
	std::vector<double> Out;
	for (const Word& W : Words) if (IsSwear(W.Text)) Out.push_back(W.Start);
	const size_t Heard = Out.size();
	for (const Word& W : Published)
		if (IsSwear(W.Text) && std::none_of(Out.begin(), Out.begin() + std::ptrdiff_t(Heard), [&](double T) { return std::abs(T - W.Start) < 0.45; })) Out.push_back(W.Start);
	std::sort(Out.begin(), Out.end());
	return Out;
}

std::vector<Span> SwearSpans(const std::vector<Word>& Words, const std::vector<Word>& Published)
{
	std::vector<Span> Out;
	auto Add = [&](const Word& W, double Early, double Late)
	{
		if (IsSwear(W.Text)) Out.push_back({ std::max(0.0, W.Start - Early), std::min(std::max(W.End, W.Start + 0.22) + Late, W.Start + 1.6) });
	};
	// Times from the model are only good to about a tenth of a second.
	for (const Word& W : Words) Add(W, 0.1, 0.1);
	// Some published words were never heard, so when they are said is more of a guess.
	for (const Word& W : Published) Add(W, 0.14, 0.12);
	std::sort(Out.begin(), Out.end(), [](const Span& A, const Span& B) { return A.Start < B.Start; });
	std::vector<Span> Joined;
	for (const Span& Each : Out)
		if (!Joined.empty() && Each.Start < Joined.back().End + 0.03) Joined.back().End = std::max(Joined.back().End, Each.End);
		else Joined.push_back(Each);
	return Joined;
}

std::vector<Span> SwearWords(const std::vector<Word>& Words, const std::vector<Word>& Published)
{
	std::vector<Word> Said;
	for (const Word& W : Words) if (IsSwear(W.Text)) Said.push_back(W);
	// A published word that was also heard is the same word, and the two can disagree about when it was.
	std::vector<bool> Used(Said.size());
	const size_t Heard = Said.size();
	for (const Word& W : Published)
	{
		if (!IsSwear(W.Text)) continue;
		size_t Near = Heard;
		for (size_t I = 0; I < Heard; I++)
			if (!Used[I] && std::abs(Said[I].Start - W.Start) < (Near < Heard ? std::abs(Said[Near].Start - W.Start) : 0.6)) Near = I;
		if (Near < Heard) Used[Near] = true;
		else Said.push_back(W);
	}
	std::sort(Said.begin(), Said.end(), [](const Word& A, const Word& B) { return A.Start < B.Start; });
	std::vector<Span> Out;
	for (const Word& W : Said)
	{
		// A word's end is where the next one was heard, and that is often a moment after it began.
		const Span Each{ std::max({ 0.0, W.Start - 0.04, Out.empty() ? 0.0 : Out.back().End }), std::clamp(W.End - 0.04, W.Start + 0.18, W.Start + 0.9) };
		if (Each.End - Each.Start > 0.1) Out.push_back(Each);
	}
	return Out;
}

void Mute(std::vector<int16_t>& Stereo, int Rate, const Span& Where)
{
	const int64_t Count = int64_t(Stereo.size() / 2);
	const int64_t From = std::clamp<int64_t>(int64_t(Where.Start * Rate), 0, Count), To = std::clamp<int64_t>(int64_t(Where.End * Rate), 0, Count);
	const double Fade = Rate / 50.0;
	for (int64_t I = From; I < To; I++)
		for (int64_t C = 0; C < 2; C++)
			Stereo[size_t(I * 2 + C)] = int16_t(Stereo[size_t(I * 2 + C)] * (1 - std::clamp(double(std::min(I - From, To - I)) / Fade, 0.0, 1.0)));
}

void Reverse(std::vector<int16_t>& Stereo, int Rate, const Span& Where)
{
	const int64_t Count = int64_t(Stereo.size() / 2);
	const int64_t From = std::clamp<int64_t>(int64_t(Where.Start * Rate), 0, Count), To = std::clamp<int64_t>(int64_t(Where.End * Rate), From, Count);
	const std::vector<int16_t> Was(Stereo.begin() + std::ptrdiff_t(From * 2), Stereo.begin() + std::ptrdiff_t(To * 2));
	const double Fade = Rate / 125.0;
	for (int64_t I = From; I < To; I++)
	{
		// Ease from the song into the backwards part, and out again.
		const double Part = std::clamp(double(std::min(I - From, To - 1 - I)) / Fade, 0.0, 1.0);
		for (int64_t C = 0; C < 2; C++)
			Stereo[size_t(I * 2 + C)] = int16_t(Was[size_t((I - From) * 2 + C)] * (1 - Part) + Was[size_t((To - 1 - I) * 2 + C)] * Part);
	}
}

void ReverseVoice(const std::vector<int16_t>& Whole, std::vector<int16_t>& Music)
{
	const size_t Count = std::min(Whole.size(), Music.size()) / 2;
	const std::vector<int16_t> Bare = Music;
	for (size_t I = 0; I < Count; I++)
		for (size_t C = 0; C < 2; C++)
		{
			const size_t Back = (Count - 1 - I) * 2 + C;
			Music[I * 2 + C] = int16_t(std::clamp(int(Bare[I * 2 + C]) + int(Whole[Back]) - int(Bare[Back]), -32768, 32767));
		}
}

double Loudness(const std::vector<int16_t>& Stereo, int Rate)
{
	constexpr double HalfTurn = 3.14159265358979;
	const size_t Count = Stereo.size() / 2, Part = size_t(Rate / 10);
	if (Rate < 8000 || Count < 4 * Part) return -70;
	// How we hear: a lift for high sounds, then less of the very low ones.
	struct Curve { double B0, B1, B2, A1, A2; };
	auto Lift = [&]
	{
		const double K = std::tan(HalfTurn * 1681.974450955533 / Rate), V = std::pow(10, 3.999843853973347 / 20), Vb = std::pow(V, 0.4996667741545416), Q = 0.7071752369554196, A = 1 + K / Q + K * K;
		return Curve{ (V + Vb * K / Q + K * K) / A, 2 * (K * K - V) / A, (V - Vb * K / Q + K * K) / A, 2 * (K * K - 1) / A, (1 - K / Q + K * K) / A };
	}();
	auto NoRumble = [&]
	{
		const double K = std::tan(HalfTurn * 38.13547087602444 / Rate), Q = 0.5003270373238773, A = 1 + K / Q + K * K;
		return Curve{ 1, -2, 1, 2 * (K * K - 1) / A, (1 - K / Q + K * K) / A };
	}();
	std::vector<double> Parts(Count / Part);
	for (int C = 0; C < 2; C++)
	{
		double Z[4] = {};
		for (size_t P = 0; P < Parts.size(); P++)
			for (size_t I = P * Part; I < (P + 1) * Part; I++)
			{
				const double X = Stereo[I * 2 + size_t(C)] / 32768.0;
				const double Y = Lift.B0 * X + Z[0];
				Z[0] = Lift.B1 * X - Lift.A1 * Y + Z[1];
				Z[1] = Lift.B2 * X - Lift.A2 * Y;
				const double W = NoRumble.B0 * Y + Z[2];
				Z[2] = NoRumble.B1 * Y - NoRumble.A1 * W + Z[3];
				Z[3] = NoRumble.B2 * Y - NoRumble.A2 * W;
				Parts[P] += W * W / double(Part);
			}
	}
	// Blocks of 0.4 seconds, leaving out silence and then the quiet parts.
	std::vector<double> Blocks;
	for (size_t P = 0; P + 4 <= Parts.size(); P++) Blocks.push_back((Parts[P] + Parts[P + 1] + Parts[P + 2] + Parts[P + 3]) / 4);
	double Floor = std::pow(10, (-70 + 0.691) / 10), Mean = 0;
	for (int Round = 0; Round < 2; Round++)
	{
		double Sum = 0;
		int Kept = 0;
		for (const double Each : Blocks) if (Each > Floor) { Sum += Each; Kept++; }
		if (!Kept) return -70;
		Mean = Sum / Kept;
		Floor = std::max(Floor, Mean / 10);
	}
	return -0.691 + 10 * std::log10(Mean);
}

double LevelGain(double Loudness) { return Loudness <= -69 ? 1 : std::pow(10, std::clamp(-10 - Loudness, -6.0, 15.0) / 20); }

std::vector<float> ForListening(const std::vector<int16_t>& Stereo, int Rate, double Start, double End)
{
	const int64_t Count = int64_t(Stereo.size() / 2);
	const size_t OutCount = size_t(std::max(0.0, End - Start) * 16000 + 0.5);
	std::vector<float> Out(OutCount);
	// A windowed sinc that keeps what is below 7.6 kHz.
	const double Step = Rate / 16000.0, Cutoff = 0.95 / Step;
	const int Reach = int(8 * Step), Taps = 2 * Reach + 1;
	constexpr int Phases = 32;
	std::vector<float> Table(size_t((Phases + 1) * Taps));
	for (int P = 0; P <= Phases; P++)
		for (int T = 0; T < Taps; T++)
		{
			const double X = T - Reach - double(P) / Phases;
			const double Sinc = std::abs(X) < 1e-9 ? Cutoff : std::sin(Pi * X * Cutoff) / (Pi * X);
			Table[size_t(P * Taps + T)] = float(Sinc * (0.5 + 0.5 * std::cos(Pi * std::clamp(X / (Reach + 1), -1.0, 1.0))));
		}
	for (size_t I = 0; I < OutCount; I++)
	{
		const double At = Start * Rate + double(I) * Step;
		const int64_t Base = int64_t(At);
		const float* Kernel = &Table[size_t(int((At - double(Base)) * Phases + 0.5) * Taps)];
		float Sum = 0;
		for (int T = 0; T < Taps; T++)
		{
			const int64_t From = Base + T - Reach;
			if (From >= 0 && From < Count) Sum += Kernel[T] * (float(Stereo[size_t(From * 2)]) + float(Stereo[size_t(From * 2 + 1)]));
		}
		Out[I] = Sum / 65536.f;
	}
	return Out;
}
}
