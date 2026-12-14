/*********************************************************************
 * \file   Renderer.h
 * \brief  RenderPassの所有と実行を担当するクラス
 *********************************************************************/
#pragma once

#include <cstdint>
#include <memory>
#include <functional>
#include <string_view>
#include <vector>

#include "IRenderPass.h"
#include "RenderBarrierRecorder.h"
#include "RenderGraph.h"
#include "RenderTransitionExecutor.h"

namespace MagEngine {
	class CloudSetup;
	class Object3dSetup;
	class ParticleSetup;
	class DirectXCore;
	class LineManager;
	class PostEffectManager;
	class SkyboxSetup;
	class SpriteSetup;
	class TextureManager;
	class TrailEffectSetup;
	struct RenderContext;
	class RenderWorld;

	enum class RenderPassId : uint8_t {
		Skybox,
		Opaque,
		Cloud,
		Trail,
		Sprite,
		Particle,
		Line,
		HudLine,
		Text,
		PostEffect,
		/// 作品専用のパスは FirstCustom 以降の値を使う（static_cast<RenderPassId>(static_cast<uint8_t>(RenderPassId::FirstCustom) + n)）。
		FirstCustom = 64,
	};

	enum class RenderPhase : uint8_t {
		Scene,
		Overlay,
		PostOverlay,
		PostProcess,
	};

	/// @brief レンダラーが所有するパスと、その実行位置および論理リソースの使用条件。
	struct RenderPassEntry {
		RenderPassId id;
		RenderPhase phase;
		int32_t order = 0;
		bool enabled = true;
		std::vector<RenderPassResourceUsage> resourceUsages;
		std::unique_ptr<IRenderPass> pass;
	};

	std::string_view ToString(RenderPassId passId);
	std::string_view ToString(RenderPhase phase);

	/// @brief 描画フェーズごとのパス実行とフレーム内のリソース遷移を管理する。
	class Renderer {
	public:
		/// @param addPasses 組み込みパスの後、依存関係の構築前に呼ぶ。作品専用のパスを AddPass で足す。空なら何もしない
		void Initialize(SkyboxSetup &skyboxSetup, Object3dSetup &object3dSetup, CloudSetup &cloudSetup, TrailEffectSetup &trailEffectSetup,
			SpriteSetup &spriteSetup, ParticleSetup &particleSetup, LineManager &lineManager, DirectXCore &dxCore,
			PostEffectManager &postEffectManager, TextureManager &textureManager, const std::function<void(Renderer &)> &addPasses = {});
		void BeginFrameBarrierRecording();
		void ValidateFrameBarriers() const;
		void ReportSmokeTestDiagnostics() const;
		void ExecutePhase(RenderPhase phase, RenderContext &renderContext, const RenderWorld &renderWorld);
		/// @brief パスを登録する。ID の重複、同じフェーズ・順序の重複、資源の重複宣言、空のパスは std::invalid_argument
		/// @note Initialize の addPasses の中で呼ぶ。依存関係は Initialize の最後に一度だけ構築する。
		void AddPass(RenderPassEntry entry);
		/// @brief 実行順（フェーズ・順序）に並んだ登録済みパス。Renderer の寿命まで有効
		const std::vector<RenderPassEntry> &GetPasses() const { return renderPasses_; }
		/// @brief 確認用にパスの実行を切り替える（Debug の描画パス確認パネル用）
		/// @return 未登録の ID、または PostProcess のパス（BackBuffer への遷移と合成を担うため止められない）なら false
		bool SetPassEnabled(RenderPassId id, bool enabled);
		const RenderGraph &GetRenderGraph() const {
			return renderGraph_;
		}
		const std::vector<RenderPassDependency> &GetPassDependencies() const {
			return renderGraph_.GetDependencies();
		}

	private:
		void SortPasses();

		// NOTE: Pass構成を一元管理し、実行位置と順序を登録情報だけで決定する。
		std::vector<RenderPassEntry> renderPasses_;
		RenderGraph renderGraph_;
		RenderBarrierRecorder renderBarrierRecorder_{renderGraph_};
		std::unique_ptr<RenderTransitionExecutor> renderTransitionExecutor_;
	};
}
