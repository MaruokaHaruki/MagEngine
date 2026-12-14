/*********************************************************************
 * \file GameScene.cpp
 * \brief 作品固有の初期化とフレーム更新
 *********************************************************************/
#include "GameScene.h"
#include <Windows.h>
#include <cmath>
#include <map>
#include <numbers>

namespace MagEngine {
	namespace {
		/// @brief Windowsのファイル名の大文字・小文字を区別せず、専用シーンの登録キーを比較する。
		struct ScenePathLess {
			bool operator()(const std::filesystem::path &left, const std::filesystem::path &right) const {
				return CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_LESS_THAN;
			}
		};

		using SceneRegistry = std::map<std::filesystem::path, SceneCreator, ScenePathLess>;

		SceneRegistry &RegisteredScenes() {
			// ファイルごとの静的登録より前に、初回アクセスで登録先を構築する。
			static SceneRegistry scenes;
			return scenes;
		}

		std::filesystem::path NormalizeScenePath(const std::filesystem::path &path) {
			auto normalized = path.lexically_normal().make_preferred();
			if (normalized.empty() || normalized.has_root_path() ||
				*normalized.begin() == "." || *normalized.begin() == ".." ||
				normalized.filename().empty() || normalized.native().find(L'\0') != std::wstring::npos) {
				return {};
			}
			return normalized;
		}
	}

	///=============================================================================
	/// シーン生成と初期配置の解決
	GameScene::GameScene(std::filesystem::path projectScenePath)
		: projectScenePath_(std::move(projectScenePath)) {}

	bool GameScene::OnEnter(World &world, std::string &error) {
		spinObjects_ = world.FindByTag("Spin");
		error.clear();
		return true;
	}

	///=============================================================================
	/// 作品固有のフレーム更新
	void GameScene::OnUpdate(World &world, float dt) {
		constexpr float spinSpeed = std::numbers::pi_v<float> / 2.0f; // １秒で90度。
		constexpr float fullTurn = 2.0f * std::numbers::pi_v<float>;
		for (const auto handle : spinObjects_) {
			if (const auto *transform = world.TryGetTransform(handle)) {
				auto rotation = transform->rotate;
				rotation.y = std::remainder(rotation.y + spinSpeed * dt, fullTurn);
				// 制作時に設定された回転固定を、シーンからの操作でも適用する。
				world.SetRotation(handle, rotation);
			}
		}
	}

	///=============================================================================
	/// ビルド済みのシーン生成関数を再生パスから解決する
	bool RegisterScene(std::filesystem::path projectScenePath, SceneCreator creator) {
		auto normalized = NormalizeScenePath(projectScenePath);
		if (normalized.empty() || !creator) { return false; }
		return RegisteredScenes().try_emplace(std::move(normalized), creator).second;
	}

	void InvalidateSceneRegistration(const std::filesystem::path &projectScenePath) {
		RegisteredScenes().erase(NormalizeScenePath(projectScenePath));
	}

	std::unique_ptr<Scene> CreateGameScene(std::filesystem::path projectScenePath) {
		const auto &scenes = RegisteredScenes();
		const auto found = scenes.find(NormalizeScenePath(projectScenePath));
		if (found != scenes.end()) { return found->second(); }
		return std::make_unique<GameScene>(std::move(projectScenePath));
	}
}
