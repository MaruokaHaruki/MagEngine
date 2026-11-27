/*********************************************************************
 * \file BuiltinEditorTypes.h
 * \brief エンジン同梱の配置型（3D モデル・画像・雲）の記述子
 *********************************************************************/
#pragma once
#include "engine/editor/EditorTypeRegistry.h"
#include <filesystem>

namespace MagEngine {
	struct EngineContext;

	///=============================================================================
	/// 同梱の配置型
	/// @param context 非所有。生成した記述子の create が参照するため、Registry より長く生存する
	/// @param projectRoot 資産の存在確認と一覧に使う制作ルート（絶対パス）
	EditorTypeDescriptor CreateObject3dEditorType(const EngineContext &context, const std::filesystem::path &projectRoot);
	EditorTypeDescriptor CreateSpriteEditorType(const EngineContext &context, const std::filesystem::path &projectRoot);
	EditorTypeDescriptor CreateCloudEditorType(const EngineContext &context);

	/// @brief resources 基準のモデル（model/foo.obj）を読み込み、モデル座標の外接箱を返す
	/// @note 当たり判定の自動箱と選択用の境界で同じ値を使う。読み込めなければ資産パス付きの例外。
	EditorBounds LoadModelBounds(const EngineContext &context, const std::string &modelPath);

	/// @brief 同梱の型を「描画形式」の並び（3D モデル→画像→雲）で登録する
	/// @return 型 ID の重複などで登録できなければ false
	bool RegisterBuiltinEditorTypes(EditorTypeRegistry &registry, const EngineContext &context, const std::filesystem::path &projectRoot);
}
