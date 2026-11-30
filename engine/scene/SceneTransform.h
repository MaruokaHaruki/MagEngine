/*********************************************************************
 * \file SceneTransform.h
 * \brief 空間画像の親子座標と画面固定画像の配置
 *********************************************************************/
#pragma once
#include "engine/scene/SceneDocument.h"
#include "Matrix4x4.h"
#include "engine/math/structure/common/Vector2.h"

namespace MagEngine {
	/// @brief 画面座標上の矩形（ピクセル）。ImGui の画像領域とレンダー解像度の両方で使う。
	struct ViewportRect {
		float x = 0;
		float y = 0;
		float width = 0;
		float height = 0;
	};
	/// @brief 画面画像の中心アンカーを投影用の論理キャンバスから指定画像領域へ変換する。描画と選択で共有する
	ViewportRect GetScreenSpriteRect(const SceneObjectRecord &record, MagMath::Vector2 canvasSize, const ViewportRect &target);
	/// @brief 親の姿勢を合成した画像の描画・選択用行列を返す。ビルボードの向きは描画カメラに従う。
	/// @note 空間画像にのみ使用する。画面UIの位置はGetScreenSpriteRectで求める。
	MagMath::Matrix4x4 GetSpatialSpriteWorld(const SceneObjectRecord &record, const SceneDocument &document,
		const MagMath::Matrix4x4 &cameraWorld);
	/// @brief カメラに依存しないワールド姿勢。
	MagMath::Matrix4x4 SpatialSpriteWorldPose(const SceneObjectRecord &record, const SceneDocument &document);
	/// @brief 親に対して保存する位置差分をワールド方向へ変換する。
	MagMath::Vector3 SpatialSpriteWorldDelta(const SceneObjectRecord &record, const SceneDocument &document, MagMath::Vector3 localDelta);
	/// @brief ワールド方向の位置差分を保存座標へ戻す。
	MagMath::Vector3 SpatialSpriteLocalDelta(const SceneObjectRecord &record, const SceneDocument &document, MagMath::Vector3 worldDelta);
}
