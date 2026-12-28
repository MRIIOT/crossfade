#include "CrossfadeSeparator.h"
#include <algorithm>
#include <cmath>
#include <complex>
#if CROSSFADE_SPLEETER
#define ORT_API_MANUAL_INIT
#define ORT_NO_EXCEPTIONS
#include "onnxruntime_c_api.h"
#endif

namespace crossfade
{
void Subtract(std::vector<int16_t>& Stereo, const std::vector<float>& Voice, int64_t At, int64_t From, int64_t To, int64_t Fade)
{
	const int64_t First = std::max<int64_t>({ 0, From, At }), Last = std::min({ int64_t(Stereo.size() / 2), To, At + int64_t(Voice.size() / 2) });
	for (int64_t I = First; I < Last; I++)
	{
		const float Depth = Fade > 0 ? float(std::clamp(double(std::min(I - From, To - I)) / double(Fade), 0.0, 1.0)) : 1.f;
		for (int64_t C = 0; C < 2; C++)
		{
			int16_t& S = Stereo[size_t(I * 2 + C)];
			S = int16_t(std::clamp(float(S) - Voice[size_t((I - At) * 2 + C)] * Depth, -32768.f, 32767.f));
		}
	}
}

#if CROSSFADE_SPLEETER
namespace
{
constexpr int Size = 4096, Hop = 1024, Rows = 512, Bins = 1024, Lead = 32;
using Complex = std::complex<float>;

struct FTransform
{
	std::vector<Complex> Turn;
	std::vector<int> Order;
	FTransform() : Turn(Size / 2), Order(Size)
	{
		for (int I = 0; I < Size / 2; I++) Turn[size_t(I)] = Complex(std::polar(1.0, -2 * 3.14159265358979323846 * I / Size));
		for (int I = 1, J = 0; I < Size; I++)
		{
			int Bit = Size >> 1;
			for (; J & Bit; Bit >>= 1) J ^= Bit;
			J ^= Bit;
			Order[size_t(I)] = J;
		}
	}
	void Run(std::vector<Complex>& A) const
	{
		for (int I = 0; I < Size; I++) if (I < Order[size_t(I)]) std::swap(A[size_t(I)], A[size_t(Order[size_t(I)])]);
		for (int Half = 1; Half < Size; Half *= 2)
			for (int I = 0; I < Size; I += 2 * Half)
				for (int K = 0; K < Half; K++)
				{
					// Written out, because the library's multiply checks for infinities.
					const Complex W = Turn[size_t(K * (Size / 2 / Half))], B = A[size_t(I + K + Half)], U = A[size_t(I + K)];
					const Complex V(B.real() * W.real() - B.imag() * W.imag(), B.real() * W.imag() + B.imag() * W.real());
					A[size_t(I + K)] = U + V;
					A[size_t(I + K + Half)] = U - V;
				}
	}
};
}

struct Separator::FInside
{
	const OrtApi* Api = nullptr;
	OrtEnv* Env = nullptr;
	OrtSession* Sessions[2] = {};
	OrtMemoryInfo* Memory = nullptr;
	FTransform Transform;
	std::string In[2], Out[2];

	std::string Failed(OrtStatus* Status)
	{
		if (!Status) return {};
		std::string Why = Api->GetErrorMessage(Status);
		Api->ReleaseStatus(Status);
		return Why.empty() ? "unknown error" : Why;
	}
	~FInside()
	{
		if (!Api) return;
		for (OrtSession* Each : Sessions) if (Each) Api->ReleaseSession(Each);
		if (Memory) Api->ReleaseMemoryInfo(Memory);
		if (Env) Api->ReleaseEnv(Env);
	}
};

Separator::Separator() : Inside(new FInside) {}
Separator::~Separator() = default;

std::unique_ptr<Separator> Separator::Open(void* GetApi, const std::vector<uint8_t>& Voice, const std::vector<uint8_t>& Music, int Threads, std::string& Error)
{
	std::unique_ptr<Separator> Made(new Separator);
	FInside& I = *Made->Inside;
	const auto Base = reinterpret_cast<const OrtApiBase* (ORT_API_CALL*)()>(GetApi);
	I.Api = Base ? Base()->GetApi(ORT_API_VERSION) : nullptr;
	if (!I.Api) { Error = "ONNX Runtime is missing or too old"; return nullptr; }
	OrtSessionOptions* Options = nullptr;
	Error = I.Failed(I.Api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "crossfade", &I.Env));
	if (Error.empty()) Error = I.Failed(I.Api->CreateSessionOptions(&Options));
	if (Error.empty()) Error = I.Failed(I.Api->SetIntraOpNumThreads(Options, Threads));
	// Idle threads must sleep, not spin, while a game is running.
	if (Error.empty()) Error = I.Failed(I.Api->AddSessionConfigEntry(Options, "session.intra_op.allow_spinning", "0"));
	if (Error.empty()) Error = I.Failed(I.Api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &I.Memory));
	OrtAllocator* Allocator = nullptr;
	if (Error.empty()) Error = I.Failed(I.Api->GetAllocatorWithDefaultOptions(&Allocator));
	for (int M = 0; M < 2 && Error.empty(); M++)
	{
		const std::vector<uint8_t>& File = M ? Music : Voice;
		Error = I.Failed(I.Api->CreateSessionFromArray(I.Env, File.data(), File.size(), Options, &I.Sessions[M]));
		char* Name = nullptr;
		if (Error.empty()) Error = I.Failed(I.Api->SessionGetInputName(I.Sessions[M], 0, Allocator, &Name));
		if (Error.empty()) { I.In[M] = Name; Allocator->Free(Allocator, Name); Error = I.Failed(I.Api->SessionGetOutputName(I.Sessions[M], 0, Allocator, &Name)); }
		if (Error.empty()) { I.Out[M] = Name; Allocator->Free(Allocator, Name); }
	}
	if (Options) I.Api->ReleaseSessionOptions(Options);
	if (!Error.empty()) return nullptr;
	return Made;
}

