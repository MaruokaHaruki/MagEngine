/*********************************************************************
 * \file SpriteObjectType.cpp
 * \brief 配置型「画像」：画面固定・空間固定・ビルボードの Sprite を描画へ接続する
 *********************************************************************/
#include "engine/scene/types/BuiltinObjectTypes.h"
#include "engine/base/framework/EngineContext.h"
#include "engine/scene/SceneDocumentStore.h"
#include "engine/scene/SceneTransform.h"
#include "Camera.h"
#include "DirectXCore.h"
#include "Sprite.h"
#include "WinApp.h"
#include <algorithm>
#include <array>
#include <cmath>
#ifdef _DEBUG
#include "imgui.h"
#endif // _DEBUG

namespace MagEngine {
	namespace {
		/// @brief settings の表示方式。0 = 画面固定、1 = 空間固定、2 = ビルボード
		constexpr int kScreenMode = 0;
		constexpr int kMaxMode = 2;

		template<class Values, class Predicate>
		bool AllOf(const Values &values, Predicate predicate) {
			return std::all_of(values.begin(), values.end(), predicate);
		}

		///=============================================================================
		/// 描画実体
		/// @brief 配置された画像を所有し、空間画像と画面画像の設定を描画へ反映する。画像未設定なら何も描かない
		class SpriteEditorInstance final : public SceneRenderable {
		public:
			SpriteEditorInstance(const EngineContext &context, const SceneObjectRecord &record) : context_(context) {
				const auto texture = record.settings.value("texture", std::string{});
				if (texture.empty()) { return; }
				sprite_ = std::make_unique<Sprite>();
				sprite_->Initialize(context.spriteSetup, texture);
				sprite_->SetAnchorPoint({0.5f, 0.5f});
			}

			void Update(const SceneObjectRecord &record, const SceneDocument &document, Camera &camera, const FrameTime &) override {
				if (!sprite_) { return; }
				const auto &settings = record.settings;
				const auto rgba = settings.value("color", std::array<float, 4>{1, 1, 1, 1});
				sprite_->SetColor({rgba[0], rgba[1], rgba[2], rgba[3]});
				if (settings.value("mode", kScreenMode) == kScreenMode) {
					const auto &window = context_.graphics->GetWinApp();
					const MagMath::Vector2 canvasSize{static_cast<float>(window.GetWindowWidth()), static_cast<float>(window.GetWindowHeight())};
					const auto rect = GetScreenSpriteRect(record, canvasSize, {0, 0, canvasSize.x, canvasSize.y});
					sprite_->SetRenderMode(SpriteRenderMode::Ui);
					sprite_->SetPosition({rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f});
					sprite_->SetSize({rect.width, rect.height});
					sprite_->Update();
					return;
				}
				sprite_->SetRenderMode(SpriteRenderMode::World);
				sprite_->UpdateWorld(GetSpatialSpriteWorld(record, document, camera.GetWorldMatrix()), camera.GetViewProjectionMatrix());
			}

			void RegisterRenderables(RenderWorld &world) override {
				if (sprite_) { sprite_->RegisterRenderables(world); }
			}

			ObjectBounds GetBounds() const override { return {{-0.5f, -0.5f, -0.01f}, {0.5f, 0.5f, 0.01f}}; }

		private:
			const EngineContext &context_; // 非所有。Framework が所有し、Host より長く生存する
			std::unique_ptr<Sprite> sprite_;
		};

