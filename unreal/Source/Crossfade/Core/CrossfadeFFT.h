#pragma once
#include <cmath>
#include <utility>
#include <vector>

namespace crossfade
{
class FFT
{
public:
	explicit FFT(int InSize) : Size(InSize), Cos(InSize / 2), Sin(InSize / 2), Order(InSize)
	{
		for (int I = 0; I < Size / 2; I++) { Cos[I] = std::cos(6.283185307179586 * I / Size); Sin[I] = -std::sin(6.283185307179586 * I / Size); }
		for (int I = 1; I < Size; I++) Order[I] = (Order[I >> 1] >> 1) | (I & 1 ? Size >> 1 : 0);
	}
	void Run(std::vector<double>& Re, std::vector<double>& Im) const
	{
		for (int I = 0; I < Size; I++)
			if (I < Order[I]) { std::swap(Re[I], Re[Order[I]]); std::swap(Im[I], Im[Order[I]]); }
		for (int Half = 1; Half < Size; Half *= 2)
		{
			const int Step = Size / (2 * Half);
			for (int K = 0; K < Half; K++)
			{
				const double C = Cos[K * Step], S = Sin[K * Step];
				for (int I = K; I < Size; I += 2 * Half)
				{
					const int J = I + Half;
					const double X = Re[J] * C - Im[J] * S, Y = Re[J] * S + Im[J] * C;
					Re[J] = Re[I] - X; Im[J] = Im[I] - Y;
					Re[I] += X; Im[I] += Y;
				}
			}
		}
	}
private:
	int Size;
	std::vector<double> Cos, Sin;
	std::vector<int> Order;
};
}
