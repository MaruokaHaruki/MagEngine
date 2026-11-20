// MagEngine Scene: u8"resources/config/scenes/production_preview.json"
/*********************************************************************
 * \file Scene_production_preview_c756724c13834494.cpp
 * \brief 制作・配布の確認用シーン
 *********************************************************************/
#include "application/scene/GameScene.h"
#include "Logger.h"
#include <cmath>

namespace {
	///=============================================================================
	/// 配置されたモデルにC++の回転を適用する
	class Scene_production_preview_c756724c13834494 final : public MagEngine::Scene {
	public:
		bool OnEnter(MagEngine::World &world, std::string &error) override {
			const auto objects = world.FindByTag("ProductionPreview");
			if (objects.size() != 1) {
				error = "ProductionPreview requires exactly one tagged model";
				return false;
			}
			model_ = objects.front();
			Logger::Log("ProductionPreview OnEnter", Logger::LogLevel::Info);
			return true;
		}

		void OnUpdate(MagEngine::World &world, float dt) override {
			if (const auto *pose = world.TryGetTransform(model_)) {
				auto rotation = pose->rotate;
				rotation.y = std::remainder(rotation.y + dt, 6.283185307f);
				world.SetRotation(model_, rotation);
				if (!updated_) {
					Logger::Log("ProductionPreview OnUpdate", Logger::LogLevel::Info);
					updated_ = true;
				}
			}
		}

	private:
		MagEngine::ObjectHandle model_{};
		bool updated_ = false;
	};

	std::unique_ptr<MagEngine::Scene> CreateScene() {
		return std::make_unique<Scene_production_preview_c756724c13834494>();
	}

	[[maybe_unused]] const bool registered = MagEngine::RegisterScene(
		std::filesystem::path(u8"resources/config/scenes/production_preview.json"), &CreateScene);
}
