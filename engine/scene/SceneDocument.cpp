/*********************************************************************
 * \file SceneDocument.cpp
 * \brief 編集文書の整合性と値比較
 *********************************************************************/
#include "engine/scene/SceneDocument.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace MagEngine {
	namespace {
		bool Finite(const MagMath::Vector3 &value) { return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z); }
		bool EqualVector(const MagMath::Vector3 &a, const MagMath::Vector3 &b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
		bool EqualTransform(const MagMath::Transform &a, const MagMath::Transform &b) {
			return EqualVector(a.scale, b.scale) && EqualVector(a.rotate, b.rotate) && EqualVector(a.translate, b.translate);
		}
	}
	bool IsValidObjectTransform(const MagMath::Transform &value) {
		return Finite(value.translate) && Finite(value.rotate) && Finite(value.scale) &&
			value.scale.x > 0 && value.scale.y > 0 && value.scale.z > 0;
	}
	///=============================================================================
	/// 文書操作
	SceneObjectId AddObject(SceneDocument &document, SceneObjectRecord record) {
		if (document.nextId == 0 || document.nextId == std::numeric_limits<SceneObjectId>::max()) { return 0; }
		record.id = document.nextId;
		document.objects.push_back(std::move(record));
		return document.nextId++;
	}
	SceneObjectRecord *FindObject(SceneDocument &document, SceneObjectId id) {
		auto found = std::find_if(document.objects.begin(), document.objects.end(), [id](const auto &object) { return object.id == id; });
		return found == document.objects.end() ? nullptr : &*found;
	}
	const SceneObjectRecord *FindObject(const SceneDocument &document, SceneObjectId id) {
		auto found = std::find_if(document.objects.begin(), document.objects.end(), [id](const auto &object) { return object.id == id; });
		return found == document.objects.end() ? nullptr : &*found;
	}
	nlohmann::json EncodeObjectPhysics(const ObjectPhysics &physics) {
		const auto vector = [](const auto &v) { return nlohmann::json::array({v.x, v.y, v.z}); };
		return {{"collider", static_cast<int>(physics.collider)}, {"center", vector(physics.center)},
			{"size", vector(physics.size)}, {"gravity", physics.gravity},
			{"lockPosition", physics.lockPosition}, {"lockRotation", physics.lockRotation}};
	}
	ObjectPhysics DecodeObjectPhysics(const nlohmann::json &value) {
		const auto vector = [](const nlohmann::json &v) {
			if (!v.is_array() || v.size() != 3) { throw std::invalid_argument("判定のベクトルは3要素が必要です"); }
			return MagMath::Vector3{v.at(0).get<float>(), v.at(1).get<float>(), v.at(2).get<float>()};
		};
		const auto axes = [](const nlohmann::json &v) {
			if (!v.is_array() || v.size() != 3) { throw std::invalid_argument("固定軸は3要素が必要です"); }
			return v.get<std::array<bool, 3>>();
		};
		if (!value.at("collider").is_number_integer()) { throw std::invalid_argument("判定モードが不正です"); }
		const auto mode = value.at("collider").get<int64_t>();
		if (mode < 0 || mode > static_cast<int>(ColliderMode::Automatic)) { throw std::invalid_argument("判定モードが不正です"); }
		return {static_cast<ColliderMode>(mode), vector(value.at("center")), vector(value.at("size")),
			value.at("gravity").get<bool>(), axes(value.at("lockPosition")), axes(value.at("lockRotation"))};
	}
	bool ValidateObjectOptions(const SceneObjectRecord &object, std::string &error) {
		const auto &physics = object.physics;
		if (physics.collider < ColliderMode::None || physics.collider > ColliderMode::Automatic ||
			!Finite(physics.center) || !Finite(physics.size) ||
			physics.size.x <= 0 || physics.size.y <= 0 || physics.size.z <= 0) {
			error = object.name + ": 判定設定が不正です";
			return false;
		}
		std::unordered_set<std::string> tags;
		for (const auto &tag : object.tags) {
			if (tag.empty() || tag.find_first_of(" ,\t\r\n") != std::string::npos || !tags.insert(tag).second) {
				error = object.name + ": 空白、区切り文字、重複を含まないタグを指定してください";
				return false;
			}
		}
		return true;
	}
	void ClearImageParent(SceneDocument &document, SceneObjectId removed) {
		for (auto &object : document.objects) {
			if (object.typeId == "sprite" && object.settings.value("parent", SceneObjectId{0}) == removed) {
				object.settings.erase("parent");
			}
		}
	}

	bool ValidateDocument(const SceneDocument &document, std::string &error, bool checkReferences) {
		error.clear();
		if (!document.nextId || !IsValidObjectTransform(document.camera)) { error = "文書IDまたはカメラが不正です"; return false; }
		// NOTE: 登録済み ID と項目の範囲は PostEffectRegistry::Validate が見る。ここでは登録簿なしで分かる形だけを検査する。
		if (document.postEffects.size() > kMaxPostEffectStack) {
			error = "画面効果の段数が上限を超えています";
			return false;
		}
		for (const auto &effect : document.postEffects) {
			const bool finite = std::all_of(effect.params.begin(), effect.params.end(), [](const auto &param) {
				return std::all_of(param.second.begin(), param.second.end(), [](float value) { return std::isfinite(value); });
			});
			if (effect.id.empty() || !finite) {
				error = "画面効果の ID が空か、値が有限ではありません (" + effect.id + ")";
				return false;
			}
		}
		std::unordered_set<SceneObjectId> ids;
		for (const auto &object : document.objects) {
			if (!ValidateObjectOptions(object, error)) { return false; }
			const bool validId = object.id && object.id < document.nextId && ids.insert(object.id).second;
			const bool validShape = IsValidObjectTransform(object.transform) && object.settings.is_object() && !object.typeId.empty();
			if (!validId || !validShape) {
				error = object.name + ": ID、Transformまたは設定構造が不正です";
				return false;
			}
		}
		// NOTE: 型固有の値は ObjectTypeDescriptor::validate が見る。ここでは配置をまたぐ親参照だけを検査する
		//       （画像の親子は SceneTransform・World・描画が共有する文書全体の契約のため）。
		try {
			for (const auto &object : document.objects) {
				if (object.typeId != "sprite") { continue; }
				std::unordered_set<SceneObjectId> chain{object.id};
				auto parent = object.settings.value("parent", SceneObjectId{0});
				while (checkReferences && parent) {
					const auto *target = FindObject(document, parent);
					if (!target || !chain.insert(parent).second) {
						error = object.name + ": 画像の親が存在しないか循環しています";
						return false;
					}
					parent = target->typeId == "sprite" ? target->settings.value("parent", SceneObjectId{0}) : 0;
				}
			}
		} catch (const std::exception &e) {
			error = e.what(); return false;
		}
		return true;
	}
	bool EqualObjectConfiguration(const SceneObjectRecord &a, const SceneObjectRecord &b) {
		return a.id == b.id && a.name == b.name && a.typeId == b.typeId && a.modelPath == b.modelPath &&
			a.visible == b.visible && a.settings == b.settings && a.tags == b.tags && a.physics == b.physics;
	}
	bool EqualDocument(const SceneDocument &left, const SceneDocument &right) {
		if (!EqualTransform(left.camera, right.camera) || left.postEffects != right.postEffects || left.objects.size() != right.objects.size()) { return false; }
		for (size_t i = 0; i < left.objects.size(); ++i) {
			const auto &a = left.objects[i]; const auto &b = right.objects[i];
			if (!EqualObjectConfiguration(a, b) || !EqualTransform(a.transform, b.transform)) { return false; }
		}
		return true;
	}
}
