/*********************************************************************
 * \file MicrophoneInput.cpp
 * \brief WASAPI によるマイクの取り込みと音量・ゼロクロス率の解析
 *********************************************************************/
#define NOMINMAX
#include "MicrophoneInput.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <mmreg.h>
#pragma comment(lib, "Ole32.lib")

namespace MagEngine {
	namespace {
		float ToDb(float amplitude) {
			if (amplitude <= 0.0f) { return MicrophoneInput::kSilenceDb; }
			return (std::max)(MicrophoneInput::kSilenceDb, 20.0f * std::log10(amplitude));
		}

		std::string HresultError(const char *operation, HRESULT result) {
			return std::format("マイクを開けません（{}、HRESULT 0x{:08X}）", operation, static_cast<uint32_t>(result));
		}
	}

	///=============================================================================
	/// 開始と停止
	bool MicrophoneInput::Start(std::string &error) {
		if (IsCapturing()) { return true; }
		Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
		HRESULT result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
		if (FAILED(result)) {
			error = HresultError("機器の列挙", result);
			return false;
		}
		Microsoft::WRL::ComPtr<IMMDevice> device;
		result = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
		if (FAILED(result)) {
			error = result == E_NOTFOUND ? "録音機器が見つかりません" : HresultError("既定の録音機器", result);
			return false;
		}
		Microsoft::WRL::ComPtr<IAudioClient> client;
		result = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(client.GetAddressOf()));
		if (FAILED(result)) {
			error = HresultError("IAudioClient", result);
			return false;
		}
		WAVEFORMATEX *mix = nullptr;
		result = client->GetMixFormat(&mix);
		if (FAILED(result) || !mix || mix->nSamplesPerSec == 0) {
			CoTaskMemFree(mix);
			error = HresultError("形式の取得", FAILED(result) ? result : E_FAIL);
			return false;
		}
		const uint32_t sampleRate = mix->nSamplesPerSec;
		CoTaskMemFree(mix);

		// 機器の形式に合わせて変換する代わりに、WASAPI に 32bit float・モノラルへ変換させる。
		WAVEFORMATEX format{};
		format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
		format.nChannels = 1;
		format.nSamplesPerSec = sampleRate;
		format.wBitsPerSample = 32;
		format.nBlockAlign = sizeof(float);
		format.nAvgBytesPerSec = sampleRate * format.nBlockAlign;
		constexpr DWORD kStreamFlags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
		constexpr REFERENCE_TIME kBufferDuration = 10000000; // 1 秒（100ns 単位）。フレームが止まっても取りこぼしにくくする
		result = client->Initialize(AUDCLNT_SHAREMODE_SHARED, kStreamFlags, kBufferDuration, 0, &format, nullptr);
		if (FAILED(result)) {
			error = HresultError("ストリームの初期化", result);
			return false;
		}
		Microsoft::WRL::ComPtr<IAudioCaptureClient> capture;
		result = client->GetService(IID_PPV_ARGS(&capture));
		if (FAILED(result)) {
			error = HresultError("IAudioCaptureClient", result);
			return false;
		}
		result = client->Start();
		if (FAILED(result)) {
			error = HresultError("取り込みの開始", result);
			return false;
		}
		audioClient_ = std::move(client);
		captureClient_ = std::move(capture);
		sampleRate_ = sampleRate;
		samples_.clear();
		samples_.reserve(kAnalysisWindow * 2);
		levels_ = {};
		return true;
	}

	void MicrophoneInput::Stop() {
		if (audioClient_) { audioClient_->Stop(); }
		captureClient_.Reset();
		audioClient_.Reset();
		samples_.clear();
		levels_ = {};
		sampleRate_ = 0;
	}

	void MicrophoneInput::SetSettings(const MicrophoneSettings &settings) {
		settings_ = settings;
		settings_.smoothing = std::clamp(settings.smoothing, 0.0f, 1.0f);
		settings_.zeroCrossingThreshold = std::clamp(settings.zeroCrossingThreshold, 0.0f, 1.0f);
	}

	///=============================================================================
	/// 取り込みと解析
	void MicrophoneInput::Update() {
		if (!captureClient_) { return; }
		UINT32 packetFrames = 0;
		while (SUCCEEDED(captureClient_->GetNextPacketSize(&packetFrames)) && packetFrames > 0) {
			BYTE *data = nullptr;
			UINT32 frames = 0;
			DWORD flags = 0;
			if (FAILED(captureClient_->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) { break; }
			const auto *values = reinterpret_cast<const float *>(data);
			const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data;
			for (UINT32 i = 0; i < frames; ++i) {
				samples_.push_back(silent ? 0.0f : values[i]);
			}
			captureClient_->ReleaseBuffer(frames);
			if (samples_.size() > kAnalysisWindow * 2) {
				samples_.erase(samples_.begin(), samples_.end() - kAnalysisWindow);
			}
		}
		const size_t count = (std::min)(samples_.size(), kAnalysisWindow);
		const std::span<const float> window(samples_.data() + samples_.size() - count, count);
		levels_ = Analyze(window, settings_, levels_.smoothedDb);
	}

	MicrophoneLevels MicrophoneInput::Analyze(std::span<const float> samples, const MicrophoneSettings &settings, float previousSmoothedDb) {
		MicrophoneLevels levels;
		if (!samples.empty()) {
			float sumOfSquares = 0.0f;
			size_t crossings = 0;
			for (size_t i = 0; i < samples.size(); ++i) {
				const float sample = std::isfinite(samples[i]) ? samples[i] : 0.0f;
				sumOfSquares += sample * sample;
				levels.peak = (std::max)(levels.peak, std::abs(sample));
				const bool crossed = i > 0 && ((samples[i - 1] < 0.0f) != (sample < 0.0f));
				if (crossed) { ++crossings; }
			}
			levels.rms = std::sqrt(sumOfSquares / static_cast<float>(samples.size()));
			levels.zeroCrossingRate = samples.size() > 1 ? static_cast<float>(crossings) / static_cast<float>(samples.size() - 1) : 0.0f;
		}
		levels.rmsDb = ToDb(levels.rms);
		levels.peakDb = ToDb(levels.peak);
		levels.smoothedDb = previousSmoothedDb + (levels.rmsDb - previousSmoothedDb) * settings.smoothing;
		const bool loudEnough = levels.rmsDb >= settings.noiseFloorDb && levels.rmsDb > settings.voiceThresholdDb;
		levels.voiceDetected = loudEnough && levels.zeroCrossingRate < settings.zeroCrossingThreshold;
		return levels;
	}
}
