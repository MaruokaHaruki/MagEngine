/*********************************************************************
 * \file   IRenderPass.h
 * \brief  RenderPass共通インターフェース
 *********************************************************************/
#pragma once

namespace MagEngine {
	struct RenderContext;
	class RenderWorld;

	/// @brief 描画フェーズから呼び出されるパスの共通契約。描画対象の所有権は受け取らない。
	class IRenderPass {
	public:
		virtual ~IRenderPass() = default;
		virtual void Execute(RenderContext &renderContext, const RenderWorld &renderWorld) = 0;
	};
}
