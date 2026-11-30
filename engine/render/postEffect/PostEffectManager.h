/*********************************************************************
 * \file   PostEffectManager.h
 * \brief  画面効果の登録・適用リストの実行・中間画像の状態遷移を管理する
 *********************************************************************/
#pragma once
#include "PostEffectRegistry.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <d3d12.h>
#include <string>
#include <utility>
#include <vector>
#include <wrl.h>

namespace MagEngine {
	class DirectXCore;
	class TextureManager;

	///=============================================================================
	/// 画面効果の実行
	/// @brief 登録済みの画面効果を、適用リストの順に何段でも掛ける。
	/// @details 全効果で共通のルートシグネチャ（t0: 入力画像、b0: 調整値、s0: 線形サンプラー）を使う。
	///          新しい効果は PostEffectDescriptor を Register するだけで、エディター・保存・検証に載る。
	class PostEffectManager {
	public:
		///--------------------------------------------------------------
		/// 診断用の型
		enum class PostEffectResourceSlot : uint8_t {
			Ping,
			Pong,
		};

		enum class PostEffectStage : uint8_t {
			BeforeEffect,
			AfterEffect,
		};

		/// @brief ポストエフェクト内で計画または記録された中間画像の状態遷移。
		struct PostEffectResourceTransition {
			PostEffectResourceSlot slot = PostEffectResourceSlot::Ping;
			D3D12_RESOURCE_STATES beforeState = D3D12_RESOURCE_STATE_COMMON;
			D3D12_RESOURCE_STATES afterState = D3D12_RESOURCE_STATE_COMMON;
			PostEffectStage stage = PostEffectStage::BeforeEffect;
			uint32_t sequence = 0;
			uint32_t resourceIndex = 0;
		};

		enum class PostEffectTransitionMismatchReason : uint8_t {
			MissingRecordedTransition,
			UnexpectedRecordedTransition,
			SlotMismatch,
			BeforeStateMismatch,
			AfterStateMismatch,
			StageMismatch,
			SequenceMismatch,
		};

		/// @brief 計画した状態遷移と実際の記録の差、および検出した理由。
		struct PostEffectTransitionMismatch {
			PostEffectTransitionMismatchReason reason = PostEffectTransitionMismatchReason::MissingRecordedTransition;
			PostEffectResourceTransition expected{};
			PostEffectResourceTransition actual{};
		};

		/// @brief ポストエフェクトの遷移計画と実行記録を比較した結果。
		struct PostEffectTransitionComparisonResult {
			bool isMatch = true;
			size_t plannedCount = 0;
			size_t recordedCount = 0;
			std::vector<PostEffectTransitionMismatch> mismatches;
		};

		///--------------------------------------------------------------
		/// 初期化
		/// @brief 共通ルートシグネチャと調整値バッファを作り、同梱の効果を登録する
		/// @param dxCore 非所有。PostEffectManager より長く生存する
		/// @note 同梱効果のシェーダーが壊れていても起動は続け、その効果だけ登録しない（理由はログへ出す）。
		void Initialize(DirectXCore *dxCore);

		///--------------------------------------------------------------
		/// 登録
		/// @brief パイプラインを生成してから登録簿へ加える。コンパイル失敗・重複 ID では登録せず false
		bool Register(PostEffectDescriptor descriptor, std::string &error);
		/// @brief 登録済みの全効果のシェーダーを再コンパイルして PSO を作り直す（Debug の「シェーダー再読込」用）
		/// @param errors 失敗した効果ごとに 1 行追記する。失敗した効果は直前の PSO を使い続ける
		/// @note GPU 待機後、描画コマンドの記録前に呼ぶ。
		void ReloadPipelines(std::string &errors);
		/// @brief エディターの候補表示と文書の検証に使う。Manager の寿命まで有効
		const PostEffectRegistry &GetRegistry() const { return registry_; }

