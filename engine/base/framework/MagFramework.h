/*********************************************************************
 * \file   MagFramework.h
 * \brief  エンジンフレームワークの基本クラス
 *
 * \author Harukichimaru
 * \date   January 2025
 * \note   ゲームループと初期化・終了処理を統合管理
 *********************************************************************/
#pragma once
#include <chrono>
#include <string>
#include "engine/base/time/FrameTime.h"
//========================================
// NOTE: ReleaseではEditor UIを生成・描画しない。共有コードのImGuiリンクは残す。
#ifdef _DEBUG
#define ENABLE_IMGUI 1
#else
#define ENABLE_IMGUI 0
#endif

//========================================
// Framework
#include "Camera.h"
#include "DirectXCore.h"
#include "EngineContext.h"
#if ENABLE_IMGUI
#include "EditorUiSystem.h"
#include "ImGuiSetup.h"
#endif
#include "Input.h"
#include "MicrophoneInput.h"
#include "SrvSetup.h"
#include "WinApp.h"
// Manager
#include "CameraManager.h"
#include "DebugTextManager.h"
#include "engine/graphics/text/TextRenderer.h"
#include "LightManager.h"
#include "LineManager.h"
#include "AudioManager.h"
#include "ModelManager.h"
#include "PostEffectManager.h"
#include "TextureManager.h"
// Setup
#include "CloudSetup.h"
#include "Object3dSetup.h"
#include "ParticleSetup.h"
#include "SkyboxSetup.h"
#include "SpriteSetup.h"
#include "TrailEffectManager.h"
#include "TrailEffectSetup.h"
#include "engine/render/Renderer.h"
#include "engine/render/pass/RenderWorld.h"

///=============================================================================
///                        namespace MagEngine
namespace MagEngine {

	///=============================================================================
	///						FrameWorkクラス
	class MagFramework {
		///--------------------------------------------------------------
		///							メンバ関数
	public:
		/// \brief 仮想デストラクタ
		virtual ~MagFramework() = default;
		/// \brief メインループ
		void Run();
		/// \brief 初期化
		virtual void Initialize();
		/// \brief 更新
		virtual void Update();
		/// \brief 描画
		virtual void Draw();
		/// \brief 終了処理
		virtual void Finalize();
		/// @brief ポストエフェクトのImGui描画
		void DrawPostEffectImGui();

	protected:
		///--------------------------------------------------------------
		/// アプリケーションとの接続
		/// @brief EngineContext構築後に利用側を初期化する
		virtual void InitializeApplication() {}
		/// @brief 入力取得後に利用側を更新する
		/// @param frameTime 検証済みの経過時間（秒）
		virtual void UpdateApplication(const FrameTime &frameTime) { (void)frameTime; }
		/// @brief 利用側の描画対象を登録する
		/// @note 非所有参照はGPU完了まで有効に保つ。
		virtual void RegisterApplicationRenderables(RenderWorld &renderWorld) { (void)renderWorld; }
		/// @brief 作品専用の RenderPass を足す（RenderPassId::FirstCustom 以降の ID を使う）
		/// @note 描画基盤の初期化中、組み込みパスの登録後・依存関係の構築前に 1 回だけ呼ばれる。EngineContext はまだ未構築。
		virtual void RegisterApplicationRenderPasses(Renderer &renderer) { (void)renderer; }
		/// @brief GPU 待機後、全 Setup と画面効果のシェーダーを再コンパイルして PSO を作り直す
		/// @param errors 失敗した PSO ごとに 1 行追記する。失敗した PSO は直前のものを使い続ける
		/// @return すべて成功したら true
		/// @note 描画コマンドの記録前（Update 中）に呼ぶ。
		bool ReloadShaders(std::string &errors);
		/// @brief GPU完了後、Engineサービス破棄前に利用側を終了する
		virtual void FinalizeApplication() {}

	private:
		/// @brief EngineContextへ既存サービスの非所有参照を設定
		void InitializeEngineContext();

