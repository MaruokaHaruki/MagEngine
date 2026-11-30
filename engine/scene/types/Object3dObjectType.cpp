/*********************************************************************
 * \file Object3dObjectType.cpp
 * \brief 配置型「3D モデル」：モデル付きの Object3d を描画へ接続する
 *********************************************************************/
#include "engine/scene/types/BuiltinObjectTypes.h"
#include "engine/base/framework/EngineContext.h"
#include "ModelManager.h"
#include "Object3d.h"
#include <algorithm>
#include <stdexcept>
#ifdef _DEBUG
#include "imgui.h"
#endif // _DEBUG

namespace MagEngine {
	namespace {
		/// @brief resources 基準の model/foo.obj を ModelManager の名前（model 基準）へ変換する
		std::string ModelName(const std::string &modelPath) {
			const auto path = std::filesystem::path(std::u8string(modelPath.begin(), modelPath.end()));
			if (path.empty() || *path.begin() != "model") { throw std::runtime_error("モデルは resources/model 内に指定してください"); }
			const auto encoded = path.lexically_relative("model").generic_u8string();
			return {encoded.begin(), encoded.end()};
		}

		/// @brief 頂点の外接箱（モデル座標）。頂点がなければ空
		ObjectBounds ModelBounds(const Model &model) {
			const auto &vertices = model.GetModelData().vertices;
			if (vertices.empty()) { return {}; }
			const auto &first = vertices.front().position;
			ObjectBounds bounds{{first.x, first.y, first.z}, {first.x, first.y, first.z}};
			for (const auto &vertex : vertices) {
				bounds.min.x = (std::min)(bounds.min.x, vertex.position.x);
				bounds.min.y = (std::min)(bounds.min.y, vertex.position.y);
				bounds.min.z = (std::min)(bounds.min.z, vertex.position.z);
				bounds.max.x = (std::max)(bounds.max.x, vertex.position.x);
				bounds.max.y = (std::max)(bounds.max.y, vertex.position.y);
				bounds.max.z = (std::max)(bounds.max.z, vertex.position.z);
			}
			return bounds;
		}

		///=============================================================================
		/// 描画実体
		/// @brief 配置されたモデルの描画実体と選択用境界を保持する。モデル未設定なら何も描かない
		class Object3dEditorInstance final : public SceneRenderable {
		public:
			Object3dEditorInstance(const EngineContext &context, const SceneObjectRecord &record) {
				if (record.modelPath.empty()) { return; }
				const auto name = ModelName(record.modelPath);
				context.modelManager->LoadModel(name);
				const auto *model = context.modelManager->FindModel(name);
				if (!model) { throw std::runtime_error("モデルの登録に失敗しました"); }
				object_ = std::make_unique<Object3d>();
				object_->Initialize(context.object3dSetup);
				object_->SetModel(name);
				bounds_ = ModelBounds(*model);
			}

			void Update(const SceneObjectRecord &record, const SceneDocument &, Camera &camera, const FrameTime &) override {
				if (!object_) { return; }
				object_->SetTransform(record.transform);
				object_->SetCamera(&camera);
				object_->Update();
			}

			void RegisterRenderables(RenderWorld &world) override {
				if (object_) { object_->RegisterRenderables(world); }
			}

			ObjectBounds GetBounds() const override { return bounds_; }

		private:
			std::unique_ptr<Object3d> object_;
			ObjectBounds bounds_;
		};
	}

	///=============================================================================
	/// モデル境界
	ObjectBounds LoadModelBounds(const EngineContext &context, const std::string &modelPath) {
		const auto name = ModelName(modelPath);
		context.modelManager->LoadModel(name);
		const auto *model = context.modelManager->FindModel(name);
		if (!model) { throw std::runtime_error("モデルを読み込めません: " + modelPath); }
		return ModelBounds(*model);
	}

	///=============================================================================
	/// 記述子
	ObjectTypeDescriptor CreateObject3dObjectType(const EngineContext &context, const std::filesystem::path &) {
		ObjectTypeDescriptor type;
		type.typeId = "object3d";
		type.displayName = "3Dモデル";
		type.transformOnlyUpdate = true;
		type.validate = [](const SceneObjectRecord &record, std::string &error) {
			if (record.settings.empty()) { return true; }
			error = record.name + ": 初期版Object3dの設定はTransform・モデル・表示に限定します";
			return false;
		};
		type.create = [&context](const SceneObjectRecord &record) {
			return std::make_unique<Object3dEditorInstance>(context, record);
		};
#ifdef _DEBUG
		type.drawSettings = [](SceneObjectRecord &record, const EditorSettingsContext &) {
			ImGui::TextWrapped("モデル: %s", record.modelPath.empty() ? "未設定（空オブジェクト）" : record.modelPath.c_str());
			ImGui::TextWrapped("下の資産一覧でモデルを選択すると、この対象へ設定します。");
			return false;
		};
#endif // _DEBUG
		return type;
	}
}
