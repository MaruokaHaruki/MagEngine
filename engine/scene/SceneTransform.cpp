/*********************************************************************
 * \file SceneTransform.cpp
 * \brief 空間画像の座標変換
 *********************************************************************/
#include "SceneTransform.h"
#include "engine/math/operations/AffineTransformations.h"
#include <DirectXMath.h>
#include <array>
#include <cmath>

namespace MagEngine {
	///=============================================================================
	/// 空間画像の親子変換
	/// @brief 空間画像の親階層だけを解決し、描画とギズモ移動の逆変換で共有する。
	static MagMath::Matrix4x4 SpatialSpriteParent(const SceneObjectRecord &record, const SceneDocument &document) {
		auto world = MagMath::MakeAffineMatrix({1, 1, 1}, {}, {});
		auto parent = record.settings.value("parent", SceneObjectId{0});
		// 編集途中の文書でも、循環や存在しない親で入力処理が停止しないようにする。
		for (size_t depth = 0; parent && depth < document.objects.size(); ++depth) {
			const auto *object = FindObject(document, parent);
			if (!object) { break; }
			const auto &pose = object->transform;
			world = MagMath::Multiply4x4(world, MagMath::MakeAffineMatrix(pose.scale, pose.rotate, pose.translate));
			parent = object->typeId == "sprite" && object->settings.value("mode", 0) != 0
				? object->settings.value("parent", SceneObjectId{0}) : 0;
		}
		return world;
	}
	MagMath::Matrix4x4 SpatialSpriteWorldPose(const SceneObjectRecord &record, const SceneDocument &document) {
		const auto &pose = record.transform;
		return MagMath::Multiply4x4(MagMath::MakeAffineMatrix(pose.scale, pose.rotate, pose.translate), SpatialSpriteParent(record, document));
	}

	MagMath::Vector3 SpatialSpriteWorldDelta(const SceneObjectRecord &record, const SceneDocument &document, MagMath::Vector3 localDelta) {
		const auto &m = SpatialSpriteParent(record, document).m;
		return {
			localDelta.x * m[0][0] + localDelta.y * m[1][0] + localDelta.z * m[2][0],
			localDelta.x * m[0][1] + localDelta.y * m[1][1] + localDelta.z * m[2][1],
			localDelta.x * m[0][2] + localDelta.y * m[1][2] + localDelta.z * m[2][2]};
	}

	MagMath::Vector3 SpatialSpriteLocalDelta(const SceneObjectRecord &record, const SceneDocument &document, MagMath::Vector3 worldDelta) {
		using namespace DirectX;
		XMVECTOR determinant;
		const auto &m = SpatialSpriteParent(record, document).m;
		const auto matrix = XMMatrixSet(m[0][0], m[0][1], m[0][2], m[0][3],
			m[1][0], m[1][1], m[1][2], m[1][3], m[2][0], m[2][1], m[2][2], m[2][3],
			m[3][0], m[3][1], m[3][2], m[3][3]);
		const auto inverse = XMMatrixInverse(&determinant, matrix);
		const float det = XMVectorGetX(determinant);
		if (!std::isfinite(det) || det == 0) { return {}; }
		XMFLOAT3 local;
		XMStoreFloat3(&local, XMVector3TransformNormal(XMVectorSet(worldDelta.x, worldDelta.y, worldDelta.z, 0), inverse));
		return {local.x, local.y, local.z};
	}

	ViewportRect GetScreenSpriteRect(const SceneObjectRecord &record, MagMath::Vector2 canvasSize, const ViewportRect &target) {
		if (canvasSize.x <= 0 || canvasSize.y <= 0) { return {}; }
		const auto anchor = record.settings.value("anchor", std::array<float, 2>{0.5f, 0.5f});
		const auto offset = record.settings.value("offset", std::array<float, 2>{});
		const auto size = record.settings.value("screenSize", std::array<float, 2>{128, 128});
		const float scaleX = target.width / canvasSize.x;
		const float scaleY = target.height / canvasSize.y;
		const float x = target.x + anchor[0] * target.width + (offset[0] - size[0] * 0.5f) * scaleX;
		const float y = target.y + anchor[1] * target.height + (offset[1] - size[1] * 0.5f) * scaleY;
		return {x, y, size[0] * scaleX, size[1] * scaleY};
	}

	MagMath::Matrix4x4 GetSpatialSpriteWorld(const SceneObjectRecord &record, const SceneDocument &document,
		const MagMath::Matrix4x4 &cameraWorld) {
		auto world = SpatialSpriteWorldPose(record, document);
		if (record.settings.value("mode", 0) == 2) {
			// 親による位置と各軸の長さを保持し、表示面の向きだけ描画カメラへ合わせる。
			for (size_t i = 0; i < 3; ++i) {
				const float size = MagMath::Length({world.m[i][0], world.m[i][1], world.m[i][2]});
				const auto axis = MagMath::Normalize({cameraWorld.m[i][0], cameraWorld.m[i][1], cameraWorld.m[i][2]});
				world.m[i][0] = axis.x * size;
				world.m[i][1] = axis.y * size;
				world.m[i][2] = axis.z * size;
			}
		}
		return world;
	}
}
