/*********************************************************************
 * \file SceneTransform.h
 * \brief 空間画像の親子座標
 *********************************************************************/
#pragma once
#include "engine/editor/EditorDocument.h"
#include "Matrix4x4.h"

namespace MagEngine {
	/// @brief カメラに依存しないワールド姿勢。
	MagMath::Matrix4x4 SpatialSpriteWorldPose(const EditorObjectRecord &record, const EditorDocument &document);
	/// @brief 親に対して保存する位置差分をワールド方向へ変換する。
	MagMath::Vector3 SpatialSpriteWorldDelta(const EditorObjectRecord &record, const EditorDocument &document, MagMath::Vector3 localDelta);
	/// @brief ワールド方向の位置差分を保存座標へ戻す。
	MagMath::Vector3 SpatialSpriteLocalDelta(const EditorObjectRecord &record, const EditorDocument &document, MagMath::Vector3 worldDelta);
}