		///--------------------------------------------------------------
		/// 適用
		/// @brief 今フレームに掛ける段を設定する。無効な段と未登録の ID は飛ばす
		/// @note 毎フレーム、描画登録の段階で呼ぶ。内部の配列を再利用し、値は呼び出し時点で複製する。
		void SetStack(const std::vector<PostEffectEntry> &entries);
		/// @brief 設定済みの段を順に掛け、最終段を BackBuffer へ書く。0 段ならシーン画像をそのまま写す
		/// @note PostEffectRenderPass から DirectXCore::BeginPresentRenderTarget の直後に呼ぶ。
		void ApplyEffects(TextureManager &textureManager);
		/// @brief 直近の SetStack で実際に掛ける段数
		size_t GetActiveEffectCount() const { return active_.size(); }
		/// @brief true なら最終段を BackBuffer ではなく中間 RT へ書く。エディターのビューポートに効果後の画像を出すため
		/// @note ImGui の画面が BackBuffer を覆う構成（Debug）で有効にする。
		void SetOutputToTexture(bool enabled) { outputToTexture_ = enabled; }
		bool IsOutputToTexture() const { return outputToTexture_; }
		/// @brief 効果を掛け終えた画像が入っている中間 RT の番号（0 か 1）。0 段ならシーン画像の番号
		/// @note 直近の ApplyEffects の結果。段数の偶奇が変わったフレームでは、その前に読んだ値は 1 フレーム古い。
		uint32_t GetOutputIndex() const { return outputIndex_; }

		///--------------------------------------------------------------
		/// 診断
		const std::vector<PostEffectResourceTransition> &GetResourceTransitions() const {
			return resourceTransitions_;
		}

		const std::vector<PostEffectResourceTransition> &GetResourceTransitionPlan() const {
			return resourceTransitionPlan_;
		}

		[[nodiscard]]
		std::vector<PostEffectResourceTransition> BuildResourceTransitionPlan() const;

		[[nodiscard]]
		/// @param finalToTexture true なら最終段も中間 RT へ書く（エディター表示用）。その遷移も計画に含める
		std::vector<PostEffectResourceTransition> BuildResourceTransitionPlan(uint32_t enabledEffectCount, uint32_t initialInputIndex, bool finalToTexture = false) const;

		[[nodiscard]]
		PostEffectTransitionComparisonResult CompareResourceTransitionPlanWithRecordedTransitions() const;

		[[nodiscard]]
		PostEffectTransitionComparisonResult CompareResourceTransitionPlanWithRecordedTransitions(
			const std::vector<PostEffectResourceTransition> &plan,
			const std::vector<PostEffectResourceTransition> &recordedTransitions) const;

		/// @brief 段 index に書いた調整値。制作回帰で書き込み先を確認する（本番の経路から呼ばない）
		const PostEffectParamBlock *GetWrittenParamsForTesting(size_t index) const;

	private:
		///--------------------------------------------------------------
		/// 内部処理
		/// @brief 段 index の調整値を定数バッファへ書き、その GPU アドレスを返す
		D3D12_GPU_VIRTUAL_ADDRESS WriteParams(size_t index, const PostEffectParamBlock &params);

		/// @brief 中間 RT をクリアして描画先にする
		void SwitchRenderTarget(uint32_t index);

		void TransitionPostEffectResource(
			PostEffectResourceSlot slot,
			PostEffectStage stage,
			uint32_t index,
			D3D12_RESOURCE_STATES beforeState,
			D3D12_RESOURCE_STATES afterState);

		[[nodiscard]]
		static PostEffectResourceSlot ToResourceSlot(uint32_t index);

		///--------------------------------------------------------------
		/// 内部状態
		/// @brief 今フレームに掛ける 1 段。pipeline は pipelines_ が所有する
		struct ActiveEffect {
			ID3D12PipelineState *pipeline = nullptr;
			PostEffectParamBlock params{};
		};

		// NOTE: 定数バッファは 256 バイト境界で段ごとに区切る（D3D12 の CBV 配置要件）。
		static constexpr size_t kParamStride = 256;
		static_assert(sizeof(PostEffectParamBlock) == 128 && sizeof(PostEffectParamBlock) <= kParamStride);

		DirectXCore *dxCore_ = nullptr; // 非所有。Initialize で受け取り、Manager より長く生存する
		PostEffectRegistry registry_;
		std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> pipelines_; // registry_.All() と同じ並び
		Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
		// WARNING: 単一の書込み領域を毎フレーム上書きする。DirectXCore::EndFrame の同フレーム Fence 待機が前提。
		Microsoft::WRL::ComPtr<ID3D12Resource> paramBuffer_;
		uint8_t *mappedParams_ = nullptr; // paramBuffer_ の永続マップ先。paramBuffer_ と同じ寿命
		std::vector<ActiveEffect> active_;
		bool outputToTexture_ = false;
		uint32_t outputIndex_ = 0;

