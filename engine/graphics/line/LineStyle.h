/*********************************************************************
 * \file   LineStyle.h
 * \brief  Line描画の見た目と描画先をまとめる軽量設定
 *********************************************************************/
#pragma once

#include "LineRenderMode.h"
#include "MagMath.h"

namespace MagEngine {
	/// @brief 線の描画モードと外観を指定する。
	struct LineStyle {
		LineRenderMode mode = LineRenderMode::World;
		MagMath::Vector4 color{1.0f, 1.0f, 1.0f, 1.0f};
		float thickness = 0.01f;
		bool dashed = false;
		float dashLength = 8.0f;
		float gapLength = 4.0f;
	};
}