		///--------------------------------------------------------------
		///                        描画処理
	public:
		/// @brief レンダーテクスチャ前処理
		void RenderPreDraw();
		/// @brief レンダーテクスチャ後処理
		void RenderPostDraw();
		/// @brief フレームワーク共通後処理
		void PostDraw();
		/// @brief ImGuiの更新前処理
		void ImGuiPreDraw();
		/// @brief ImGuiの更新後処理
		void ImGuiPostDraw();
#if ENABLE_IMGUI
		/// @brief ビューポート用 SRV を、画面効果の現在の出力 RT へ向ける
		void WriteEditorViewportDescriptor();
#endif
		/// @brief Sceneフェーズ描画
		void OpaqueRender();
		/// @brief 指定フェーズのRenderPass描画
		void ExecuteRenderPhase(RenderPhase phase);

		///--------------------------------------------------------------
		///							入出力関数
	public:
		/// \brief 終了リクエストの取得
		virtual bool IsEndRequest() const {
			return isEndRequest_;
		}

		/// \brief トレイルエフェクトマネージャーの取得
		TrailEffectManager *GetTrailEffectManager() const {
			return trailEffectManager_.get();
		}

		///--------------------------------------------------------------
		///							メンバ変数
	protected:
		//========================================
		// ゲーム終了フラグ
		bool isEndRequest_ = false;
		//========================================
		// ウィンドウクラス
		std::unique_ptr<WinApp> win_;
		//========================================
		// ダイレクトX
		std::unique_ptr<DirectXCore> dxCore_;
		//========================================
		// ImGui
		/// NOTE: ReleaseではEditor UIのインスタンスを生成しない。
#if ENABLE_IMGUI
		std::unique_ptr<ImGuiSetup> imguiSetup_;
		std::unique_ptr<EditorUiSystem> editorUiSystem_;
		DescriptorHandle editorViewportDescriptor_{}; // 画面効果の出力 RT を指すビューポート用 SRV。毎フレーム指し直す
		bool uiFrameOpen_ = false;
#endif
		//========================================
		// SrvSetup
		std::unique_ptr<SrvSetup> srvSetup_;
		std::unique_ptr<TextRenderer> textRenderer_;
		//========================================
		// 共通部
		// スプライトセットアップ
		std::unique_ptr<SpriteSetup> spriteSetup_;
		// パーティクルセットアップ
		std::unique_ptr<ParticleSetup> particleSetup_;
		// 3Dオブジェクセットアップ
		std::unique_ptr<Object3dSetup> object3dSetup_;
		// モデルセットアップ
		std::unique_ptr<ModelSetup> modelSetup_;
		// Skyboxセットアップ
		std::unique_ptr<SkyboxSetup> skyboxSetup_;
		// Cloudセットアップ
		std::unique_ptr<CloudSetup> cloudSetup_;
		// TrailEffectセットアップ
		std::unique_ptr<TrailEffectSetup> trailEffectSetup_;
		//========================================
		// マネージャ
		// EngineContext - NOTE: 実体はFrameworkが保持し、Sceneへは非所有参照として渡す
		EngineContext engineContext_;
		//========================================
		// マネージャ
		// カメラマネージャ
		std::unique_ptr<CameraManager> cameraManager_;
		// ラインマネージャ
		std::unique_ptr<LineManager> lineManager_;
		// テクスチャマネージャ
		std::unique_ptr<TextureManager> textureManager_;
		// 入力。WinApp のホイール通知が参照するため、Finalize でウィンドウの後に破棄する
		std::unique_ptr<Input> input_;
		// マイク入力。ウィンドウ（COM の解放）より先に破棄する
		std::unique_ptr<MicrophoneInput> microphone_;
		// モデルマネージャ
		std::unique_ptr<ModelManager> modelManager_;
		// オーディオ
		std::unique_ptr<AudioManager> audio_;
		// デバッグテキストマネージャ
		std::unique_ptr<DebugTextManager> debugTextManager_;
		//========================================
		// マネージャ
		// ポストエフェクトマネージャ
		std::unique_ptr<PostEffectManager> postEffectManager_;
		std::string shaderReloadMessage_; // 直近の「シェーダー再読込」の結果（Debug パネルの表示用）
		// ライトマネージャ
		std::unique_ptr<LightManager> lightManager_;
		// トレイルエフェクトマネージャ
		std::unique_ptr<TrailEffectManager> trailEffectManager_;
		//========================================
		// レンダラー
		Renderer renderer_;
		RenderWorld renderWorld_;
		std::chrono::steady_clock::time_point previousFrameTime_{};
		bool hasPreviousFrameTime_ = false;
	};

}
