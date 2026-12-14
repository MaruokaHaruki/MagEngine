/*********************************************************************
 * \file   ParticleRenderPass.h
 * \brief  Particle描画用RenderPass
 *********************************************************************/
#pragma once

#include "IRenderPass.h"

namespace MagEngine {
	class ParticleSetup;

	/// @brief 当該フレームに登録された粒子のインスタンス描画を実行する。
	class ParticleRenderPass final : public IRenderPass {
	public:
		explicit ParticleRenderPass(ParticleSetup &particleSetup);

		void Execute(RenderContext &renderContext, const RenderWorld &renderWorld) override;

	private:
		// NOTE: Setupの所有権はMagFrameworkにあるため、Passは描画状態の参照だけを保持する。
		ParticleSetup &particleSetup_;
	};
}