		///=============================================================================
		/// 検証
		/// @brief 表示方式・色・アンカー・大きさ・オフセットの範囲と、画像がテクスチャフォルダー内に存在するか
		bool ValidateSprite(const std::filesystem::path &textureRoot, const SceneObjectRecord &record, std::string &error) {
			try {
				//========================================
				// 設定値の範囲
				const auto &s = record.settings;
				const int mode = s.value("mode", kScreenMode);
				const auto unit = [](float value) { return value >= 0 && value <= 1; };
				const auto positiveFinite = [](float value) { return std::isfinite(value) && value > 0; };
				const auto finite = [](float value) { return std::isfinite(value); };
				const bool validMode = mode >= 0 && mode <= kMaxMode;
				const bool validColor = AllOf(s.value("anchor", std::array<float, 2>{}), unit) && AllOf(s.value("color", std::array<float, 4>{1, 1, 1, 1}), unit);
				const bool validRect = AllOf(s.value("screenSize", std::array<float, 2>{128, 128}), positiveFinite) && AllOf(s.value("offset", std::array<float, 2>{}), finite);
				if (!validMode || !validColor || !validRect) {
					error = record.name + ": 画像設定が不正です";
					return false;
				}

				//========================================
				// 画像の存在
				const auto it = s.find("texture");
				if (it == s.end()) { return true; }
				if (!it->is_string()) {
					error = record.name + ": 画像パスが不正です";
					return false;
				}
				const auto utf8 = it->get<std::string>();
				if (utf8.empty()) { return true; }
				const auto relative = std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
				const auto asset = textureRoot / relative;
				if (relative.is_absolute() || !IsWithinDirectory(textureRoot, asset) || !std::filesystem::is_regular_file(asset)) {
					error = record.name + ": 画像が存在しないかテクスチャフォルダー外です";
					return false;
				}
				return true;
			} catch (const std::exception &exception) {
				error = record.name + ": " + exception.what();
				return false;
			}
		}

#ifdef _DEBUG
		///=============================================================================
		/// 設定 UI
		bool DrawSpriteSettings(const std::filesystem::path &textureRoot, SceneObjectRecord &record, const EditorSettingsContext &ui) {
			auto &settings = record.settings;
			bool changed = false;

			//========================================
			// 画像の選択
			auto texture = settings.value("texture", std::string{});
			if (ImGui::BeginCombo("画像", texture.empty() ? "未設定" : texture.c_str())) {
				if (ImGui::Selectable("未設定", texture.empty())) {
					texture.clear();
					changed = true;
				}
				std::error_code ec;
				for (std::filesystem::recursive_directory_iterator it(textureRoot, ec), end; !ec && it != end; it.increment(ec)) {
					if (!it->is_regular_file(ec)) { continue; }
					const auto ext = it->path().extension().string();
					if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".dds") { continue; }
					const auto bytes = it->path().lexically_relative(textureRoot).generic_u8string();
					const std::string name(bytes.begin(), bytes.end());
					if (ImGui::Selectable(name.c_str(), name == texture)) {
						texture = name;
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			if (changed) { settings["texture"] = texture; }

			//========================================
			// 表示方式と色
			int mode = settings.value("mode", kScreenMode);
			if (ImGui::Combo("表示方式", &mode, "画面固定\0空間固定\0ビルボード\0")) {
				settings["mode"] = mode;
				changed = true;
			}
			auto color = settings.value("color", std::array<float, 4>{1, 1, 1, 1});
			if (ImGui::ColorEdit4("色と透明度", color.data())) {
				settings["color"] = color;
				changed = true;
			}

			//========================================
			// 画面固定の配置、または空間画像の親
			if (mode == kScreenMode) {
				auto anchor = settings.value("anchor", std::array<float, 2>{0.5f, 0.5f});
				auto offset = settings.value("offset", std::array<float, 2>{});
				auto size = settings.value("screenSize", std::array<float, 2>{128, 128});
				if (ImGui::SliderFloat2("画面アンカー", anchor.data(), 0, 1)) {
					settings["anchor"] = anchor;
					changed = true;
				}
				if (ImGui::DragFloat2("オフセット (px)", offset.data(), 1)) {
					settings["offset"] = offset;
					changed = true;
				}
				if (ImGui::DragFloat2("大きさ (px)", size.data(), 1, 1, 8192, "%.0f", ImGuiSliderFlags_AlwaysClamp)) {
					settings["screenSize"] = size;
					changed = true;
				}
				return changed;
			}
			const auto parent = settings.value("parent", SceneObjectId{0});
			const auto *target = FindObject(ui.document, parent);
			if (ImGui::BeginCombo("親", target ? target->name.c_str() : "なし")) {
				if (ImGui::Selectable("なし", !parent)) {
					settings.erase("parent");
					changed = true;
				}
				for (const auto &candidate : ui.document.objects) {
					// 再生中だけ存在する配置は保存されないため、親の候補にしない。
					const bool runtimeOnly = ui.running && !FindObject(ui.editing, candidate.id);
					if (candidate.id == record.id || runtimeOnly) { continue; }
					const auto label = candidate.name + "##parent" + std::to_string(candidate.id);
					if (ImGui::Selectable(label.c_str(), candidate.id == parent)) {
						settings["parent"] = candidate.id;
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			return changed;
		}
#endif // _DEBUG
	}

	///=============================================================================
	/// 記述子
	ObjectTypeDescriptor CreateSpriteObjectType(const EngineContext &context, const std::filesystem::path &projectRoot) {
		const auto textureRoot = projectRoot / "resources/texture";
		ObjectTypeDescriptor type;
		type.typeId = "sprite";
		type.displayName = "画像 (Sprite)";
		type.transformOnlyUpdate = true;
		type.validate = [textureRoot](const SceneObjectRecord &record, std::string &error) {
			return ValidateSprite(textureRoot, record, error);
		};
		type.renderAssetKey = [](const SceneObjectRecord &record) {
			return record.settings.value("texture", std::string{});
		};
		type.create = [&context](const SceneObjectRecord &record) {
			return std::make_unique<SpriteEditorInstance>(context, record);
		};
#ifdef _DEBUG
		type.drawSettings = [textureRoot](SceneObjectRecord &record, const EditorSettingsContext &ui) {
			return DrawSpriteSettings(textureRoot, record, ui);
		};
#endif // _DEBUG
		return type;
	}
}
