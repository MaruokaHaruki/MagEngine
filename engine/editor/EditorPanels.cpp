/*********************************************************************
 * \file EditorPanels.cpp
 * \brief Object3dから始める共通の制作操作
 *********************************************************************/
#include "EditorPanels.h"
#include "EditorUiSystem.h"
#include "EditorTheme.h"
#ifdef _DEBUG
#include "imgui.h"
#include "engine/scene/World.h"
#include "MagMath.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <ranges>
#include <cstring>
#include <array>
#include <utility>
#include <cstddef>
#include <optional>
#endif

namespace MagEngine {
	EditorPanels::EditorPanels(EditorDocument &d, EditorDocument &s, EditorHistory &h, EditorPlaySession &p, EditorTypeRegistry &r, std::filesystem::path root,
		const PostEffectRegistry *postEffects)
		: document_(d), saved_(s), history_(h), session_(p), registry_(r), root_(std::move(root)), postEffects_(postEffects) {}
	EditorDocument &EditorPanels::ActiveDocument() { return session_.IsRunning() ? session_.Runtime() : document_; }
#ifdef _DEBUG
	namespace {
		bool Text(const char *label, std::string &value) {
			std::vector<char> buffer((std::max)(value.size() + 256, size_t{1024}), '\0');
			std::copy(value.begin(), value.end(), buffer.begin());
			ImGui::TextUnformatted(label); ImGui::SetNextItemWidth(-1); ImGui::PushID(label);
			const bool changed = ImGui::InputText("##text", buffer.data(), buffer.size()); ImGui::PopID();
			if (!changed) { return false; }
			value = buffer.data(); return true;
		}

		bool IsScreenSprite(const EditorObjectRecord &object) {
			return object.typeId == "sprite" && object.settings.value("mode", 0) == 0;
		}

