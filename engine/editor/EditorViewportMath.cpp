/*********************************************************************
 * \file EditorViewportMath.cpp
 * \brief 画像の余白を除いた選択と逆変換による境界判定
 *********************************************************************/
#include "EditorViewportMath.h"
#include <DirectXMath.h>
#include "engine/math/operations/AffineTransformations.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
namespace MagEngine {
	// 画面座標とレンダー画像座標の変換
	ViewportRect FitViewport(ViewportRect r, float aspect) {
		if (r.width <= 0 || r.height <= 0 || !std::isfinite(aspect) || aspect <= 0) { return {}; }
		const float width = (std::min)(r.width, r.height * aspect); const float height = width / aspect;
		return {r.x + (r.width - width) * 0.5f, r.y + (r.height - height) * 0.5f, width, height};
	}
	MagMath::Vector2 MapViewportPosition(MagMath::Vector2 point, const EditorViewportInputState &s) {
		const auto &r = s.imageRect;
		if (!s.allowInput || r.width <= 0 || r.height <= 0 || s.renderSize.x <= 0 || s.renderSize.y <= 0 || point.x < r.x || point.y < r.y || point.x >= r.x + r.width || point.y >= r.y + r.height) { return {}; }
		return {(point.x - r.x) * s.renderSize.x / r.width - s.renderSize.x * 0.5f, (point.y - r.y) * s.renderSize.y / r.height - s.renderSize.y * 0.5f};
	}
	MagMath::Vector2 MapViewportDelta(MagMath::Vector2 delta, const EditorViewportInputState &s) {
		if (!s.allowInput || s.imageRect.width <= 0 || s.imageRect.height <= 0) { return {}; }
		return {delta.x * s.renderSize.x / s.imageRect.width, delta.y * s.renderSize.y / s.imageRect.height};
	}
	namespace {
		DirectX::XMMATRIX LoadMatrix(const MagMath::Matrix4x4 &matrix) {
			const auto &m = matrix.m;
			return DirectX::XMMatrixSet(m[0][0], m[0][1], m[0][2], m[0][3],
				m[1][0], m[1][1], m[1][2], m[1][3], m[2][0], m[2][1], m[2][2], m[2][3],
				m[3][0], m[3][1], m[3][2], m[3][3]);
		}

		DirectX::XMVECTOR ToClip(MagMath::Vector3 point, const DirectX::XMMATRIX &matrix) {
			return DirectX::XMVector4Transform(DirectX::XMVectorSet(point.x, point.y, point.z, 1), matrix);
		}

		MagMath::Vector2 ToViewport(const DirectX::XMFLOAT4 &clip, const ViewportRect &rect) {
			return {rect.x + (clip.x / clip.w + 1) * rect.width * 0.5f, rect.y + (1 - clip.y / clip.w) * rect.height * 0.5f};
		}

		/// @brief 空間画像の親階層だけを解決し、描画とギズモ移動の逆変換で共有する。
		MagMath::Matrix4x4 SpatialSpriteParent(const EditorObjectRecord &record, const EditorDocument &document) {
			auto world = MagMath::MakeAffineMatrix({1, 1, 1}, {}, {});
			auto parent = record.settings.value("parent", EditorObjectId{0});
			// 編集途中の文書でも、循環や存在しない親で入力処理が停止しないようにする。
			for (size_t depth = 0; parent && depth < document.objects.size(); ++depth) {
				const auto *object = FindObject(document, parent);
				if (!object) { break; }
				const auto &pose = object->transform;
				world = MagMath::Multiply4x4(world, MagMath::MakeAffineMatrix(pose.scale, pose.rotate, pose.translate));
				parent = object->typeId == "sprite" && object->settings.value("mode", 0) != 0
					? object->settings.value("parent", EditorObjectId{0}) : 0;
			}
			return world;
		}
	}

