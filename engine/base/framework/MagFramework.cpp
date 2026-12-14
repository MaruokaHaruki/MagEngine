/*********************************************************************
 * \file   MagFramework.cpp
 * \brief  エンジンフレームワークの基本クラスの実装
 *
 * \author Harukichimaru
 * \date   January 2025
 * \note   ゲームループと初期化・終了処理の実装
 *********************************************************************/
#include "MagFramework.h"
#include "Logger.h"
#include "WinApp.h"
#include "engine/render/pass/RenderContext.h"

#include <format>
#include <algorithm>
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {
	namespace {
		const char *ToString(PostEffectManager::PostEffectResourceSlot slot) {
			switch(slot) {
			case PostEffectManager::PostEffectResourceSlot::Ping:
				return "Ping";
			case PostEffectManager::PostEffectResourceSlot::Pong:
				return "Pong";
			}
			return "Unknown";
		}

		const char *ToString(PostEffectManager::PostEffectStage stage) {
			switch(stage) {
			case PostEffectManager::PostEffectStage::BeforeEffect:
				return "BeforeEffect";
			case PostEffectManager::PostEffectStage::AfterEffect:
				return "AfterEffect";
			}
			return "Unknown";
		}

		const char *ToString(PostEffectManager::PostEffectTransitionMismatchReason reason) {
			switch(reason) {
			case PostEffectManager::PostEffectTransitionMismatchReason::MissingRecordedTransition:
				return "MissingRecordedTransition";
			case PostEffectManager::PostEffectTransitionMismatchReason::UnexpectedRecordedTransition:
				return "UnexpectedRecordedTransition";
			case PostEffectManager::PostEffectTransitionMismatchReason::SlotMismatch:
				return "SlotMismatch";
			case PostEffectManager::PostEffectTransitionMismatchReason::BeforeStateMismatch:
				return "BeforeStateMismatch";
			case PostEffectManager::PostEffectTransitionMismatchReason::AfterStateMismatch:
				return "AfterStateMismatch";
			case PostEffectManager::PostEffectTransitionMismatchReason::StageMismatch:
				return "StageMismatch";
			case PostEffectManager::PostEffectTransitionMismatchReason::SequenceMismatch:
				return "SequenceMismatch";
			}
			return "Unknown";
		}

		void ReportPostEffectInternalDiagnostics(const PostEffectManager &postEffectManager) {
			const auto &plan = postEffectManager.GetResourceTransitionPlan();
			const auto &executed = postEffectManager.GetResourceTransitions();
			const PostEffectManager::PostEffectTransitionComparisonResult comparison =
				postEffectManager.CompareResourceTransitionPlanWithRecordedTransitions();

			Logger::Log(std::format("PostEffect Internal Plan: Count={}", plan.size()), Logger::LogLevel::Info);
			for(const PostEffectManager::PostEffectResourceTransition &transition : plan) {
				Logger::Log(std::format("PostEffect Internal Plan Seq={} Slot={} ResourceIndex={} Stage={} 0x{:X} -> 0x{:X}",
										transition.sequence,
										ToString(transition.slot),
										transition.resourceIndex,
										ToString(transition.stage),
										static_cast<uint32_t>(transition.beforeState),
										static_cast<uint32_t>(transition.afterState)),
							Logger::LogLevel::Info);
			}

			Logger::Log(std::format("PostEffect Internal Executed: Count={}", executed.size()), Logger::LogLevel::Info);
			for(const PostEffectManager::PostEffectResourceTransition &transition : executed) {
				Logger::Log(std::format("PostEffect Internal Executed Seq={} Slot={} ResourceIndex={} Stage={} 0x{:X} -> 0x{:X}",
										transition.sequence,
										ToString(transition.slot),
										transition.resourceIndex,
										ToString(transition.stage),
										static_cast<uint32_t>(transition.beforeState),
										static_cast<uint32_t>(transition.afterState)),
							Logger::LogLevel::Info);
			}

			Logger::Log(std::format("PostEffect Internal Mismatch: Count={} Match={}",
									comparison.mismatches.size(),
									comparison.isMatch),
						comparison.isMatch ? Logger::LogLevel::Success : Logger::LogLevel::Warning);
			for(const PostEffectManager::PostEffectTransitionMismatch &mismatch : comparison.mismatches) {
				Logger::Log(std::format("PostEffect Internal Mismatch Reason={} ExpectedSeq={} ActualSeq={}",
										ToString(mismatch.reason),
										mismatch.expected.sequence,
										mismatch.actual.sequence),
							Logger::LogLevel::Warning);
			}
		}
	}

	///=============================================================================
	///						実行
	void MagFramework::Run() {
		//========================================
		// 初期化
		try {
			Initialize();
			InitializeApplication();
			//========================================
			// メインループ
			MSG msg{};
			// メッセージがなくなるまでループ
			while (msg.message != WM_QUIT) {
				// メッセージがあれば処理
				if (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
					// メッセージ処理
					TranslateMessage(&msg);
					// メッセージ処理
					DispatchMessage(&msg);
				} else {
					// 最小化中はUI/GPU記録を始めず、復帰メッセージを待つ。
					if (win_->GetSurfaceState().IsMinimized()) { WaitMessage(); continue; }
					if (const auto size = win_->GetSurfaceState().Pending()) {
						std::string error;
						if (!dxCore_->ResizeSurface(*size, error)) {
							throw std::runtime_error(error);
						}
						// 予約slot 0を仮定する旧APIは未使用。フォントのSRVを上書きしない。
						textureManager_->RefreshRenderTextureViews();
#if ENABLE_IMGUI
						// ビューポート用 SRV は毎フレーム ImGuiPostDraw で作り直すため、ここでは書かない。
						editorUiSystem_->SetRenderSize(*size);
#endif
						win_->GetSurfaceState().Commit(*size);
					}
					const auto renderSize = dxCore_->GetRenderSize();
					cameraManager_->SetRenderAspect(static_cast<float>(renderSize.width) / renderSize.height);
					//---------------------------------------
					// 更新
					Update();
					//---------------------------------------
					// 終了リクエストがあれば終了
					if (IsEndRequest()) {
						break;
					}
					//---------------------------------------
					// 描画
					Draw();
				}
			}
			//========================================
			// 終了処理
		} catch (...) {
			// NOTE: 部分初期化時も利用側を先に終了する。
			try {
				Finalize();
			} catch (const std::exception &error) {
				// 終了処理の失敗で、起動・描画の元の例外を失わない。
				Logger::Log(error.what(), Logger::LogLevel::Error);
			}
			throw;
		}
		Finalize();
	}

	///=============================================================================
	///						初期化
	void MagFramework::Initialize() {
		///--------------------------------------------------------------
		///						 ウィンドウ生成
		win_ = std::make_unique<WinApp>();
		// ウィンドウの生成
		win_->CreateGameWindow(L"MagEngine_Ver1.4.6");

		///--------------------------------------------------------------
		///						 ダイレクトX生成
		dxCore_ = std::make_unique<DirectXCore>();
		// ダイレクトXの初期化
		dxCore_->InitializeDirectX(win_.get());

		///--------------------------------------------------------------
		///						 ポストエフェクトマネージャ
		postEffectManager_ = std::make_unique<PostEffectManager>();
		postEffectManager_->Initialize(dxCore_.get());

		///--------------------------------------------------------------
		///						 ImGuiのセットアップ
		/// COMMENT: デバッグビルドのみ ImGui を初期化してメモリ削減
#if ENABLE_IMGUI
		imguiSetup_ = std::make_unique<ImGuiSetup>();
		// ImGuiの初期化
		imguiSetup_->Initialize(win_.get(), dxCore_.get(), Style::EDITOR);
		editorUiSystem_ = std::make_unique<EditorUiSystem>();
		editorUiSystem_->Initialize();
#endif

		///--------------------------------------------------------------
		///						 入力クラス
		input_ = std::make_unique<Input>();
		input_->Initialize(win_->GetWindowClass().hInstance, win_->GetWindowHandle());
		win_->SetMouseWheelHandler([input = input_.get()](short delta) { input->OnMouseWheel(delta); });
		// マイクは作品が Start するまで開かない。COM は WinApp が初期化済み
		microphone_ = std::make_unique<MicrophoneInput>();

		///--------------------------------------------------------------
		/// 					 カメラの初期化
		cameraManager_ = std::make_unique<CameraManager>();
		cameraManager_->Initialize(input_.get());

		///--------------------------------------------------------------
		///                        デバックテキストマネージャ
		debugTextManager_ = std::make_unique<DebugTextManager>();
		debugTextManager_->Initialize(win_.get());
		// デバッグテキストマネージャの初期化（カメラ初期化後に設定）
		debugTextManager_->SetCamera(cameraManager_->GetCurrentCamera());
		// デバッグテキストの表示を有効にする
		debugTextManager_->SetDebugTextEnabled(true);

		// 初期の永続的なデバッグテキストを設定
		debugTextManager_->AddAxisLabels(); // 座標軸ラベル

		///--------------------------------------------------------------
		///						 SrvSetupクラス
		srvSetup_ = std::make_unique<SrvSetup>();
		// SrvSetupの初期化
		srvSetup_->Initialize(dxCore_.get());

		///--------------------------------------------------------------
		// 						 テクスチャマネージャ
		textureManager_ = std::make_unique<TextureManager>();
		textureManager_->Initialize(dxCore_.get(), "resources/texture/", srvSetup_.get());

		///--------------------------------------------------------------
		///						 ライトマネージャ
		lightManager_ = std::make_unique<LightManager>();
		// ライトマネージャの初期化
		lightManager_->Initialize();

		///--------------------------------------------------------------
		///						 スプライトクラス
		//========================================
		// スプライト共通部
		spriteSetup_ = std::make_unique<SpriteSetup>();
		// スプライト共通部の初期化
		spriteSetup_->Initialize(dxCore_.get(), *textureManager_);
		textRenderer_ = std::make_unique<TextRenderer>();

		///--------------------------------------------------------------
		///						 Object3D共通部
		//========================================
		// モデルマネージャの初期化
		modelManager_ = std::make_unique<ModelManager>();
		modelManager_->Initialize(dxCore_.get(), *textureManager_);
		//========================================
		// 3Dオブジェクト共通部
		object3dSetup_ = std::make_unique<Object3dSetup>();
		// 3Dオブジェクト共通部の初期化
		object3dSetup_->Initialize(dxCore_.get());
		// Object3Dのカメラ設定
		object3dSetup_->SetDefaultCamera(cameraManager_->GetCurrentCamera());
		// Object3Dのライトマネージャ設定
		object3dSetup_->SetLightManager(lightManager_.get());
		// Object3d::SetModel がモデルを探す先。Framework 所有で Object3dSetup より長く生きる
		object3dSetup_->SetModelManager(modelManager_.get());

		///--------------------------------------------------------------
		///						 Skybox共通部
		skyboxSetup_ = std::make_unique<SkyboxSetup>();
		//  Skyboxの初期化
		skyboxSetup_->Initialize(dxCore_.get(), *textureManager_);
		//  Skyboxのカメラ設定
		skyboxSetup_->SetDefaultCamera(cameraManager_->GetCurrentCamera());
		// Skyboxのライトマネージャ設定
		skyboxSetup_->SetLightManager(lightManager_.get());

		///--------------------------------------------------------------
		///						 パーティクル共通部
		particleSetup_ = std::make_unique<ParticleSetup>();
		// パーティクルセットアップの初期化
		particleSetup_->Initialize(dxCore_.get(), srvSetup_.get(), *textureManager_);
		// パーティクルのカメラ設定
		particleSetup_->SetDefaultCamera(cameraManager_->GetCurrentCamera());
		///--------------------------------------------------------------
		///						 クラウド共通部
		cloudSetup_ = std::make_unique<CloudSetup>();
		// クラウドセットアップの初期化
		cloudSetup_->Initialize(dxCore_.get());
		// CloudのライトマネージャSetup
		cloudSetup_->SetLightManager(lightManager_.get());

		///--------------------------------------------------------------
		///						 ラインマネージャ
		lineManager_ = std::make_unique<LineManager>();
		lineManager_->Initialize(dxCore_.get(), srvSetup_.get());
		// NOTE: RendererはLineRenderPass内でLineManager参照を保持するため、Pass生成前に実体を用意する。
		lineManager_->SetDefaultCamera(cameraManager_->GetCurrentCamera());

		///--------------------------------------------------------------
		///						 トレイルエフェクト共通部
		trailEffectSetup_ = std::make_unique<TrailEffectSetup>();
		// トレイルエフェクトセットアップの初期化
		trailEffectSetup_->Initialize(dxCore_.get());
		// トレイルエフェクトセットアップにSrvSetupを設定
		trailEffectSetup_->SetSrvSetup(srvSetup_.get());
		// NOTE: Scene/Overlay/PostOverlay/PostProcessの順に実行し、Present前の合成までPassで管理する。
		renderer_.Initialize(*skyboxSetup_, *object3dSetup_, *cloudSetup_, *trailEffectSetup_, *spriteSetup_, *particleSetup_, *lineManager_, *dxCore_,
			*postEffectManager_, *textureManager_, [this](Renderer &renderer) { RegisterApplicationRenderPasses(renderer); });

		///--------------------------------------------------------------
		///						 トレイルエフェクトマネージャ
		trailEffectManager_ = std::make_unique<TrailEffectManager>();
		// トレイルエフェクトマネージャの初期化
		trailEffectManager_->Initialize(trailEffectSetup_.get());

		///--------------------------------------------------------------
		///						 オーディオの初期化
		audio_ = std::make_unique<AudioManager>();
		audio_->Initialize("resources/sound/");

		///--------------------------------------------------------------
		///						 EngineContextの構築
		InitializeEngineContext();

#if ENABLE_IMGUI
		///--------------------------------------------------------------
		///						 Engine UI登録
		// UIの具体的なPanel構成はEditorUiSystemへ委譲し、Frameworkは所有中の処理だけを渡す。
		editorUiSystem_->RegisterEnginePanels(
			engineContext_,
			[this]() { DrawPostEffectImGui(); },
			[this]() { imguiSetup_->ShowPerformanceMonitor(); });
#endif


		///--------------------------------------------------------------
		///						 各種設定
#if ENABLE_IMGUI
        // 画像用SRVは永続確保し、SceneColorがPSRへ戻った後のImGui描画から参照する。
        editorViewportDescriptor_ = dxCore_->GetResourceAllocator().Allocate();
        if (!editorViewportDescriptor_.IsValid()) { throw std::runtime_error("画像用Descriptorを確保できません"); }
        WriteEditorViewportDescriptor();
        // NOTE: ImGui の画面が BackBuffer を覆うため、画面効果の最終段も中間 RT へ書き、効果後の画像をビューポートに出す。
        postEffectManager_->SetOutputToTexture(true);
        editorUiSystem_->SetSceneTexture([this] { return editorViewportDescriptor_.gpuHandle.ptr; });
#endif
		// ライトマネージャへラインマネージャポインタの受け渡し
		lightManager_->SetLineManager(lineManager_.get());

	}

	///=============================================================================
	///						EngineContextの構築
	void MagFramework::InitializeEngineContext() {
		// 処理内容：Framework 所有のサービスを Context へ集約する
		// 理由：Scene・Host・Component が同じ経路でサービスを受け取り、差し替えられるようにするため
		engineContext_.input = input_.get();
		engineContext_.microphone = microphone_.get();
		engineContext_.cameraManager = cameraManager_.get();
		engineContext_.lightManager = lightManager_.get();
		engineContext_.textureManager = textureManager_.get();
		engineContext_.modelManager = modelManager_.get();
		engineContext_.audio = audio_.get();
		engineContext_.graphics = dxCore_.get();
		engineContext_.spriteSetup = spriteSetup_.get();
		engineContext_.object3dSetup = object3dSetup_.get();
		engineContext_.particleSetup = particleSetup_.get();
		engineContext_.skyboxSetup = skyboxSetup_.get();
		engineContext_.cloudSetup = cloudSetup_.get();
		engineContext_.trailEffectSetup = trailEffectSetup_.get();
		engineContext_.trailEffectManager = trailEffectManager_.get();
		engineContext_.debugTextManager = debugTextManager_.get();
		engineContext_.lineManager = lineManager_.get();
		engineContext_.textRenderer = textRenderer_.get();
		engineContext_.postEffects = postEffectManager_.get();
#if ENABLE_IMGUI
		engineContext_.editorUiSystem = editorUiSystem_.get();
#endif
		engineContext_.Validate();
	}

	///=============================================================================
	///						更新
	void MagFramework::Update() {
#if ENABLE_IMGUI
        input_->Update();
        input_->SetUiInputReadEnabled(true);
        try { ImGuiPreDraw(); } catch (...) { input_->SetUiInputReadEnabled(false); throw; }
        input_->SetUiInputReadEnabled(false);
        auto viewportState = editorUiSystem_->GetViewport().GetInputState();
        viewportState.allowInput = viewportState.allowInput && GetForegroundWindow() == win_->GetWindowHandle();
        input_->SetApplicationViewport(viewportState);
#endif
		const auto currentFrameTime = std::chrono::steady_clock::now();
		float rawDeltaTime = 1.0f / 60.0f;
		if (hasPreviousFrameTime_) {
			rawDeltaTime = std::chrono::duration<float>(currentFrameTime - previousFrameTime_).count();
		}
#if !ENABLE_IMGUI
		input_->Update();
#endif
		microphone_->Update();
		previousFrameTime_ = currentFrameTime;
		hasPreviousFrameTime_ = true;
		const FrameTime frameTime = FrameTime::Create(rawDeltaTime);
		//========================================
		// デバックカメラの呼び出し1,2
#ifdef _DEBUG
		if (input_->PushKey(DIK_1)) {
			cameraManager_->SetCurrentCamera("DebugCamera");
		}
		if (input_->PushKey(DIK_2)) {
			cameraManager_->SetCurrentCamera("DefaultCamera");
		}
#endif

		//========================================
		// カメラの更新
		cameraManager_->UpdateAll(*lineManager_, frameTime.unscaledDeltaTime);
		const auto bindRenderCamera = [this](Camera *camera) {
			debugTextManager_->SetCamera(camera);
			lineManager_->SetDefaultCamera(camera);
			object3dSetup_->SetDefaultCamera(camera);
			particleSetup_->SetDefaultCamera(camera);
			skyboxSetup_->SetDefaultCamera(camera);
			trailEffectSetup_->SetDefaultCamera(camera);
		};
		auto *cameraBeforeApplication = cameraManager_->GetCurrentCamera();
		bindRenderCamera(cameraBeforeApplication);

		//========================================
		// デバックテキストの更新（カメラ更新後に実行）
		debugTextManager_->Update();

		//========================================
		// ラインの更新
		lineManager_->Update();

		//=========================================
		// ライトの可視化
		lightManager_->Update();

		//========================================
		// トレイルエフェクトマネージャの更新
		trailEffectManager_->Update(frameTime.unscaledDeltaTime);

		//========================================
		// アプリケーションの更新
		UpdateApplication(frameTime);
		// 再生停止やゲーム側の切替が描画登録の直前に起きても、描画先を同じカメラへ揃える。
		if (auto *camera = cameraManager_->GetCurrentCamera(); camera != cameraBeforeApplication) {
			bindRenderCamera(camera);
		}
	}

	///=============================================================================
	///						終了処理
	void MagFramework::Finalize() {
#if ENABLE_IMGUI
		if (uiFrameOpen_) { ImGuiPostDraw(); }
#endif
		// GPUが参照中のリソースを各マネージャが解放しないよう、破棄前に同期する
		if (dxCore_) {
			dxCore_->WaitForGpuIdle(true);
		}
		//========================================
		// 利用側のSceneとUIをEngineサービスより先に解除する
		FinalizeApplication();
		// COMMENT: ImGui 条件付き終了処理
#if ENABLE_IMGUI
		if (editorUiSystem_) {
			editorUiSystem_->Finalize();
			editorUiSystem_.reset();
		}
		// ImGuiの終了処理
		if (imguiSetup_) {
			imguiSetup_->Finalize();
			imguiSetup_.reset();
		}
#endif // ENABLE_IMGUI
		//========================================
		// トレイルエフェクトの終了処理
		trailEffectManager_.reset();
		if (textRenderer_) { textRenderer_->Finalize(); textRenderer_.reset(); }
		trailEffectSetup_.reset();
		//========================================
		// ライトマネージャの終了処理
		if (lightManager_) {
			lightManager_->Finalize();
			lightManager_.reset();
		}
		//========================================
		// デバッグテキストの終了処理
		if (debugTextManager_) {
			debugTextManager_->Finalize();
			debugTextManager_.reset();
		}
		//========================================
		// audioの終了処理
		audio_.reset(); // デストラクターが Finalize する
		// WinApp が COM を解放する前に機器を閉じる
		microphone_.reset();
		//========================================
		// テクスチャマネージャの終了処理
		if (textureManager_) {
			textureManager_->Finalize();
			textureManager_.reset();
		}
		//========================================
		// モデルマネージャの終了処理
		if (modelManager_) {
			modelManager_->Finalize();
			modelManager_.reset();
		}
		//========================================
		// ラインマネージャの終了処理
		if (lineManager_) {
			lineManager_->Finalize();
			lineManager_.reset();
		}
		//========================================
		// 共通描画セットアップの終了処理
		cloudSetup_.reset();
		skyboxSetup_.reset();
		object3dSetup_.reset();
		particleSetup_.reset();
		spriteSetup_.reset();
		postEffectManager_.reset();
		srvSetup_.reset();
		//========================================
		// カメラマネージャの終了処理
		if (cameraManager_) {
			cameraManager_->Finalize();
			cameraManager_.reset();
		}
		//========================================
		// ダイレクトX
		if (dxCore_) {
			dxCore_->ReleaseDirectX();
#ifdef _DEBUG
			// NOTE: D3D12の簡易終了レポートでは所有元を追いづらいため、標準Live Objectレポートを明示する。
			dxCore_->CheckResourceLeaks();
#endif
			dxCore_.reset();
		}
		//========================================
		// ウィンドウの終了
		if (win_) {
			win_->CloseWindow();
			win_.reset();
		}
		// ウィンドウのホイール通知が参照するため、ウィンドウより後に破棄する。
		input_.reset();
	}

	///=============================================================================
	///                        レンダーテクスチャ前処理
	void MagFramework::RenderPreDraw() {
		renderer_.BeginFrameBarrierRecording();
		dxCore_->RenderTexturePreDraw();
		srvSetup_->PreDraw();
	}

	///=============================================================================
	///                        レンダーテクスチャ後処理
	void MagFramework::RenderPostDraw() {
		dxCore_->RenderTexturePostDraw();
	}

	///=============================================================================
	///						フレームワーク共通後処理
	void MagFramework::PostDraw() {
		//========================================
		// COMMENT: ImGui 条件付き描画
#if ENABLE_IMGUI
		// ImGui描画
		imguiSetup_->Draw();
#endif // ENABLE_IMGUI
		//========================================
		// ループ後処理
		dxCore_->PostDraw();
		renderer_.ValidateFrameBarriers();
	}

	///=============================================================================
	///						ImGuiの更新前処理
	void MagFramework::ImGuiPreDraw() {
		//========================================
		// COMMENT: デバッグビルドのみ ImGui フレーム開始
#if ENABLE_IMGUI
		imguiSetup_->Begin();
		uiFrameOpen_ = true;
#ifdef _DEBUG
		// NOTE: 個別Debug UIはEditorUiSystemへ登録し、Frameworkは実行入口だけを持つ。
		if (editorUiSystem_) {
			editorUiSystem_->Draw();
		}
#endif // DEBUG
#endif // ENABLE_IMGUI
	}

	///=============================================================================
	///						ImGuiの更新後処理
	void MagFramework::ImGuiPostDraw() {
		//========================================
		// COMMENT: デバッグビルドのみ ImGui フレーム終了
#if ENABLE_IMGUI
		if (!uiFrameOpen_) { return; }
		// 画面効果の段数で出力 RT が変わるため、このフレームの出力を ImGui の描画直前に指す。
		WriteEditorViewportDescriptor();
		imguiSetup_->End();
		uiFrameOpen_ = false;
#endif // ENABLE_IMGUI
	}
#if ENABLE_IMGUI
	void MagFramework::WriteEditorViewportDescriptor() {
		// WARNING: 前フレームの GPU がこの SRV を読み終えていることは EndFrame の同フレーム Fence 待機に依存する。
		D3D12_SHADER_RESOURCE_VIEW_DESC view{};
		view.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		view.Texture2D.MipLevels = 1;
		const auto output = dxCore_->GetRenderTextureResource(postEffectManager_->GetOutputIndex());
		dxCore_->GetDevice()->CreateShaderResourceView(output.Get(), &view, editorViewportDescriptor_.cpuHandle);
	}
#endif // ENABLE_IMGUI

	///=============================================================================
	///						Sceneフェーズ描画
	void MagFramework::OpaqueRender() {
		renderWorld_.Clear();
		if (textRenderer_) { textRenderer_->BeginFrame(); }
		RegisterApplicationRenderables(renderWorld_);
		// NOTE: World/HUDで描画順と深度方針を分けるため、同じLineManager参照をモード付きで登録する。
		renderWorld_.AddLine(LineRenderItem{lineManager_.get(), 0, true, LineRenderMode::World});
		renderWorld_.AddLine(LineRenderItem{lineManager_.get(), 1, true, LineRenderMode::Hud});
		lineManager_->SetRenderWorldLineItemCount(static_cast<uint32_t>(renderWorld_.GetLineItems().size()));

		auto commandList = dxCore_->GetCommandList();
		assert(commandList);
		RenderContext renderContext{*commandList.Get()};
		renderer_.ExecutePhase(RenderPhase::Scene, renderContext, renderWorld_);
	}

	///=============================================================================
	///						指定フェーズのRenderPass描画
	void MagFramework::ExecuteRenderPhase(RenderPhase phase) {
		auto commandList = dxCore_->GetCommandList();
		assert(commandList);
		RenderContext renderContext{*commandList.Get()};
		renderer_.ExecutePhase(phase, renderContext, renderWorld_);
	}

	///=============================================================================
	///						シェーダー再読込
	bool MagFramework::ReloadShaders(std::string &errors) {
		// NOTE: 差し替える PSO を GPU が参照していないことを保証してから作り直す。
		dxCore_->WaitForGpuIdle();
		errors.clear();
		const auto reload = [&errors](const char *name, auto &setup) {
			try {
				setup.ReloadPipeline();
			} catch (const std::exception &exception) {
				errors += std::string(name) + ": " + exception.what() + "\n";
			}
		};
		reload("Sprite", *spriteSetup_);
		reload("Object3d", *object3dSetup_);
		reload("Particle", *particleSetup_);
		reload("Skybox", *skyboxSetup_);
		reload("Cloud", *cloudSetup_);
		reload("Trail", *trailEffectSetup_);
		reload("Line", lineManager_->GetLineSetup());
		postEffectManager_->ReloadPipelines(errors);
		if (!errors.empty()) { Logger::Log("Shader reload failed:\n" + errors, Logger::LogLevel::Error); }
		return errors.empty();
	}

	///=============================================================================
	///						ポストエフェクトのImGui描画
	void MagFramework::DrawPostEffectImGui() {
		// Windowの所有と表示状態はEditorUiSystemへ委譲し、ここではRendering設定だけを描画する。
		// NOTE: 掛ける効果と順序はシーン文書が持つ。編集は制作画面の「画面効果」パネルで行う。
		ImGui::Text("Active post effects: %zu", postEffectManager_->GetActiveEffectCount());

#ifdef _DEBUG
		//========================================
		// シェーダー再読込
		ImGui::SeparatorText("シェーダー");
		if (ImGui::Button("シェーダー再読込")) {
			std::string errors;
			shaderReloadMessage_ = ReloadShaders(errors) ? "全シェーダーを再読込しました" : errors;
		}
		if (!shaderReloadMessage_.empty()) { ImGui::TextWrapped("%s", shaderReloadMessage_.c_str()); }

		//========================================
		// 描画パスの確認（実行順。PostProcess は止められない）
		ImGui::SeparatorText("描画パス");
		for (const RenderPassEntry &entry : renderer_.GetPasses()) {
			bool enabled = entry.enabled;
			const std::string label = std::format("{} / {} ({})##pass{}", ToString(entry.phase), ToString(entry.id), entry.order, static_cast<int>(entry.id));
			ImGui::BeginDisabled(entry.phase == RenderPhase::PostProcess);
			if (ImGui::Checkbox(label.c_str(), &enabled)) { renderer_.SetPassEnabled(entry.id, enabled); }
			ImGui::EndDisabled();
		}
#endif // _DEBUG

#ifdef _DEBUG
		ImGui::Separator();
		ImGui::Text("RenderGraph barriers: %zu", renderer_.GetRenderGraph().GetManualBarriers().size());
		const std::vector<PostEffectManager::PostEffectResourceTransition> &plan = postEffectManager_->GetResourceTransitionPlan();
		const std::vector<PostEffectManager::PostEffectResourceTransition> &transitions = postEffectManager_->GetResourceTransitions();
		const PostEffectManager::PostEffectTransitionComparisonResult comparison =
			postEffectManager_->CompareResourceTransitionPlanWithRecordedTransitions();
		ImGui::Text("PostEffect internal plan: %zu", plan.size());
		ImGui::Text("PostEffect internal executed: %zu", transitions.size());
		ImGui::Text("PostEffect internal mismatch: %zu", comparison.mismatches.size());
		for(size_t i = 0; i < transitions.size(); ++i) {
			const PostEffectManager::PostEffectResourceTransition &transition = transitions[i];
			// NOTE: PostEffect内部遷移は簡易RenderGraph外なので、Smoke Test用に直近フレームの実行結果だけ見せる。
			ImGui::Text("Transition %zu: Seq=%u %s[%u] %s 0x%X -> 0x%X",
						i,
						transition.sequence,
						ToString(transition.slot),
						transition.resourceIndex,
						ToString(transition.stage),
						static_cast<uint32_t>(transition.beforeState),
						static_cast<uint32_t>(transition.afterState));
		}
		if(ImGui::Button("Report Render Diagnostics")) {
			renderer_.ReportSmokeTestDiagnostics();
			ReportPostEffectInternalDiagnostics(*postEffectManager_);
			if(lineManager_) {
				lineManager_->ReportDiagnostics();
			}
			if(dxCore_) {
				dxCore_->ReportDebugMessages();
			}
		}
#endif

	}
	///=============================================================================
	///						描画
	void MagFramework::Draw() {
		//========================================
		// レンダーテクスチャ前処理
		MagFramework::RenderPreDraw();

		//========================================
		// Sceneフェーズ描画（Skybox/Opaque/Cloud/Trail）
		MagFramework::OpaqueRender();

		//========================================
		// Overlayフェーズ描画（Sprite）
		MagFramework::ExecuteRenderPhase(RenderPhase::Overlay);

		//========================================
		// Overlay後フェーズ描画（Particleなど）
		MagFramework::ExecuteRenderPhase(RenderPhase::PostOverlay);

		//========================================
		// レンダーテクスチャ後処理
		MagFramework::RenderPostDraw();

		//========================================
		// PostProcessフェーズ描画（SceneColorからPresentColorへ合成）
		MagFramework::ExecuteRenderPhase(RenderPhase::PostProcess);

		MagFramework::ImGuiPostDraw();

		//========================================
		// 描画後処理
		MagFramework::PostDraw();
	}
}
