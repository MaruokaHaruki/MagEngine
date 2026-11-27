/*********************************************************************
 * \file EditorDocument.h
 * \brief GPU実体を含まない編集文書と安定ID
 *********************************************************************/
#pragma once
#include "engine/math/structure/common/Transform.h"
#include "externals/json.hpp"
#include "engine/render/post_effect/PostEffectRegistry.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

///=============================================================================
/// 編集データ
namespace MagEngine {
	using EditorObjectId = uint64_t;
	enum class ColliderMode { None, Solid, Trigger, Automatic };
	/// @brief 位置・拡縮に追従するワールド軸平行のボックス。サイズと中心は拡縮前の単位。
	struct ObjectPhysics {
		ColliderMode collider = ColliderMode::Automatic;
		MagMath::Vector3 center{};
		MagMath::Vector3 size{1, 1, 1};
		bool gravity = false;
		std::array<bool, 3> lockPosition{};
		std::array<bool, 3> lockRotation{};
		bool operator==(const ObjectPhysics &) const = default;
	};
	nlohmann::json EncodeObjectPhysics(const ObjectPhysics &physics);
	ObjectPhysics DecodeObjectPhysics(const nlohmann::json &value);
	/// @brief 文書内の一つの配置を安定IDで識別し、型別設定を保持する。
	struct EditorObjectRecord {
		EditorObjectId id = 0;
		std::string name = "Object";
		std::string typeId = "object3d";
		std::string modelPath;
		MagMath::Transform transform{{1, 1, 1}, {}, {}}; // 回転はラジアン、座標はエンジン座標系
		bool visible = true;
		std::vector<std::string> tags;
		ObjectPhysics physics;
		nlohmann::json settings = nlohmann::json::object();
	};
	/// @brief 保存・生成で共通のタグと物理設定を検証する。
	bool ValidateObjectOptions(const EditorObjectRecord &object, std::string &error);
	/// @brief シーンの配置、ID発行位置、カメラ姿勢を保存可能な値として保持する。
	struct EditorDocument {
		std::vector<EditorObjectRecord> objects;
		EditorObjectId nextId = 1;
		MagMath::Transform camera{{1, 1, 1}, {}, {0, 5, -20}};
		std::vector<PostEffectEntry> postEffects; ///< 上から順に掛ける画面効果（バージョン 3 で保存）
	};
	///--------------------------------------------------------------
	/// 文書操作
	/// @brief 新しいIDで追加。ID枯渇時は変更せず0を返す
	EditorObjectId AddObject(EditorDocument &document, EditorObjectRecord record);
	/// @brief 文書が所有する対象。削除・vector更新まで有効。不在時nullptr
	EditorObjectRecord *FindObject(EditorDocument &document, EditorObjectId id);
	const EditorObjectRecord *FindObject(const EditorDocument &document, EditorObjectId id);
	/// @brief 削除された配置を参照している画像をルートに戻す。
	void ClearImageParent(EditorDocument &document, EditorObjectId removed);
	/// @brief ID、姿勢、設定を検証する。失敗理由を error へ返す。
	bool ValidateDocument(const EditorDocument &document, std::string &error, bool checkReferences = true);
	/// @brief 描画へ渡せる有限の姿勢か検査する。スケールは各軸が正。
	bool IsValidEditorTransform(const MagMath::Transform &transform);
	/// @brief 姿勢以外の保存値が一致するか調べる。IDが変われば別の配置として扱う。
	bool EqualObjectConfiguration(const EditorObjectRecord &left, const EditorObjectRecord &right);
	/// @brief dirty判定と履歴用の値比較。ID発行の高水位は比較しない
	bool EqualDocument(const EditorDocument &left, const EditorDocument &right);
}
