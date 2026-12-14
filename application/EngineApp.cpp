/*********************************************************************
 * \file EngineApp.cpp
 * \brief 制作文書を共通エンジンへ接続する最小の起動アプリ
 *********************************************************************/ 
#include "EngineApp.h"
#include "Logger.h"
#include "application/scene/GameScene.h"
#include "application/scene/SceneSources.h"
namespace MagEngine {
    ///=============================================================================
    /// 起動設定とシーン生成の接続
    EngineApp::EngineApp(LaunchOptions options, SceneHost::SceneFactory sceneFactory, SceneHost::TypeRegistration typeRegistration)
        : launchOptions_(std::move(options)), sceneFactory_(std::move(sceneFactory)), typeRegistration_(std::move(typeRegistration)) {
        if (!sceneFactory_) {
            // 制作・配布でルートが変わっても、アプリ側では同じ相対パスでシーンを選択できる。
            sceneFactory_ = [root = launchOptions_.projectRoot.lexically_normal()](const auto &savedPath) {
                const auto relative = savedPath.is_absolute() ? ProjectRelativeScenePath(root, savedPath) : savedPath.lexically_normal();
                return CreateGameScene(relative);
            };
        }
    }

    ///=============================================================================
    /// 空文書または明示した文書の初期化
    void EngineApp::InitializeApplication() {
        sceneHost_ = std::make_unique<SceneHost>();
        sceneHost_->SetTypeRegistration(std::move(typeRegistration_));
        sceneHost_->Initialize(engineContext_, launchOptions_);
        sceneHost_->SetSceneFactory(std::move(sceneFactory_));
#ifdef _DEBUG
        editorUiSystem_->ConfigureWorkspace(launchOptions_.projectRoot, launchOptions_.editor ? EditorWorkspaceMode::Edit : EditorWorkspaceMode::Game);
#endif // _DEBUG
        win_->SetCloseRequestHandler([this] { return sceneHost_->CanClose(); });
    }

    ///=============================================================================
    /// 文書と再生セッションの更新
    void EngineApp::UpdateApplication(const FrameTime &frameTime) {
        if (sceneHost_) sceneHost_->Update(frameTime);
    }
    ///=============================================================================
    /// 編集対象の描画登録
    void EngineApp::RegisterApplicationRenderables(RenderWorld &renderWorld) {
        if (sceneHost_) sceneHost_->RegisterRenderables(renderWorld);
    }
    ///=============================================================================
    /// 部分初期化にも対応した終了処理
    void EngineApp::FinalizeApplication() {
#ifdef _DEBUG
        if (editorUiSystem_) {
            std::string error;
            if (!editorUiSystem_->SaveWorkspaceSession(error)) Logger::Log(error, Logger::LogLevel::Warning);
        }
#endif // _DEBUG
        if (sceneHost_) {
            if (win_) win_->SetCloseRequestHandler({});
            sceneHost_->Finalize();
            sceneHost_.reset();
        }
    }
}
