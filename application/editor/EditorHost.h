/*********************************************************************
 * \file EditorHost.h
 * \brief Game側で編集文書の描画実体と再生セッションを所有する
 *********************************************************************/
#pragma once
#include "engine/base/time/FixedStep.h"
#include "EditorLaunchOptions.h"
#include "engine/scene/World.h"
#include "engine/editor/EditorDocumentStore.h"
#include "engine/editor/EditorPanels.h"
#include "engine/base/framework/EngineContext.h"
#include "engine/base/time/FrameTime.h"
#include "Camera.h"
#include "Object3d.h"
#include "DescriptorHandle.h"
#include <array>
#include <map>
namespace MagEngine {
	class EditorHost {
	public:
		void Initialize(const EngineContext &context, const EditorLaunchOptions &options);
		bool ApplyDocument(const EditorDocument &document, std::string &error);
		void Update(const FrameTime &frameTime);
		void RegisterRenderables(RenderWorld &world);
		void Finalize();
		bool CanClose();
		/// @brief 再生用のゲーム側更新。外部資源を持つ場合は終了前に解除する
		void SetRuntimeUpdate(std::function<void(const FrameTime &, EditorDocument &)> callback) { runtimeUpdate_ = std::move(callback); }
		EditorTypeRegistry &GetTypeRegistry() { return registry_; }
		bool IsViewportInputEnabled() const { return panels_ && panels_->viewportFocused; }
			/// @brief 保存パスに応じたゲームシーンを再生ごとに生成する。
		using SceneFactory = std::function<std::unique_ptr<Scene>(const std::filesystem::path &)>;
		void SetSceneFactory(SceneFactory factory);
	private:
		bool StartRuntime();
		void StopRuntime();
		SceneFactory sceneFactory_;

		enum class Request { None, Save, SaveAs, NewScene, DeleteScene, Load, Import, Play, Stop };
		/// @brief 編集文書を書き込む。キャンセルや失敗では保存済み状態を更新しない。
		bool Save(bool choosePath = false);
		/// @brief 読込と描画実体の生成が成功したときだけ、現在の編集文書を切り替える。
		bool OpenScene(const std::filesystem::path &path, bool importBlender = false, bool allowExternal = false);
		void UpdateSceneLabel();
		/// @brief 読込済みの制作シーンに専用ソースを用意する。既存コードを上書きしない。
		void EnsureCurrentSceneSource();
		void DeleteCurrentScene();
		void ResetToEmptyScene();
		void ProcessRequest();
		/// @brief 検証済みの組み込み配置へ姿勢だけを反映する。設定が変わった場合は通常の適用経路へ戻す。
		bool TryApplyTransforms(const EditorDocument &document);
		EditorBounds Bounds(const EditorObjectRecord &record) const;
		const EngineContext *context_ = nullptr; // Framework所有。Finalizeまで有効
		EditorLaunchOptions options_;
		std::filesystem::path scenePath_; // 読込元または直近の保存先。再生時のシーン選択にも使う。
		std::filesystem::path sceneSourcePath_; // 現在の制作シーンに対応する C++ の絶対パス。
		bool requiresSaveAs_ = false; // 旧形式の原本は保存時に置換しない。
		EditorDocument document_, saved_, applied_;
		EditorHistory history_;
		EditorPlaySession session_;
		std::unique_ptr<Scene> runtimeScene_;
		std::unique_ptr<World> runtimeWorld_;
		FixedStep runtimeStep_;
		bool runtimeWasPaused_ = false;
		EditorTypeRegistry registry_;
		std::unique_ptr<EditorDocumentStore> store_;
		std::unique_ptr<EditorPanels> panels_;
		std::map<EditorObjectId, std::unique_ptr<EditorRenderable>> objects_;
		std::map<EditorObjectId, EditorBounds> bounds_;
		Camera camera_;
		std::function<void(const FrameTime &, EditorDocument &)> runtimeUpdate_;
		Request request_ = Request::None;
		bool hasApplied_ = false;
	};
}
