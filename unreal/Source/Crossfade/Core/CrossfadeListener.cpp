#include "CrossfadeListener.h"
#if CROSSFADE_WHISPER
#include "whisper.h"
#endif
#include <algorithm>
#include <cctype>

namespace crossfade
{
#if CROSSFADE_WHISPER
bool Listener::IsAvailable() { return true; }
Listener::~Listener() { whisper_free(static_cast<whisper_context*>(Context)); }

std::unique_ptr<Listener> Listener::Open(std::function<size_t(void*, size_t)> Read, bool bAccurate)
{
	whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);
	struct FSource { std::function<size_t(void*, size_t)>* Read; bool bEnd; } Source{ &Read, false };
	whisper_model_loader Loader;
	Loader.context = &Source;
	Loader.read = [](void* Self, void* Out, size_t Size)
	{
		auto& From = *static_cast<FSource*>(Self);
		const size_t Got = (*From.Read)(Out, Size);
		From.bEnd |= Got < Size;
		return Got;
	};
	Loader.eof = [](void* Self) { return static_cast<FSource*>(Self)->bEnd; };
	Loader.close = [](void*) {};
	whisper_context_params Params = whisper_context_default_params();
	Params.use_gpu = false;
	Params.flash_attn = false;
	// Line words up with the sound itself, rather than guess from the text.
	Params.dtw_token_timestamps = true;
	Params.dtw_aheads_preset = bAccurate ? WHISPER_AHEADS_BASE_EN : WHISPER_AHEADS_TINY_EN;
	whisper_context* Made = whisper_init_with_params(&Loader, Params);
	if (!Made) return nullptr;
	std::unique_ptr<Listener> Out(new Listener);
	Out->Context = Made;
	Out->bAccurate = bAccurate;
	return Out;
}

bool Listener::Listen(const std::vector<float>& Samples, int Threads, const std::atomic<bool>& Stop, std::vector<Word>& Out)
{
	whisper_context* C = static_cast<whisper_context*>(Context);
	whisper_full_params Params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
	Params.n_threads = Threads;
	Params.no_context = true;
	Params.token_timestamps = true;
	Params.print_progress = Params.print_realtime = Params.print_timestamps = Params.print_special = false;
	Params.language = "en";
	// A hint about swearing makes it invent some, and find no more real ones.
	// Retry an unsure passage once, not five times.
	Params.temperature_inc = 0.4f;
	Params.greedy.best_of = 1;
	Params.abort_callback = [](void* Data) { return static_cast<const std::atomic<bool>*>(Data)->load(); };
	Params.abort_callback_user_data = const_cast<std::atomic<bool>*>(&Stop);
	if (whisper_full(C, Params, Samples.data(), int(Samples.size())) != 0 || Stop) return false;
	const size_t First = Out.size();
	for (int S = 0; S < whisper_full_n_segments(C); S++)
		for (int T = 0; T < whisper_full_n_tokens(C, S); T++)
		{
			const whisper_token_data Data = whisper_full_get_token_data(C, S, T);
			if (Data.id >= whisper_token_eot(C)) continue;
			const std::string Text = whisper_full_get_token_text(C, S, T);
			if (Text.empty()) continue;
			const double Start = (Data.t_dtw >= 0 ? Data.t_dtw : Data.t0) * 0.01;
			// A token that starts with a space starts a word.
			if (Text[0] == ' ' || Out.size() == First) Out.push_back({ Start, Start, Text });
			else Out.back().Text += Text;
			Out.back().End = std::max(Out.back().End, Start);
		}
	// Leave out sounds, such as "[Music]", "(applause)" and musical notes.
	char Closing = 0;
	std::erase_if(Out, [&, I = size_t(0)](const Word& W) mutable
	{
		if (I++ < First) return false;
		const size_t At = W.Text.find_first_not_of(' ');
		if (At == std::string::npos) return true;
		const char C = W.Text[At];
		if (!Closing) Closing = C == '[' ? ']' : C == '(' ? ')' : C == '*' ? '*' : 0;
		if (Closing)
		{
			if (W.Text.find(Closing, C == '*' ? At + 1 : At) != std::string::npos) Closing = 0;
			return true;
		}
		return std::none_of(W.Text.begin(), W.Text.end(), [](char Each) { return std::isalnum(static_cast<unsigned char>(Each)) != 0; });
	});
	// The models notice a word some time after it begins.
	const double Late = WordDelay(bAccurate);
	for (size_t I = First; I < Out.size(); I++)
	{
		Out[I].Start = std::max(0.0, Out[I].Start - Late);
		Out[I].End = std::max(0.0, Out[I].End - Late);
	}
	// Each time is when a sound began, so a word lasts until the next one, within reason.
	for (size_t I = First; I < Out.size(); I++)
	{
		const double Next = I + 1 < Out.size() ? Out[I + 1].Start : double(Samples.size()) / 16000;
		Out[I].End = std::clamp(Next, Out[I].End + 0.12, Out[I].End + 0.5);
	}
	return true;
}
#else
bool Listener::IsAvailable() { return false; }
Listener::~Listener() {}
std::unique_ptr<Listener> Listener::Open(std::function<size_t(void*, size_t)>, bool) { return nullptr; }
bool Listener::Listen(const std::vector<float>&, int, const std::atomic<bool>&, std::vector<Word>&) { return false; }
#endif
}
