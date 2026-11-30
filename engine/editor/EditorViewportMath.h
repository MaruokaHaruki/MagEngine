/*********************************************************************
 * \file EditorViewportMath.h
 * \brief DPI適用後の画像座標とワールド座標の選択計算
 *********************************************************************/
#pragma once
#include "engine/scene/SceneTransform.h"
#include "engine/scene/SceneDocument.h"
#include "engine/math/structure/common/Vector2.h"
#include <optional>
#include <utility>
#include "engine/math/structure/common/Matrix4x4.h"
namespace MagEngine {
	/// @brief 画像表示領域とレンダー解像度を、フレームの入力可否と合わせて保持する。
	struct EditorViewportInputState {
		ViewportRect imageRect;
		MagMath::Vector2 renderSize{1280, 720};
		bool focused = false;
		bool allowInput = false;
	};
	/// @brief 画像外・入力遮断・無効サイズでは中立値。座標はレンダーピクセル単位
	MagMath::Vector2 MapViewportPosition(MagMath::Vector2 point, const EditorViewportInputState &state);
	MagMath::Vector2 MapViewportDelta(MagMath::Vector2 delta, const EditorViewportInputState &state);
	/// @brief 描画フレームの行列でワールド位置を画像内の画面座標へ変換する。
	std::optional<MagMath::Vector2> ProjectViewportPoint(MagMath::Vector3 point, const ViewportRect &rect, const MagMath::Matrix4x4 &viewProjection);
	/// @brief DirectXの奥行き範囲と画像の側面で線分を切り取り、見えている区間を画像座標で返す。
	std::optional<std::pair<MagMath::Vector2, MagMath::Vector2>> ProjectViewportSegment(MagMath::Vector3 first, MagMath::Vector3 second,
		const ViewportRect &rect, const MagMath::Matrix4x4 &viewProjection);
	/// @brief 選択判定を行うためのワールド座標の始点と方向。
	struct EditorRay { MagMath::Vector3 origin; MagMath::Vector3 direction; };
	/// @brief シーン画像を縦横比を保って収めた領域を返す
	ViewportRect FitViewport(ViewportRect available, float aspect);
	/// @brief 画像外・無効な領域はnullopt。camera回転とfovはラジアン
	std::optional<EditorRay> ScreenToViewportRay(MagMath::Vector2 point, const ViewportRect &rect, const MagMath::Matrix4x4 &viewProjection);
	/// @brief ローカル境界をTransformして交差する正の距離。非交差はnullopt
	std::optional<float> IntersectObjectBounds(const EditorRay &ray, const ObjectBounds &bounds, const MagMath::Transform &transform);
	/// @brief 階層を合成した行列で境界を判定する。戻り値は元のワールドレイに対する距離。
	std::optional<float> IntersectObjectBounds(const EditorRay &ray, const ObjectBounds &bounds, const MagMath::Matrix4x4 &world);
}
