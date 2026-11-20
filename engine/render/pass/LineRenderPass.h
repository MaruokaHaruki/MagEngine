/*********************************************************************
 * \file   LineRenderPass.h
 * \brief  LineManagerに蓄積されたLine描画をRenderPassとして実行する
 *********************************************************************/
#pragma once

#include "IRenderPass.h"
#include "engine/graphics/line/LineRenderMode.h"

namespace MagEngine {
	class LineManager;

	/// @brief 指定の描画モードに属する線を描画するパス。
	class LineRenderPass final : public IRenderPass {
	public:
		explicit LineRenderPass(LineManager &lineManager, LineRenderMode renderMode);

		void Execute(RenderContext &renderContext, const RenderWorld &renderWorld) override;

	private:
		// NOTE: LineManagerの所有権はMagFrameworkに残し、Passは描画実行だけを担当する。
		LineManager &lineManager_;
		LineRenderMode renderMode_;
	};
}
