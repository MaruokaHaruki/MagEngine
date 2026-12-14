/*********************************************************************
 * \file GameScene.h
 * \brief エディターの再生と通常起動で動く作品側のシーンクラス
 *********************************************************************/
#pragma once
#include "engine/scene/World.h"
#include <filesystem>

namespace MagEngine {
	///=============================================================================
	/// 配置済みオブジェクトと作品固有の更新
	class GameScene final : public Scene {
	public:
		/// @brief 作品ルートからの相対パスを受け取る。未保存の場合は空パス。
		explicit GameScene(std::filesystem::path projectScenePath);
		/// @brief 再生ごとに１回呼ばれる。初期配置の Spin タグを回転対象にする。
		bool OnEnter(World &world, std::string &error) override;
		/// @brief コンポーネント・物理更新の前に呼ばれる。dt は秒。
		void OnUpdate(World &world, float dt) override;
		/// @brief この実行に対応するシーンファイルの相対パスを返す。
		const std::filesystem::path &GetProjectScenePath() const { return projectScenePath_; }

	private:
		std::filesystem::path projectScenePath_;
		std::vector<ObjectHandle> spinObjects_; // 再生中の World だけで有効な参照。
	};

	/// @brief 再生開始ごとに専用 Scene を生成する関数型。初期化は Host が行う。
	using SceneCreator = std::unique_ptr<Scene> (*)();
	/// @brief 作品ルートからの相対パスに生成関数を登録する。生成済みソースの静的初期化から呼び出す。
	/// @return 不正なパス、重複するパス、空の生成関数では false を返す。既存の登録は保持する。
	bool RegisterScene(std::filesystem::path projectScenePath, SceneCreator creator);
	/// @brief ソースを作り直したシーンの旧登録を解除する。新しい登録は再ビルド時に入る。
	void InvalidateSceneRegistration(const std::filesystem::path &projectScenePath);
	/// @brief 専用クラスが登録済みなら再生ごとに新しいインスタンスを生成する。未登録なら GameScene。
	std::unique_ptr<Scene> CreateGameScene(std::filesystem::path projectScenePath);
}