		std::vector<PostEffectResourceTransition> resourceTransitionPlan_;
		std::vector<PostEffectResourceTransition> resourceTransitions_;
	};

	inline PostEffectManager::PostEffectResourceSlot PostEffectManager::ToResourceSlot(uint32_t index) {
		return index == 0 ? PostEffectResourceSlot::Ping : PostEffectResourceSlot::Pong;
	}

	inline std::vector<PostEffectManager::PostEffectResourceTransition> PostEffectManager::BuildResourceTransitionPlan(
		uint32_t enabledEffectCount, uint32_t initialInputIndex, bool finalToTexture) const {
		std::vector<PostEffectResourceTransition> plan;
		if (enabledEffectCount == 0 || (enabledEffectCount == 1 && !finalToTexture)) {
			return plan;
		}

		uint32_t inputIndex = initialInputIndex;
		uint32_t outputIndex = 1 - inputIndex;
		uint32_t sequence = 0;

		for (uint32_t i = 0; i < enabledEffectCount; ++i) {
			if (i < enabledEffectCount - 1 || finalToTexture) {
				// NOTE: 既存実装で実際に発行していた中間RTV化だけを計画化し、Source側の推測Barrierは増やさない。
				plan.push_back(PostEffectResourceTransition{
					ToResourceSlot(outputIndex),
					D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
					D3D12_RESOURCE_STATE_RENDER_TARGET,
					PostEffectStage::BeforeEffect,
					sequence++,
					outputIndex});
			}

			if (i < enabledEffectCount - 1 || finalToTexture) {
				// NOTE: 次段のSRV入力に戻す既存BarrierをPlanへ残し、Ping-Pong切替の検証根拠にする。
				plan.push_back(PostEffectResourceTransition{
					ToResourceSlot(outputIndex),
					D3D12_RESOURCE_STATE_RENDER_TARGET,
					D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
					PostEffectStage::AfterEffect,
					sequence++,
					outputIndex});
				std::swap(inputIndex, outputIndex);
			}
		}

		return plan;
	}

	inline PostEffectManager::PostEffectTransitionComparisonResult PostEffectManager::CompareResourceTransitionPlanWithRecordedTransitions(
		const std::vector<PostEffectResourceTransition> &plan,
		const std::vector<PostEffectResourceTransition> &recordedTransitions) const {
		PostEffectTransitionComparisonResult result{};
		result.plannedCount = plan.size();
		result.recordedCount = recordedTransitions.size();
		result.isMatch = plan.size() == recordedTransitions.size();

		const size_t maxCount = plan.size() > recordedTransitions.size() ? plan.size() : recordedTransitions.size();
		for (size_t i = 0; i < maxCount; ++i) {
			if (i >= recordedTransitions.size()) {
				result.mismatches.push_back(PostEffectTransitionMismatch{
					PostEffectTransitionMismatchReason::MissingRecordedTransition,
					plan[i],
					{}});
				result.isMatch = false;
				continue;
			}
			if (i >= plan.size()) {
				result.mismatches.push_back(PostEffectTransitionMismatch{
					PostEffectTransitionMismatchReason::UnexpectedRecordedTransition,
					{},
					recordedTransitions[i]});
				result.isMatch = false;
				continue;
			}

			const PostEffectResourceTransition &expected = plan[i];
			const PostEffectResourceTransition &actual = recordedTransitions[i];
			if (expected.slot != actual.slot) {
				result.mismatches.push_back(PostEffectTransitionMismatch{PostEffectTransitionMismatchReason::SlotMismatch, expected, actual});
			}
			if (expected.beforeState != actual.beforeState) {
				result.mismatches.push_back(PostEffectTransitionMismatch{PostEffectTransitionMismatchReason::BeforeStateMismatch, expected, actual});
			}
			if (expected.afterState != actual.afterState) {
				result.mismatches.push_back(PostEffectTransitionMismatch{PostEffectTransitionMismatchReason::AfterStateMismatch, expected, actual});
			}
			if (expected.stage != actual.stage) {
				result.mismatches.push_back(PostEffectTransitionMismatch{PostEffectTransitionMismatchReason::StageMismatch, expected, actual});
			}
			if (expected.sequence != actual.sequence) {
				result.mismatches.push_back(PostEffectTransitionMismatch{PostEffectTransitionMismatchReason::SequenceMismatch, expected, actual});
			}
		}

		result.isMatch = result.isMatch && result.mismatches.empty();
		return result;
	}
}