	std::optional<MagMath::Vector2> ProjectViewportPoint(MagMath::Vector3 point, const ViewportRect &r, const MagMath::Matrix4x4 &viewProjection) {
		using namespace DirectX;
		XMFLOAT4 clip;
		XMStoreFloat4(&clip, ToClip(point, LoadMatrix(viewProjection)));
		if (r.width <= 0 || r.height <= 0 || clip.w <= 0 || clip.z < 0 || clip.z > clip.w) { return {}; }
		return ToViewport(clip, r);
	}

	///=============================================================================
	/// 判定線の投影。近面をまたぐ辺を、透視除算の前に切り取る。
	std::optional<std::pair<MagMath::Vector2, MagMath::Vector2>> ProjectViewportSegment(MagMath::Vector3 first, MagMath::Vector3 second,
		const ViewportRect &rect, const MagMath::Matrix4x4 &viewProjection) {
		if (rect.width <= 0 || rect.height <= 0) { return {}; }
		using namespace DirectX;
		const auto matrix = LoadMatrix(viewProjection);
		const auto a = ToClip(first, matrix), b = ToClip(second, matrix);
		const auto distances = [](XMVECTOR point) {
			XMFLOAT4 p;
			XMStoreFloat4(&p, point);
			return std::array{p.w + p.x, p.w - p.x, p.w + p.y, p.w - p.y, p.z, p.w - p.z};
		};
		const auto start = distances(a), finish = distances(b);
		float enter = 0, exit = 1;
		for (size_t plane = 0; plane < start.size(); ++plane) {
			const float from = start[plane], to = finish[plane];
			if (!std::isfinite(from) || !std::isfinite(to) || (from < 0 && to < 0)) { return {}; }
			if (from < 0) { enter = (std::max)(enter, from / (from - to)); }
			else if (to < 0) { exit = (std::min)(exit, from / (from - to)); }
			if (enter > exit) { return {}; }
		}
		XMFLOAT4 clippedFirst, clippedSecond;
		XMStoreFloat4(&clippedFirst, XMVectorLerp(a, b, enter));
		XMStoreFloat4(&clippedSecond, XMVectorLerp(a, b, exit));
		if (clippedFirst.w <= 0 || clippedSecond.w <= 0) { return {}; }
		return std::pair{ToViewport(clippedFirst, rect), ToViewport(clippedSecond, rect)};
	}

	MagMath::Matrix4x4 GetSpatialSpriteWorld(const EditorObjectRecord &record, const EditorDocument &document,
		const MagMath::Matrix4x4 &cameraWorld) {
		const auto &t = record.transform;
		auto world = MagMath::Multiply4x4(MagMath::MakeAffineMatrix(t.scale, t.rotate, t.translate), SpatialSpriteParent(record, document));
		if (record.settings.value("mode", 0) == 2) {
			// 親による位置と各軸の長さを保持し、表示面の向きだけ描画カメラへ合わせる。
			for (size_t i = 0; i < 3; ++i) {
				const float size = MagMath::Length({world.m[i][0], world.m[i][1], world.m[i][2]});
				const auto axis = MagMath::Normalize({cameraWorld.m[i][0], cameraWorld.m[i][1], cameraWorld.m[i][2]});
				world.m[i][0] = axis.x * size; world.m[i][1] = axis.y * size; world.m[i][2] = axis.z * size;
			}
		}
		return world;
	}

	MagMath::Vector3 SpatialSpriteLocalDelta(const EditorObjectRecord &record, const EditorDocument &document, MagMath::Vector3 worldDelta) {
		using namespace DirectX;
		XMVECTOR determinant;
		const auto inverse = XMMatrixInverse(&determinant, LoadMatrix(SpatialSpriteParent(record, document)));
		const float det = XMVectorGetX(determinant);
		if (!std::isfinite(det) || det == 0) { return {}; }
		XMFLOAT3 local;
		XMStoreFloat3(&local, XMVector3TransformNormal(XMVectorSet(worldDelta.x, worldDelta.y, worldDelta.z, 0), inverse));
		return {local.x, local.y, local.z};
	}

