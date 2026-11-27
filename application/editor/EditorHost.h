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
	/// @brief 制作画面の編集文書と再生セッションを管理し、描画実体を所有する。
	class EditorHost {
	public:
		void Initialize(const EngineContext &context, const EditorLaunchOptions &options);
		bool ApplyDocument(const EditorDocument &document, std::string &error);
		void Update(const FrameTime &frameTime);
		void RegisterRenderables(RenderWorld &world);
		void Finalize();
		bool CanClose();
		EditorTypeRegistry &GetTypeRegistry() { return registry_; }
		bool IsViewportInputEnabled() const { return panels_ && panels_->viewportFocused; }
			/// @brief 保存パスに応じたゲームシーンを再生ごとに生成する。
		using SceneFactory = std::function<std::unique_ptr<Scene>(const std::filesystem::path &)>;
		void SetSceneFactory(SceneFactory factory);
		/// @brief 作品専用の配置型を登録する関数。同梱の型の後、最初の文書を開く前に呼ばれる。
		using TypeRegistration = std::function<void(EditorTypeRegistry &, const EngineContext &)>;
		/// @note Initialize より前に設定する。
		void SetTypeRegistration(TypeRegistration registration) { typeRegistration_ = std::move(registration); }
	private:
		TypeRegistration typeRegistration_;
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
		Request request_ = Request::None;
		bool hasApplied_ = false;
	};
}
