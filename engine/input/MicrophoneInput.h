/*********************************************************************
 * \file MicrophoneInput.h
 * \brief 既定の録音機器（マイク）の音量と声らしさを毎フレーム求める入力（旧 MagVoiceBridge）
 *********************************************************************/
#pragma once
#include <audioclient.h>
#include <cstdint>
#include <mmdeviceapi.h>
#include <span>
#include <string>
#include <vector>
#include <wrl/client.h>

namespace MagEngine {
	/// @brief マイクの解析値。音量は振幅 0〜1、dB は 20log10(振幅)（無音は kSilenceDb）。
	struct MicrophoneLevels {
		float rms = 0.0f;
		float rmsDb = -80.0f;
		float peak = 0.0f;
		float peakDb = -80.0f;
		float smoothedDb = -80.0f; // Update ごとの指数移動平均（フレーム数に依存する）
		float zeroCrossingRate = 0.0f; // 隣り合うサンプルで符号が変わる割合 0〜1。声は低く、雑音は高い
		bool voiceDetected = false; // ノイズフロアと音量の閾値を超え、ゼロクロス率が閾値未満
	};

	/// @brief 解析の調整値。
	struct MicrophoneSettings {
		float smoothing = 0.4f; // 0〜1。大きいほど新しい値に速く追従する
		float noiseFloorDb = -50.0f; // これ未満は声と判定しない
		float voiceThresholdDb = -40.0f; // 声と判定する最小の音量
		float zeroCrossingThreshold = 0.25f; // 声と判定するゼロクロス率の上限
	};

	/// @brief WASAPI の共有モードで既定の録音機器から 32bit float・モノラルで取り込み、直近の窓で解析する。
	/// @note 所有者は MagFramework。COM は WinApp が初期化済みであること。機器は Start を呼ぶまで開かない
	///       （マイクのない環境や許可のない環境でも起動できるように）。メインスレッドからだけ使う。
	class MicrophoneInput {
	public:
		static constexpr float kSilenceDb = -80.0f;
		static constexpr size_t kAnalysisWindow = 2048; // 解析に使う直近のサンプル数（48kHz で約 43ms）

		MicrophoneInput() = default;
		~MicrophoneInput() { Stop(); }
		MicrophoneInput(const MicrophoneInput &) = delete;
		MicrophoneInput &operator=(const MicrophoneInput &) = delete;

		/// @brief 既定の録音機器を開いて取り込みを始める。取り込み中なら何もしない
		/// @return 失敗したら false と理由（機器なし・許可なし・HRESULT）。状態は停止のまま
		bool Start(std::string &error);
		/// @brief 取り込みを止めて機器を閉じる。解析値は無音に戻す
		void Stop();
		bool IsCapturing() const { return captureClient_ != nullptr; }
		/// @brief 溜まったパケットをすべて読み、解析値を更新する。Framework が 1 フレームに 1 回呼ぶ
		void Update();

		const MicrophoneLevels &GetLevels() const { return levels_; }
		const MicrophoneSettings &GetSettings() const { return settings_; }
		/// @brief 調整値を設定する。範囲外は 0〜1 に丸める（smoothing・zeroCrossingThreshold）
		void SetSettings(const MicrophoneSettings &settings);
		/// @brief 取り込みのサンプリングレート（Hz）。停止中は 0
		uint32_t GetSampleRate() const { return sampleRate_; }

		/// @brief モノラルのサンプル列を解析する（GPU・機器に依存しない。回帰でも使う）
		/// @param previousSmoothedDb 前回の smoothedDb
		static MicrophoneLevels Analyze(std::span<const float> samples, const MicrophoneSettings &settings, float previousSmoothedDb);

	private:
		Microsoft::WRL::ComPtr<IAudioClient> audioClient_;
		Microsoft::WRL::ComPtr<IAudioCaptureClient> captureClient_;
		std::vector<float> samples_; // 直近のサンプル。kAnalysisWindow の 2 倍を超えたら前を捨てる
		MicrophoneLevels levels_;
		MicrophoneSettings settings_;
		uint32_t sampleRate_ = 0;
	};
}