	ViewportRect GetScreenSpriteRect(const EditorObjectRecord &record, MagMath::Vector2 canvasSize, const ViewportRect &target) {
		if (canvasSize.x <= 0 || canvasSize.y <= 0) { return {}; }
		const auto anchor = record.settings.value("anchor", std::array<float, 2>{0.5f, 0.5f});
		const auto offset = record.settings.value("offset", std::array<float, 2>{});
		const auto size = record.settings.value("screenSize", std::array<float, 2>{128, 128});
		const float scaleX = target.width / canvasSize.x, scaleY = target.height / canvasSize.y;
		return {target.x + anchor[0] * target.width + (offset[0] - size[0] * 0.5f) * scaleX,
			target.y + anchor[1] * target.height + (offset[1] - size[1] * 0.5f) * scaleY, size[0] * scaleX, size[1] * scaleY};
	}

	std::optional<EditorRay> ScreenToViewportRay(MagMath::Vector2 point, const ViewportRect &r, const MagMath::Matrix4x4 &viewProjection) {
		if (r.width <= 0 || r.height <= 0 || point.x < r.x || point.y < r.y || point.x >= r.x + r.width || point.y >= r.y + r.height) { return {}; }
		using namespace DirectX;
		const float x = 2 * (point.x - r.x) / r.width - 1;
		const float y = 1 - 2 * (point.y - r.y) / r.height;
		XMVECTOR determinant;
		const auto inverse = XMMatrixInverse(&determinant, LoadMatrix(viewProjection));
		const float det = XMVectorGetX(determinant);
		if (!std::isfinite(det) || det == 0) { return {}; }
		const auto nearPoint = XMVector3TransformCoord(XMVectorSet(x, y, 0, 1), inverse);
		const auto farPoint = XMVector3TransformCoord(XMVectorSet(x, y, 1, 1), inverse);
		XMFLOAT3 origin, direction;
		XMStoreFloat3(&origin, nearPoint);
		XMStoreFloat3(&direction, XMVector3Normalize(XMVectorSubtract(farPoint, nearPoint)));
		return EditorRay{{origin.x, origin.y, origin.z}, {direction.x, direction.y, direction.z}};
	}
	std::optional<float> IntersectEditorBounds(const EditorRay &ray, const EditorBounds &bounds, const MagMath::Transform &t) {
		if (t.scale.x <= 0 || t.scale.y <= 0 || t.scale.z <= 0) { return {}; }
		return IntersectEditorBounds(ray, bounds, MagMath::MakeAffineMatrix(t.scale, t.rotate, t.translate));
	}
	std::optional<float> IntersectEditorBounds(const EditorRay &ray, const EditorBounds &bounds, const MagMath::Matrix4x4 &world) {
		using namespace DirectX;
		XMVECTOR determinant;
		const auto inverse = XMMatrixInverse(&determinant, LoadMatrix(world));
		const float det = XMVectorGetX(determinant);
		if (!std::isfinite(det) || det == 0) { return {}; }
		XMFLOAT3 origin, direction;
		XMStoreFloat3(&origin, XMVector3TransformCoord(XMVectorSet(ray.origin.x, ray.origin.y, ray.origin.z, 1), inverse));
		XMStoreFloat3(&direction, XMVector3TransformNormal(XMVectorSet(ray.direction.x, ray.direction.y, ray.direction.z, 0), inverse));
		const float o[]{origin.x, origin.y, origin.z}, d[]{direction.x, direction.y, direction.z};
		const float low[]{bounds.min.x, bounds.min.y, bounds.min.z}, high[]{bounds.max.x, bounds.max.y, bounds.max.z};
		float enter = 0, exit = std::numeric_limits<float>::max();
		for (size_t axis = 0; axis < 3; ++axis) {
			if (std::abs(d[axis]) < 1e-7f) { if (o[axis] < low[axis] || o[axis] > high[axis]) { return {}; } continue; }
			float a = (low[axis] - o[axis]) / d[axis], b = (high[axis] - o[axis]) / d[axis]; if (a > b) { std::swap(a, b); }
			enter = (std::max)(enter, a); exit = (std::min)(exit, b); if (enter > exit) { return {}; }
		}
		return enter;
	}
}
