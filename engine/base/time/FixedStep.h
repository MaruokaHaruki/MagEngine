#pragma once
#include <algorithm>
#include <cmath>

namespace MagEngine {
	///=============================================================================
	/// 描画フレームから固定更新を取り出す
	class FixedStep {
	public:
		static constexpr double kSeconds = 1.0 / 60.0;
		static constexpr int kMaxTicks = 4;

		/// @brief 秒を蓄積し、今回実行するtick数を返す。上限を超える整数tickは破棄する。
		int Advance(float seconds) {
			if (!std::isfinite(seconds) || seconds <= 0) { return 0; }
			const double elapsed = remainder_ + static_cast<double>(seconds);
			// float由来の丸め誤差だけを吸収する。
			const double available = std::floor((elapsed + 1e-8) / kSeconds);
			remainder_ = (std::max)(0.0, elapsed - available * kSeconds);
			return static_cast<int>((std::min)(available, static_cast<double>(kMaxTicks)));
		}

		void Reset() { remainder_ = 0; }

	private:
		double remainder_ = 0;
	};
}
