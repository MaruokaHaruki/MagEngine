/*********************************************************************
 * \file CloudObjectType.cpp
 * \brief 配置型「雲」：ボリューム雲を描画へ接続する
 *********************************************************************/
#include "engine/scene/types/BuiltinObjectTypes.h"
#include "engine/base/framework/EngineContext.h"
#include "Cloud.h"
#include <algorithm>
#include <array>
#include <cmath>
#ifdef _DEBUG
#include "imgui.h"
#endif // _DEBUG

namespace MagEngine {
	namespace {
		// 既定値は雲の初期実装の値（ワールド単位、密度は無次元、速度はノイズの流れる速さ）。
		constexpr std::array<float, 3> kDefaultSize{20, 5, 20};
		constexpr float kDefaultDensity = 4.0f;
		constexpr float kDefaultSpeed = 0.01f;

		///=============================================================================
		/// 描画実体
		/// @brief 配置された雲の描画実体を所有し、文書側の姿勢と設定を毎フレーム反映する。
		class CloudEditorInstance final : public SceneRenderable {
		public:
			explicit CloudEditorInstance(const EngineContext &context) { cloud_.Initialize(context.cloudSetup); }

			void Update(const SceneObjectRecord &record, const SceneDocument &, Camera &camera, const FrameTime &time) override {
				const auto size = record.settings.value("size", kDefaultSize);
				const auto &scale = record.transform.scale;
				cloud_.SetPosition(record.transform.translate);
				cloud_.SetSize({size[0] * scale.x, size[1] * scale.y, size[2] * scale.z});
				auto &params = cloud_.GetMutableParams();
				params.density = record.settings.value("density", kDefaultDensity);
				params.noiseSpeed = record.settings.value("speed", kDefaultSpeed);
				cloud_.Update(camera, time.unscaledDeltaTime);
			}

			void RegisterRenderables(RenderWorld &world) override { cloud_.RegisterRenderables(world); }

			// NOTE: 選択用の境界は設定から決まるため、記述子の getBounds で返す。
			ObjectBounds GetBounds() const override { return {}; }

		private:
			Cloud cloud_;
		};
	}

	///=============================================================================
	/// 記述子
	ObjectTypeDescriptor CreateCloudObjectType(const EngineContext &context) {
		ObjectTypeDescriptor type;
		type.typeId = "cloud";
		type.displayName = "雲 (Cloud)";
		type.transformOnlyUpdate = true;
		type.validate = [](const SceneObjectRecord &record, std::string &error) {
			try {
				const auto &s = record.settings;
				const auto size = s.value("size", kDefaultSize);
				const float density = s.value("density", kDefaultDensity);
				const float speed = s.value("speed", kDefaultSpeed);
				const bool validSize = std::all_of(size.begin(), size.end(), [](float v) { return std::isfinite(v) && v > 0; });
				if (validSize && std::isfinite(density) && density >= 0 && std::isfinite(speed)) { return true; }
			} catch (const std::exception &) {
				// 型の違う値は下の共通エラーとして扱う。
			}
			error = record.name + ": 雲の設定が不正です";
			return false;
		};
		type.getBounds = [](const SceneObjectRecord &record) {
			const auto size = record.settings.value("size", kDefaultSize);
			const MagMath::Vector3 half{size[0] * 0.5f, size[1] * 0.5f, size[2] * 0.5f};
			return ObjectBounds{-half, half};
		};
		type.create = [&context](const SceneObjectRecord &) {
			return std::make_unique<CloudEditorInstance>(context);
		};
#ifdef _DEBUG
		type.drawSettings = [](SceneObjectRecord &record, const EditorSettingsContext &) {
			auto &settings = record.settings;
			auto size = settings.value("size", kDefaultSize);
			float density = settings.value("density", kDefaultDensity);
			float speed = settings.value("speed", kDefaultSpeed);
			bool changed = false;
			if (ImGui::DragFloat3("雲の大きさ", size.data(), 0.5f, 0.01f, 5000, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
				settings["size"] = size;
				changed = true;
			}
			if (ImGui::DragFloat("密度", &density, 0.05f, 0, 100, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
				settings["density"] = density;
				changed = true;
			}
			if (ImGui::DragFloat("動く速度", &speed, 0.01f)) {
				settings["speed"] = speed;
				changed = true;
			}
			return changed;
		};
#endif // _DEBUG
		return type;
	}
}