		MagMath::Vector3 GizmoOrigin(const EditorObjectRecord &object, const EditorDocument &document, const MagMath::Matrix4x4 &cameraWorld) {
			if (object.typeId != "sprite") { return object.transform.translate; }
			const auto world = GetSpatialSpriteWorld(object, document, cameraWorld);
			return {world.m[3][0], world.m[3][1], world.m[3][2]};
		}
	}
	///=============================================================================
	/// パネル登録と編集履歴
	void EditorPanels::Register(EditorUiSystem &system) {
        system_ = &system;
        system.SetToolbar([this] { DrawToolbar(); });
        system.SetFileMenu([this] { DrawFileMenu(); });
        system.SetBeforeLayoutChange([this] { FinishEditing(); });
        system.SetAdditionalMessages([this] {
            if (!error.empty()) { ImGui::TextWrapped("%s", error.c_str()); }
            if (!sceneNotice.empty()) { ImGui::TextWrapped("%s", sceneNotice.c_str()); }
        });
        system.GetViewport().SetOverlay([this](const ViewportRect &rect) { DrawViewportOverlay(rect); });
        system.RegisterPanel("authoring.objects", "オブジェクト", EditorUiCategory::Authoring, EditorPanelScope::Engine, EditorDockRegion::Left, true, [this] { DrawHierarchy(); });
        system.RegisterPanel("authoring.inspector", "設定", EditorUiCategory::Authoring, EditorPanelScope::Engine, EditorDockRegion::Right, true, [this] { DrawInspector(); });
        system.RegisterPanel("authoring.assets", "資産", EditorUiCategory::Authoring, EditorPanelScope::Engine, EditorDockRegion::Bottom, true, [this] { DrawAssets(); });
        system.RegisterPanel("authoring.playchanges", "再生変更の反映", EditorUiCategory::Tools, EditorPanelScope::Engine, EditorDockRegion::Bottom, false, [this] { DrawPlayChanges(); });
        system.RegisterPanel("authoring.posteffects", "画面効果", EditorUiCategory::Authoring, EditorPanelScope::Engine, EditorDockRegion::Right, true, [this] { DrawPostEffects(); });
    }
    void EditorPanels::Unregister(EditorUiSystem &system) {
        for (const char *id : {"authoring.objects", "authoring.inspector", "authoring.assets", "authoring.posteffects", "authoring.playchanges"}) { system.UnregisterPanel(id); }
        system.SetToolbar({}); system.SetFileMenu({}); system.SetBeforeLayoutChange({}); system.SetAdditionalMessages({}); system.GetViewport().SetOverlay({}); system_ = nullptr;
		renderedDocument_ = nullptr;
    }
	void EditorPanels::Commit(EditorDocument candidate) {
		if (!ValidateDocument(candidate, error)) { return; }
		for (const auto &record : candidate.objects) { const auto *type = registry_.Find(record.typeId); if (!type || (type->validate && !type->validate(record, error))) { return; } }
		if (!session_.IsRunning()) { history_.Execute(document_, candidate); return; }
		for (const auto &o : candidate.objects) {
			const auto *old = FindObject(session_.Runtime(), o.id); if (!old) { continue; }
			for (const char *key : {"name", "model", "visible", "position", "rotation", "scale", "settings", "tags", "physics"}) {
				const auto value = ReadEditorProperty(o, key);
				if (ReadEditorProperty(*old, key) != value) { session_.RecordUserEdit(o.id, key, value, error); }
			}
		}
	}
	void EditorPanels::FlushEdit(bool cancel) {
		if (!editing_) { return; }
		editing_ = false; axis_ = -1;
		const auto *original = FindObject(editStart_, editKey_.objectId);
		if (!original) { return; }
		CommitEditorProperty(ActiveDocument(), history_, session_.IsRunning() ? &session_ : nullptr, editKey_, ReadEditorProperty(*original, editKey_.property), editValue_, cancel, error);
	}
	void EditorPanels::TrackEdit(bool changed, const EditorDocument &before, std::string_view property) {
		if ((ImGui::IsItemActivated() || changed) && !editing_) { editStart_ = before; editKey_ = {selected, std::string(property)}; editing_ = true; editValue_ = ReadEditorProperty(*FindObject(before, selected), property); }
		if (changed) { if (const auto *object = FindObject(ActiveDocument(), selected)) { editValue_ = ReadEditorProperty(*object, property); } }
		if (editing_ && ImGui::IsItemDeactivated()) { FlushEdit(); }
	}
	void EditorPanels::PreviewTransform(EditorObjectRecord &object, std::string_view property, MagMath::Vector3 value) {
		if (session_.IsRunning()) {
			if (property == "position" && actions.moveDuringPlay) { actions.moveDuringPlay(object.id, value); return; }
			if (property == "rotation" && actions.rotateDuringPlay) { actions.rotateDuringPlay(object.id, value); return; }
		}
		WriteEditorProperty(object, property, nlohmann::json::array({value.x, value.y, value.z}), error);
	}
	///=============================================================================
	/// 操作・一覧・設定
	void EditorPanels::DrawToolbar() {
        const bool narrow = EditorToolbarRows(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() / 16.0f) > 1;
        if (ImGui::BeginTable("authoring.toolbar", narrow ? 1 : 3, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("files", ImGuiTableColumnFlags_WidthStretch, 0.4f);
            if (!narrow) {
                ImGui::TableSetupColumn("play", ImGuiTableColumnFlags_WidthStretch, 0.3f);
                ImGui::TableSetupColumn("state", ImGuiTableColumnFlags_WidthStretch, 0.3f);
            }
            ImGui::TableNextColumn();
            if (ImGui::Button("保存")) { FlushEdit(); if (actions.save) { actions.save(); } }
            ImGui::SameLine(); if (ImGui::Button("戻す")) { FlushEdit(); if (session_.IsRunning()) { session_.UndoUserEdit(error); } else { history_.Undo(document_); } }
            ImGui::SameLine(); if (ImGui::Button("やり直す")) { FlushEdit(); if (session_.IsRunning()) { session_.RedoUserEdit(error); } else { history_.Redo(document_); } }
            ImGui::TableNextColumn();
            if (!session_.IsRunning()) { if (ImGui::Button("再生")) { FlushEdit(); if (actions.play) { actions.play(); } } }
            else {
                if (ImGui::Button(session_.IsPaused() ? "続ける" : "一時停止")) { FlushEdit(); session_.Pause(!session_.IsPaused()); }
                ImGui::SameLine(); if (ImGui::Button("停止")) { FlushEdit(); if (actions.stop) { actions.stop(); } }
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(session_.IsRunning() ? "再生中の調整" : "シーン編集");
            ImGui::SameLine(); ImGui::TextDisabled("%s", EqualDocument(document_, saved_) ? "保存済み" : "未保存");
            ImGui::EndTable();
        }
        ImGui::RadioButton("移動", &mode_, 0); ImGui::SameLine(); ImGui::RadioButton("回転", &mode_, 1); ImGui::SameLine(); ImGui::RadioButton("拡縮", &mode_, 2);
        if (session_.IsRunning() && ImGui::Checkbox("ゲームカメラ", &useGameCamera)) {
            FlushEdit();
            if (actions.useGameCamera) { actions.useGameCamera(useGameCamera); }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { FlushEdit(true); }
        if (system_) {
            const bool pending = !session_.IsRunning() && !session_.Pending().empty();
            system_->SetPanelOpen("authoring.playchanges", pending);
            system_->SetPanelTitle("authoring.playchanges", "再生変更の反映 (" + std::to_string(session_.Pending().size()) + ")");
        }
    }
    void EditorPanels::DrawFileMenu() {
        ImGui::TextUnformatted(sceneName.empty() ? "未保存のシーン" : sceneName.c_str());
        if (!sceneSourceName.empty()) { ImGui::TextUnformatted(sceneSourceName.c_str()); }
        if (ImGui::MenuItem("シーンの C++ を開く", nullptr, false, !sceneSourceName.empty())) {
            if (actions.openSceneSource) { actions.openSceneSource(); }
        }
        if (ImGui::MenuItem("保存")) { FlushEdit(); if (actions.save) { actions.save(); } }
        if (ImGui::MenuItem("名前を付けて保存")) { FlushEdit(); if (actions.saveAs) { actions.saveAs(); } }
        ImGui::BeginDisabled(session_.IsRunning());
        if (ImGui::MenuItem("新規シーン")) { FlushEdit(); if (actions.newScene) { actions.newScene(); } }
        if (ImGui::MenuItem("このシーンを削除", nullptr, false, canDeleteScene)) {
            FlushEdit(); if (actions.deleteScene) { actions.deleteScene(); }
        }
        if (ImGui::MenuItem("読込")) { FlushEdit(); if (actions.load) { actions.load(); } }
        if (ImGui::MenuItem("Blender読込")) { FlushEdit(); if (actions.importBlender) { actions.importBlender(); } }
        ImGui::EndDisabled();
    }
    void EditorPanels::DrawPlayChanges() {
        if (session_.IsRunning() || session_.Pending().empty()) { ImGui::TextUnformatted("反映する変更はありません"); return; }
        for (const auto &[key, change] : session_.Pending()) {
            const auto *object = FindObject(document_, key.objectId);
            const std::string label = (object ? object->name : "削除済み") + " / " + key.property + "##" + std::to_string(key.objectId);
            auto found = std::find_if(selectedChanges_.begin(), selectedChanges_.end(), [&key](const auto &v) { return v.objectId == key.objectId && v.property == key.property; });
            bool checked = found != selectedChanges_.end();
            if (ImGui::Checkbox(label.c_str(), &checked)) { if (checked) { selectedChanges_.push_back(key); } else { selectedChanges_.erase(found); } }
            ImGui::TextWrapped("%s → %s", change.before.dump().c_str(), change.after.dump().c_str());
        }
        if (ImGui::Button("選択した設定を反映")) { session_.ApplySelected(document_, selectedChanges_, history_, error); selectedChanges_.clear(); }
        ImGui::SameLine(); if (ImGui::Button("残りを破棄")) { session_.DiscardPending(); selectedChanges_.clear(); }
    }
	void EditorPanels::DrawHierarchy() {
		Text("検索", search_);
		ImGui::BeginDisabled(session_.IsRunning() || editing_);
		if (ImGui::Button("追加")) { auto candidate = document_; selected = AddObject(candidate, {}); Commit(std::move(candidate)); }
		ImGui::SameLine(); if (ImGui::Button("複製") && FindObject(document_, selected)) { auto candidate = document_; auto copy = *FindObject(candidate, selected); copy.name += " Copy"; selected = AddObject(candidate, copy); Commit(std::move(candidate)); }
		ImGui::SameLine(); if (ImGui::Button("削除")) { auto candidate = document_; std::erase_if(candidate.objects, [this](const auto &o) { return o.id == selected; }); ClearImageParent(candidate, selected); Commit(std::move(candidate)); selected = 0; }
		ImGui::EndDisabled();
		for (const auto &o : ActiveDocument().objects) {
			if (!search_.empty() && o.name.find(search_) == std::string::npos) { continue; }
			const auto label = o.name + "##object_" + std::to_string(o.id);
			if (ImGui::Selectable(label.c_str(), selected == o.id)) { const auto id = o.id; FlushEdit(); selected = id; break; }
		}
	}
	void EditorPanels::DrawInspector() {
		auto &document = ActiveDocument(); auto *object = FindObject(document, selected);
		if (!object) { selected = 0; ImGui::TextWrapped("対象を一覧またはシーンで選択してください"); return; }
		if (ImGui::CollapsingHeader("詳細情報")) { ImGui::Text("ID: %llu", static_cast<unsigned long long>(selected)); }
		ImGui::SeparatorText("名前と表示");
		auto before = document; bool changed = Text("名前", object->name); TrackEdit(changed, before, "name");
		object = FindObject(document, selected); before = document; changed = ImGui::Checkbox("表示", &object->visible); TrackEdit(changed, before, "visible");
        ImGui::SeparatorText("位置・回転・大きさ");
        auto vectorField = [&](const char *label, const char *property, float speed, bool degrees) {
            ImGui::PushID(property); ImGui::TextUnformatted(label);
            if (ImGui::BeginTable("axes", ImGui::GetContentRegionAvail().x < 360 * ImGui::GetFontSize() / 16.0f ? 1 : 3, ImGuiTableFlags_SizingStretchSame)) {
                const ImVec4 colors[]{{0.94f,0.38f,0.38f,1},{0.4f,0.85f,0.5f,1},{0.4f,0.65f,1,1}};
                for (int axis = 0; axis < 3; ++axis) {
                    ImGui::TableNextColumn(); object = FindObject(document, selected); before = document;
                    auto value = ReadEditorProperty(*object, property); float component = value[axis].get<float>();
                    constexpr float factor = 180.0f / std::numbers::pi_v<float>; if (degrees) { component *= factor; }
                    ImGui::TextColored(colors[axis], "%s", axis == 0 ? "X" : axis == 1 ? "Y" : "Z"); ImGui::SameLine(); ImGui::SetNextItemWidth(-1);
                    ImGui::PushID(axis); const bool scale = std::string_view(property) == "scale";
                    const bool edited = ImGui::DragFloat("##value", &component, speed, scale ? 0.001f : 0, scale ? 10000.0f : 0, "%.3f", scale ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None);
                    if (edited) {
                        value[axis] = degrees ? component / factor : component;
                        PreviewTransform(*object, property, {value[0].get<float>(), value[1].get<float>(), value[2].get<float>()});
                    }
                    TrackEdit(edited, before, property); ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::PopID();
        };
        vectorField("位置", "position", 0.1f, false); vectorField("回転（度）", "rotation", 0.5f, true); vectorField("大きさ（倍率）", "scale", 0.01f, false);
		if (ImGui::Button("Transformを初期化")) {
			FlushEdit();
			object = FindObject(document, selected);
			const auto original = object->transform;
			PreviewTransform(*object, "position", {});
			PreviewTransform(*object, "rotation", {});
			PreviewTransform(*object, "scale", {1, 1, 1});
			auto candidate = document;
			// 履歴は操作前の姿勢との差分を取るため、プレビューの結果だけを候補へ残す。
			object->transform = original;
			Commit(std::move(candidate));
		}
		object = FindObject(document, selected);
		if (ImGui::CollapsingHeader("タグ")) {
			ImGui::PushID(static_cast<int>(selected));
			const auto tags = object->tags;
			for (size_t i = 0; i < tags.size(); ++i) {
				ImGui::PushID(static_cast<int>(i));
				ImGui::TextUnformatted(tags[i].c_str());
				ImGui::SameLine();
				if (ImGui::SmallButton("削除")) {
					FlushEdit();
					auto candidate = document;
					auto &edited = FindObject(candidate, selected)->tags;
					edited.erase(edited.begin() + static_cast<std::ptrdiff_t>(i));
					Commit(std::move(candidate));
				}
				ImGui::PopID();
			}
			if (tagInputObject_ != selected) {
				tagInputObject_ = selected;
				tagInput_[0] = '\0';
			}
			if (ImGui::InputTextWithHint("##newTag", "タグ名を入力して Enter", tagInput_, sizeof(tagInput_), ImGuiInputTextFlags_EnterReturnsTrue) && tagInput_[0]) {
				FlushEdit();
				auto candidate = document;
				FindObject(candidate, selected)->tags.emplace_back(tagInput_);
				if (ValidateDocument(candidate, error)) {
					Commit(std::move(candidate));
					tagInput_[0] = '\0';
				}
			}
			ImGui::PopID();
		}
		object = FindObject(document, selected);
		if (ImGui::CollapsingHeader("物理設定")) {
			auto physics = object->physics;
			const ColliderMode modes[]{ColliderMode::Automatic, ColliderMode::None, ColliderMode::Solid, ColliderMode::Trigger};
			int collider = 0;
			for (int i = 0; i < 4; ++i) { if (physics.collider == modes[i]) { collider = i; break; } }
			bool edited = ImGui::Combo("判定", &collider, "モデルに合わせる（既定）\0判定しない\0手動ボックス\0接触のみ\0");
			physics.collider = modes[collider];
			if (physics.collider == ColliderMode::Automatic) {
				ImGui::TextWrapped("判定の大きさはモデルと Transform の拡縮に追従します。");
			}
			edited |= ImGui::Checkbox("重力", &physics.gravity);
			const auto axisLocks = [](const char *label, auto &locks) {
				bool changed = false;
				ImGui::PushID(label);
				ImGui::TextUnformatted(label);
				const char *axes[] = {"X", "Y", "Z"};
				for (size_t i = 0; i < locks.size(); ++i) {
					if (i != 0) { ImGui::SameLine(); }
					changed |= ImGui::Checkbox(axes[i], &locks[i]);
				}
				ImGui::PopID();
				return changed;
			};
			edited |= axisLocks("移動を固定", physics.lockPosition);
			edited |= axisLocks("回転を固定", physics.lockRotation);
			if (edited) {
				FlushEdit();
				auto candidate = document;
				FindObject(candidate, selected)->physics = physics;
				Commit(std::move(candidate));
			}

			const auto boxField = [&](const char *label, MagMath::Vector3 ObjectPhysics::*field, float minimum) {
				auto *record = FindObject(document, selected);
				before = document;
				const auto vector = record->physics.*field;
				float values[] = {vector.x, vector.y, vector.z};
				const bool changed = ImGui::DragFloat3(label, values, 0.05f, minimum,
					minimum > 0 ? 10000.0f : 0.0f, "%.3f", minimum > 0 ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None);
				if (changed) { record->physics.*field = {values[0], values[1], values[2]}; }
				TrackEdit(changed, before, "physics");
			};
			if (physics.collider == ColliderMode::Solid || physics.collider == ColliderMode::Trigger) {
				boxField("判定中心", &ObjectPhysics::center, 0);
				boxField("判定サイズ", &ObjectPhysics::size, 0.001f);
			}
		}
		object = FindObject(document, selected);
		ImGui::SeparatorText("描画設定");
		const char *types[]{"object3d", "sprite", "cloud"};
		int typeIndex = object->typeId == "sprite" ? 1 : object->typeId == "cloud" ? 2 : 0;
		ImGui::BeginDisabled(session_.IsRunning());
		if (ImGui::Combo("描画形式", &typeIndex, "3Dモデル\0画像 (Sprite)\0雲 (Cloud)\0")) {
			FlushEdit();
			auto candidate = document;
			auto *record = FindObject(candidate, selected);
			record->typeId = types[typeIndex];
			record->settings = nlohmann::json::object();
			Commit(std::move(candidate));
			object = FindObject(document, selected);
		}
		ImGui::EndDisabled();

		auto settings = object->settings;
		bool settingsChanged = false;
		if (object->typeId == "sprite") {
			auto texture = settings.value("texture", std::string{});
			if (ImGui::BeginCombo("画像", texture.empty() ? "未設定" : texture.c_str())) {
				if (ImGui::Selectable("未設定", texture.empty())) { texture.clear(); settingsChanged = true; }
				const auto root = root_ / "resources/texture";
				std::error_code ec;
				for (std::filesystem::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
					if (!it->is_regular_file(ec)) { continue; }
					const auto ext = it->path().extension().string();
					if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".dds") { continue; }
					const auto bytes = it->path().lexically_relative(root).generic_u8string();
					const std::string name(bytes.begin(), bytes.end());
					if (ImGui::Selectable(name.c_str(), name == texture)) { texture = name; settingsChanged = true; }
				}
				ImGui::EndCombo();
			}
			if (settingsChanged) { settings["texture"] = texture; }
			int mode = settings.value("mode", 0);
			if (ImGui::Combo("表示方式", &mode, "画面固定\0空間固定\0ビルボード\0")) { settings["mode"] = mode; settingsChanged = true; }
			auto color = settings.value("color", std::array<float, 4>{1, 1, 1, 1});
			if (ImGui::ColorEdit4("色と透明度", color.data())) { settings["color"] = color; settingsChanged = true; }
			if (mode == 0) {
				auto anchor = settings.value("anchor", std::array<float, 2>{0.5f, 0.5f});
				auto offset = settings.value("offset", std::array<float, 2>{});
				auto size = settings.value("screenSize", std::array<float, 2>{128, 128});
				if (ImGui::SliderFloat2("画面アンカー", anchor.data(), 0, 1)) { settings["anchor"] = anchor; settingsChanged = true; }
				if (ImGui::DragFloat2("オフセット (px)", offset.data(), 1)) { settings["offset"] = offset; settingsChanged = true; }
				if (ImGui::DragFloat2("大きさ (px)", size.data(), 1, 1, 8192, "%.0f", ImGuiSliderFlags_AlwaysClamp)) { settings["screenSize"] = size; settingsChanged = true; }
			} else {
				const auto parent = settings.value("parent", EditorObjectId{0});
				const auto *target = FindObject(document, parent);
				if (ImGui::BeginCombo("親", target ? target->name.c_str() : "なし")) {
					if (ImGui::Selectable("なし", !parent)) { settings.erase("parent"); settingsChanged = true; }
					for (const auto &record : document.objects) {
						if (record.id == selected || (session_.IsRunning() && !FindObject(document_, record.id))) { continue; }
						const auto label = record.name + "##parent" + std::to_string(record.id);
						if (ImGui::Selectable(label.c_str(), record.id == parent)) { settings["parent"] = record.id; settingsChanged = true; }
					}
					ImGui::EndCombo();
				}
			}
		} else if (object->typeId == "cloud") {
			auto size = settings.value("size", std::array<float, 3>{20, 5, 20});
			float density = settings.value("density", 4.0f), speed = settings.value("speed", 0.01f);
			if (ImGui::DragFloat3("雲の大きさ", size.data(), 0.5f, 0.01f, 5000, "%.2f", ImGuiSliderFlags_AlwaysClamp)) { settings["size"] = size; settingsChanged = true; }
			if (ImGui::DragFloat("密度", &density, 0.05f, 0, 100, "%.2f", ImGuiSliderFlags_AlwaysClamp)) { settings["density"] = density; settingsChanged = true; }
			if (ImGui::DragFloat("動く速度", &speed, 0.01f)) { settings["speed"] = speed; settingsChanged = true; }
		}
		if (settingsChanged) {
			FlushEdit();
			auto candidate = document;
			FindObject(candidate, selected)->settings = std::move(settings);
			Commit(std::move(candidate));
		}
		object = FindObject(document, selected);
		if (object->typeId != "object3d") { return; }
		ImGui::TextWrapped("モデル: %s", object->modelPath.empty() ? "未設定（空オブジェクト）" : object->modelPath.c_str());
		ImGui::TextWrapped("下の資産一覧でモデルを選択すると、この対象へ設定します。");
		if (const auto *type = registry_.Find(object->typeId); type && type->drawSettings) { auto candidate = document; if (type->drawSettings(*FindObject(candidate, selected))) { Commit(std::move(candidate)); } }
	}
	void EditorPanels::DrawAssets() {
		//========================================
		// モデル一覧の収集
		if (assets_.empty() || ImGui::Button("資産一覧を更新")) {
			assets_.clear();
			std::error_code ec;
			for (std::filesystem::recursive_directory_iterator it(root_ / "resources/model", ec), end; !ec && it != end; it.increment(ec)) {
				if (!it->is_regular_file(ec)) { continue; }
				const auto extension = it->path().extension().string();
				if (extension != ".obj" && extension != ".gltf" && extension != ".glb") { continue; }
				const auto value = it->path().lexically_relative(root_ / "resources").generic_u8string();
				assets_.emplace_back(value.begin(), value.end());
			}
			std::sort(assets_.begin(), assets_.end());
		}
		if (!error.empty()) { ImGui::TextWrapped("%s", error.c_str()); }

		//========================================
		// 検索と選択中オブジェクトへのモデル設定
		Text("モデル検索", modelSearch_);
		// NOTE: Commit で文書が置き換わるため、ポインターは保持せず判定結果だけを使う。
		const auto *target = selected ? FindObject(ActiveDocument(), selected) : nullptr;
		const bool canAssign = target && target->typeId == "object3d";
		for (const auto &asset : assets_) {
			if (asset.find(modelSearch_) == std::string::npos) { continue; }
			if (!ImGui::Selectable(asset.c_str()) || !canAssign) { continue; }
			FlushEdit();
			auto candidate = ActiveDocument();
			if (auto *object = FindObject(candidate, selected)) {
				object->modelPath = asset;
				Commit(std::move(candidate));
			}
		}
	}
	///=============================================================================
	/// 画面効果
	void EditorPanels::DrawPostEffects() {
		if (!postEffects_) { return; }
		// NOTE: 再生中の変更は停止時に破棄されるため、編集は停止中に限る（C++ からの変更は World::PostEffects）。
		const bool running = session_.IsRunning();
		if (running) { ImGui::TextWrapped("再生中は編集できません。停止してから変更してください。"); }
		ImGui::BeginDisabled(running);

		//========================================
		// 追加
		const bool full = document_.postEffects.size() >= kMaxPostEffectStack;
		ImGui::BeginDisabled(full);
		if (ImGui::BeginCombo("追加", full ? "上限に達しています" : "画面効果を選ぶ")) {
			for (const auto &descriptor : postEffects_->All()) {
				if (!ImGui::Selectable(descriptor.displayName.c_str())) { continue; }
				FinishPostEffectEdit();
				auto candidate = document_;
				candidate.postEffects.push_back(PostEffectRegistry::CreateDefaultEntry(descriptor));
				Commit(std::move(candidate));
			}
			ImGui::EndCombo();
		}
		ImGui::EndDisabled();
		if (document_.postEffects.empty()) { ImGui::TextDisabled("画面効果はありません。上から順に掛かります。"); }

		//========================================
		// 一覧（並べ替え・有効切替・削除は 1 操作ずつ履歴へ）
		std::optional<EditorDocument> structural;
		for (size_t index = 0; index < document_.postEffects.size(); ++index) {
			auto &entry = document_.postEffects[index];
			const auto *descriptor = postEffects_->Find(entry.id);
			ImGui::PushID(static_cast<int>(index));
			bool enabled = entry.enabled;
			if (ImGui::Checkbox("##enabled", &enabled)) {
				structural = document_;
				structural->postEffects[index].enabled = enabled;
			}
			ImGui::SameLine();
			const std::string label = std::to_string(index + 1) + ". " + (descriptor ? descriptor->displayName : entry.id + "（未登録）");
			const bool open = ImGui::TreeNodeEx("##effect", ImGuiTreeNodeFlags_DefaultOpen, "%s", label.c_str());
			ImGui::SameLine();
			ImGui::BeginDisabled(index == 0);
			if (ImGui::ArrowButton("##up", ImGuiDir_Up)) {
				structural = document_;
				std::swap(structural->postEffects[index], structural->postEffects[index - 1]);
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled(index + 1 == document_.postEffects.size());
			if (ImGui::ArrowButton("##down", ImGuiDir_Down)) {
				structural = document_;
				std::swap(structural->postEffects[index], structural->postEffects[index + 1]);
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::SmallButton("削除")) {
				structural = document_;
				structural->postEffects.erase(structural->postEffects.begin() + static_cast<std::ptrdiff_t>(index));
			}

			//========================================
			// 調整項目（ドラッグ中は文書を直接更新して見た目に反映し、離した時点で 1 操作に確定する）
			if (open && descriptor) {
				const auto values = PostEffectRegistry::Resolve(*descriptor, entry);
				for (size_t slot = 0; slot < descriptor->params.size(); ++slot) {
					const auto &param = descriptor->params[slot];
					auto value = values[slot];
					bool changed = false;
					if (param.kind == PostEffectParamKind::Color) {
						changed = ImGui::ColorEdit4(param.label.c_str(), value.data());
					} else {
						const float speed = (param.maxValue - param.minValue) / 200.0f;
						changed = ImGui::DragFloat(param.label.c_str(), &value[0], speed, param.minValue, param.maxValue, "%.3f", ImGuiSliderFlags_AlwaysClamp);
					}
					if (changed) {
						if (!postEffectEditing_) {
							postEffectEditStart_ = document_.postEffects;
							postEffectEditing_ = true;
						}
						entry.params[param.name] = value;
					}
					if (ImGui::IsItemDeactivated()) { FinishPostEffectEdit(); }
				}
			}
			if (open) { ImGui::TreePop(); }
			ImGui::PopID();
		}
		ImGui::EndDisabled();
		if (structural) {
			FinishPostEffectEdit();
			Commit(std::move(*structural));
		}
	}

	void EditorPanels::FinishPostEffectEdit() {
		if (!postEffectEditing_) { return; }
		postEffectEditing_ = false;
		auto candidate = document_;
		// 履歴の変更前を開始時の値に戻してから、1 操作として確定する。
		document_.postEffects = std::move(postEffectEditStart_);
		postEffectEditStart_.clear();
		if (candidate.postEffects != document_.postEffects) { Commit(std::move(candidate)); }
	}
	///=============================================================================
	/// シーン画像と選択・軸操作
	void EditorPanels::DrawViewportOverlay(const ViewportRect &rect) {
        imageRect_ = rect;
        const auto mousePosition = ImGui::GetIO().MousePos;
        const bool hovered = mousePosition.x >= rect.x && mousePosition.y >= rect.y && mousePosition.x < rect.x + rect.width && mousePosition.y < rect.y + rect.height && ImGui::IsWindowHovered();
        viewportFocused = hovered && ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput;

		overlayDrawList_ = ImGui::GetWindowDrawList();
		auto &document = ActiveDocument();
		auto *object = FindObject(document, selected);
		const auto mouse = ImGui::GetIO().MousePos;
		bool hitAxis = false;
		const auto *renderedObject = renderedDocument_ ? FindObject(*renderedDocument_, selected) : nullptr;
		if (object && renderedObject && !IsScreenSprite(*renderedObject) && hovered && ImGui::IsMouseClicked(0)) {
			const auto origin = GizmoOrigin(*renderedObject, *renderedDocument_, renderedCameraWorld_);
			for (int axis = 0; axis < 3; ++axis) {
				auto endpoint = origin;
				*(axis == 0 ? &endpoint.x : axis == 1 ? &endpoint.y : &endpoint.z) += 2;
				const auto end = ProjectViewportPoint(endpoint, rect, renderedViewProjection_);
				if (!end) { continue; }
				const float dx = mouse.x - end->x, dy = mouse.y - end->y;
				if (dx * dx + dy * dy >= 144) { continue; }
				FlushEdit();
				object = FindObject(document, selected);
				editStart_ = document;
				editing_ = true;
				axis_ = axis;
				dragStart_ = mouse.x - mouse.y;
				editKey_ = {selected, mode_ == 0 ? "position" : mode_ == 1 ? "rotation" : "scale"};
				editValue_ = ReadEditorProperty(*object, editKey_.property);
				dragValue_ = mode_ == 0 ? object->transform.translate : mode_ == 1 ? object->transform.rotate : object->transform.scale;
				hitAxis = true;
				break;
			}
		}
		if (editing_ && axis_ >= 0 && object) {
			const float delta = ((mouse.x - mouse.y) - dragStart_) * (mode_ == 0 ? 0.02f : 0.01f);
			auto value = dragValue_; float *component = axis_ == 0 ? &value.x : axis_ == 1 ? &value.y : &value.z;
			*component = mode_ == 2 ? (std::max)(0.001f, *component + delta) : *component + delta;
			if (mode_ == 0 && object->typeId == "sprite") {
				value = dragValue_ + SpatialSpriteLocalDelta(*object, document, value - dragValue_);
			}
			PreviewTransform(*object, editKey_.property, value);
			editValue_ = ReadEditorProperty(*object, editKey_.property);
			if (!ImGui::IsMouseDown(0)) { FlushEdit(); axis_ = -1; }
		} else if (renderedDocument_ && hovered && !hitAxis && ImGui::IsMouseClicked(0)) {
			FlushEdit();
			selected = 0;
			// 画面UIは奥行き判定を使わないため、後から描かれた画像を優先する。
			for (const auto &o : renderedDocument_->objects | std::views::reverse) {
				if (!o.visible || !IsScreenSprite(o) || o.settings.value("texture", std::string{}).empty()) { continue; }
				const auto bounds = GetScreenSpriteRect(o, renderedSpriteCanvasSize_, rect);
				if (mouse.x >= bounds.x && mouse.y >= bounds.y && mouse.x < bounds.x + bounds.width && mouse.y < bounds.y + bounds.height) {
					selected = o.id;
					break;
				}
			}
			if (const auto ray = ScreenToViewportRay({mouse.x, mouse.y}, rect, renderedViewProjection_); !selected && ray) {
				float nearest = 1e30f;
				for (const auto &o : renderedDocument_->objects) {
					if (!o.visible || IsScreenSprite(o) || (o.typeId == "sprite" && o.settings.value("texture", std::string{}).empty())) { continue; }
					const auto bounds = actions.bounds ? actions.bounds(o) : EditorBounds{};
					auto pose = o.transform;
					if (o.typeId == "cloud") { pose.rotate = {}; } // 雲の描画領域は常にワールド軸平行。
					const auto hit = o.typeId == "sprite"
						? IntersectEditorBounds(*ray, bounds, GetSpatialSpriteWorld(o, *renderedDocument_, renderedCameraWorld_))
						: IntersectEditorBounds(*ray, bounds, pose);
					if (hit && *hit < nearest) { nearest = *hit; selected = o.id; }
				}
			}
			if (!FindObject(document, selected)) { selected = 0; } // 一覧で先に削除された対象は選ばない。
		}
		if (viewportFocused && !editing_ && !useGameCamera) {
			auto &camera = document.camera;
			const auto &io = ImGui::GetIO();
			const bool rotate = ImGui::IsMouseDown(ImGuiMouseButton_Right);
			if (rotate) {
				camera.rotate.y = std::remainder(camera.rotate.y + io.MouseDelta.x * 0.005f, 2 * std::numbers::pi_v<float>);
				camera.rotate.x = std::clamp(camera.rotate.x + io.MouseDelta.y * 0.005f, -1.55f, 1.55f);
			}
			if (rotate || io.MouseWheel != 0) {
				const auto basis = MagMath::MakeAffineMatrix({1, 1, 1}, camera.rotate, {});
				const MagMath::Vector3 forward{basis.m[2][0], basis.m[2][1], basis.m[2][2]};
				const MagMath::Vector3 right{basis.m[0][0], basis.m[0][1], basis.m[0][2]};
				auto movement = MagMath::Vector3{};
				if (rotate) {
					const auto axis = [](ImGuiKey positive, ImGuiKey negative) {
						return static_cast<float>(ImGui::IsKeyDown(positive)) - static_cast<float>(ImGui::IsKeyDown(negative));
					};
					movement = forward * axis(ImGuiKey_W, ImGuiKey_S) + right * axis(ImGuiKey_D, ImGuiKey_A) +
						MagMath::Vector3{0, axis(ImGuiKey_E, ImGuiKey_Q), 0};
				}
				const float speed = (io.KeyShift ? 30.0f : io.KeyCtrl ? 2.5f : 10.0f) * std::clamp(io.DeltaTime, 0.0f, 0.1f);
				camera.translate = camera.translate + MagMath::Normalize(movement) * speed + forward * (io.MouseWheel * 2.0f);
			}
		}
		if (!ImGui::IsWindowFocused() && editing_ && axis_ >= 0) { FlushEdit(); axis_ = -1; }
	}
	void EditorPanels::DrawRenderedOverlay(const EditorDocument &document, const MagMath::Matrix4x4 &viewProjection,
		const MagMath::Matrix4x4 &cameraWorld, MagMath::Vector2 spriteCanvasSize) {
		renderedDocument_ = &document;
		renderedViewProjection_ = viewProjection;
		renderedCameraWorld_ = cameraWorld;
		renderedSpriteCanvasSize_ = spriteCanvasSize;
		auto *draw = std::exchange(overlayDrawList_, nullptr);
		if (!draw) { return; }
		const auto &rect = imageRect_;
		const auto project = [&](MagMath::Vector3 point) -> std::optional<ImVec2> {
			const auto screen = ProjectViewportPoint(point, rect, viewProjection);
			if (!screen) { return {}; }
			return ImVec2(screen->x, screen->y);
		};
		const auto drawSegment = [&](MagMath::Vector3 a, MagMath::Vector3 b, ImU32 color, float thickness) {
			if (const auto segment = ProjectViewportSegment(a, b, rect, viewProjection)) {
				const auto &[first, second] = *segment;
				draw->AddLine({first.x, first.y}, {second.x, second.y}, color, thickness);
			}
		};
		draw->PushClipRect({rect.x, rect.y}, {rect.x + rect.width, rect.y + rect.height}, true);
		std::vector<CollisionBox> boxes;
		const World::ModelBox modelBox = [this](const EditorObjectRecord &record) {
			const auto bounds = actions.bounds ? actions.bounds(record) : EditorBounds{};
			const auto size = bounds.max - bounds.min;
			constexpr float minimum = 0.001f;
			return std::pair{(bounds.min + bounds.max) * 0.5f,
				MagMath::Vector3{(std::max)(size.x, minimum), (std::max)(size.y, minimum), (std::max)(size.z, minimum)}};
		};
		for (const auto &record : document.objects) {
			if (const auto box = World::GetCollisionBox(record, modelBox, &document)) { boxes.push_back(*box); }
		}
		// 接触し得るX区間だけを比較し、離れた判定箱同士の全組み合わせを調べない。
		const auto left = [](const CollisionBox &box) { return box.center.x - box.size.x * 0.5f; };
		std::ranges::sort(boxes, {}, left);
		std::vector<bool> blocking(boxes.size()), triggering(boxes.size());
		for (size_t i = 0; i < boxes.size(); ++i) {
			const float right = boxes[i].center.x + boxes[i].size.x * 0.5f + World::kContactTolerance;
			for (size_t j = i + 1; j < boxes.size(); ++j) {
				if (left(boxes[j]) > right) { break; }
				if (!World::Touching(boxes[i], boxes[j])) { continue; }
				const bool trigger = boxes[i].mode == ColliderMode::Trigger || boxes[j].mode == ColliderMode::Trigger;
				auto &flags = trigger ? triggering : blocking;
				flags[i] = flags[j] = true;
				drawSegment(boxes[i].center, boxes[j].center, trigger ? IM_COL32(255, 195, 70, 225) : IM_COL32(255, 90, 90, 225), 2);
			}
		}
		for (size_t index = 0; index < boxes.size(); ++index) {
			const auto &box = boxes[index];
			const auto half = box.size * 0.5f;
			const auto color = blocking[index] ? IM_COL32(255, 90, 90, 255)
				: triggering[index] ? IM_COL32(255, 195, 70, 255)
				: box.mode == ColliderMode::Trigger ? IM_COL32(192, 135, 255, 225) : IM_COL32(90, 220, 150, 225);
			std::array<MagMath::Vector3, 8> corners;
			for (int i = 0; i < 8; ++i) {
				corners[i] = box.center + MagMath::Vector3{i & 1 ? half.x : -half.x,
					i & 2 ? half.y : -half.y, i & 4 ? half.z : -half.z};
			}
			for (int i = 0; i < 8; ++i) {
				for (int bit : {1, 2, 4}) {
					const int j = i ^ bit;
					if (i < j) { drawSegment(corners[i], corners[j], color, 1.5f); }
				}
			}
		}
		if (const auto *object = FindObject(document, selected)) {
			if (IsScreenSprite(*object)) {
				const auto bounds = GetScreenSpriteRect(*object, spriteCanvasSize, rect);
				draw->AddRect({bounds.x, bounds.y}, {bounds.x + bounds.width, bounds.y + bounds.height}, IM_COL32(255, 215, 100, 255));
			} else if (const auto origin = GizmoOrigin(*object, document, cameraWorld); const auto center = project(origin)) {
				draw->AddCircle(*center, 9, IM_COL32(255, 215, 100, 255), 16, 2);
				const ImU32 colors[]{IM_COL32(240, 85, 85, 255), IM_COL32(90, 220, 110, 255), IM_COL32(90, 155, 255, 255)};
				for (int axis = 0; axis < 3; ++axis) {
					auto endpoint = origin;
					*(axis == 0 ? &endpoint.x : axis == 1 ? &endpoint.y : &endpoint.z) += 2;
					if (const auto end = project(endpoint)) {
						draw->AddLine(*center, *end, colors[axis], 3);
						draw->AddCircleFilled(*end, 6, colors[axis]);
					}
				}
			}
		}
		draw->PopClipRect();
	}
#else
	void EditorPanels::DrawRenderedOverlay(const EditorDocument &, const MagMath::Matrix4x4 &, const MagMath::Matrix4x4 &, MagMath::Vector2) {}
	void EditorPanels::Register(EditorUiSystem &) {}
	void EditorPanels::Unregister(EditorUiSystem &) {}
	void EditorPanels::FlushEdit(bool) {}
	void EditorPanels::FinishPostEffectEdit() {}
#endif
}