bool Separator::Voice(const std::vector<int16_t>& Stereo, int64_t From, std::vector<float>& Out)
{
	FInside& I = *Inside;
	static const std::vector<float> Window = []
	{
		std::vector<float> W(Size);
		for (int K = 0; K < Size; K++) W[size_t(K)] = float(0.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * K / Size));
		return W;
	}();
	const int64_t Count = int64_t(Stereo.size() / 2);
	// Extra rows on both sides give the model some context.
	const int64_t Begin = From - Lead * Hop;
	std::vector<Complex> Spectra(size_t(Rows) * (Size / 2 + 1) * 2);
	std::vector<float> Loud(size_t(2 * Rows * Bins));
	std::vector<Complex> Work(Size);
	for (int R = 0; R < Rows; R++)
	{
		// Both channels share one transform, as its real and imaginary parts.
		for (int K = 0; K < Size; K++)
		{
			const int64_t At = Begin + int64_t(R) * Hop + K;
			Work[size_t(K)] = At < 0 || At >= Count ? Complex() : Complex(Stereo[size_t(At * 2)], Stereo[size_t(At * 2 + 1)]) * (Window[size_t(K)] / 32768.f);
		}
		I.Transform.Run(Work);
		Complex* Row = &Spectra[size_t(R) * (Size / 2 + 1) * 2];
		for (int K = 0; K <= Size / 2; K++)
		{
			const Complex A = Work[size_t(K)], B = std::conj(Work[size_t((Size - K) % Size)]);
			const Complex L = (A + B) * 0.5f, D = (A - B) * 0.5f, Right(D.imag(), -D.real());
			Row[K * 2] = L;
			Row[K * 2 + 1] = Right;
			if (K < Bins)
			{
				Loud[size_t(R * Bins + K)] = std::abs(L);
				Loud[size_t((Rows + R) * Bins + K)] = std::abs(Right);
			}
		}
	}
	const int64_t Shape[4] = { 2, 1, Rows, Bins };
	OrtValue* Input = nullptr;
	OrtValue* Results[2] = {};
	const float* Heard[2] = {};
	bool bOk = I.Failed(I.Api->CreateTensorWithDataAsOrtValue(I.Memory, Loud.data(), Loud.size() * sizeof(float), Shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &Input)).empty();
	for (int M = 0; M < 2 && bOk; M++)
	{
		const char* InName = I.In[M].c_str();
		const char* OutName = I.Out[M].c_str();
		bOk = I.Failed(I.Api->Run(I.Sessions[M], nullptr, &InName, const_cast<const OrtValue* const*>(&Input), 1, &OutName, 1, &Results[M])).empty();
		void* Data = nullptr;
		bOk = bOk && I.Failed(I.Api->GetTensorMutableData(Results[M], &Data)).empty();
		Heard[M] = static_cast<const float*>(Data);
	}
	if (bOk)
	{
		std::vector<float> Sum(size_t(Rows * Hop + Size) * 2);
		for (int R = 0; R < Rows; R++)
		{
			const Complex* Row = &Spectra[size_t(R) * (Size / 2 + 1) * 2];
			std::fill(Work.begin(), Work.end(), Complex());
			float Last[2] = {};
			for (int K = 1; K < Size / 2; K++)
			{
				Complex Side[2];
				for (int C = 0; C < 2; C++)
				{
					float Share = Last[C];
					if (K < Bins)
					{
						const size_t At = size_t((C * Rows + R) * Bins + K);
						const float V = Heard[0][At] * Heard[0][At], U = Heard[1][At] * Heard[1][At];
						Share = (V + 5e-11f) / (V + U + 1e-10f);
						// Above what the model hears, carry on as at the top of it.
						if (K >= Bins - 64) Last[C] += Share / 64;
					}
					Side[C] = Row[K * 2 + C] * Share;
				}
				// Put both channels back into one transform. Running it forward on
				// the conjugate undoes the first.
				const Complex Both(Side[0].real() - Side[1].imag(), Side[0].imag() + Side[1].real());
				const Complex Mirror(Side[0].real() + Side[1].imag(), Side[1].real() - Side[0].imag());
				Work[size_t(K)] = std::conj(Both);
				Work[size_t(Size - K)] = std::conj(Mirror);
			}
			I.Transform.Run(Work);
			// Hann windows a quarter apart add up to 1.5 once squared.
			for (int K = 0; K < Size; K++)
			{
				const float G = Window[size_t(K)] * 32768.f / (Size * 1.5f);
				Sum[size_t(R * Hop + K) * 2] += Work[size_t(K)].real() * G;
				Sum[size_t(R * Hop + K) * 2 + 1] -= Work[size_t(K)].imag() * G;
			}
		}
		Out.assign(Sum.begin() + Lead * Hop * 2, Sum.begin() + Lead * Hop * 2 + Step * 2);
	}
	for (OrtValue* Each : Results) if (Each) I.Api->ReleaseValue(Each);
	if (Input) I.Api->ReleaseValue(Input);
	return bOk;
}
#else
struct Separator::FInside {};
Separator::Separator() {}
Separator::~Separator() = default;
std::unique_ptr<Separator> Separator::Open(void*, const std::vector<uint8_t>&, const std::vector<uint8_t>&, int, std::string& Error) { Error = "not built in"; return nullptr; }
bool Separator::Voice(const std::vector<int16_t>&, int64_t, std::vector<float>&) { return false; }
#endif
}
