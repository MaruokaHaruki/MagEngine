/*********************************************************************
 * \file SceneHost.cpp
 * \brief フレーム境界で編集値を実体へ適用し、既存ゲームと分離する
 *********************************************************************/
#include "SceneHost.h"
#include "application/scene/GameScene.h"
#include "application/scene/SceneSources.h"
#include "CameraManager.h"
#include "DirectXCore.h"
#include "ModelManager.h"
#include "EditorUiSystem.h"
#include "LineManager.h"
#include "MicrophoneInput.h"
#include "Input.h"
#include "WinApp.h"
#include "PostEffectManager.h"
#include "engine/scene/types/BuiltinObjectTypes.h"
#include <cmath>
#ifdef _DEBUG
#include "imgui.h"
#endif
#include <commdlg.h>
#include <shellapi.h>
#include <limits>
#include <algorithm>
#include <stdexcept>
#pragma comment(lib, "comdlg32.lib")

namespace MagEngine {
	///=============================================================================
	/// 初期化と型の接続
	void SceneHost::Initialize(const EngineContext &context, const LaunchOptions &options) {
		context_ = &context; options_ = options;
		store_ = std::make_unique<SceneDocumentStore>(options.projectRoot, &registry_, &context.postEffects->GetRegistry());
		panels_ = std::make_unique<EditorPanels>(document_, saved_, history_, session_, registry_, options.projectRoot, &context.postEffects->GetRegistry());
		// NOTE: 同梱の型を先に登録し、作品側の型を後から足す（同じ ID は先勝ちで拒否される）。
		if (!RegisterBuiltinObjectTypes(registry_, context, options.projectRoot)) { throw std::runtime_error("同梱の配置型を登録できません"); }
		if (typeRegistration_) { typeRegistration_(registry_, context); }
		if (!options.scene.empty() && !OpenScene(options.projectRoot / options.scene) && !options.editor) {
			throw std::runtime_error(panels_->error);
		}
		if (options_.editor) { context.cameraManager->SetViewportCamera(&camera_); }
		panels_->actions.save = [this] { request_ = Request::Save; };
		panels_->actions.saveAs = [this] { request_ = Request::SaveAs; };
		panels_->actions.newScene = [this] { request_ = Request::NewScene; };
		panels_->actions.deleteScene = [this] { request_ = Request::DeleteScene; };
		panels_->actions.openSceneSource = [this] {
			if (sceneSourcePath_.empty()) { return; }
			const auto owner = context_->graphics->GetWinApp().GetWindowHandle();
			const auto result = ShellExecuteW(owner, L"open", sceneSourcePath_.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
			if (reinterpret_cast<INT_PTR>(result) <= 32) {
				panels_->error = "C++ を開けません。ファイルメニューに表示されたパスをエディターで開いてください";
			}
		};
		panels_->actions.load = [this] { request_ = Request::Load; };
		panels_->actions.importBlender = [this] { request_ = Request::Import; };
		panels_->actions.play = [this] { request_ = Request::Play; };
		panels_->actions.stop = [this] { request_ = Request::Stop; };
		panels_->actions.bounds = [this](const auto &record) { return Bounds(record); };
		panels_->actions.moveDuringPlay = [this](SceneObjectId id, MagMath::Vector3 target) {
			if (!runtimeWorld_) { return; }
			const auto handle = runtimeWorld_->Find(id);
			if (const auto *transform = runtimeWorld_->TryGetTransform(handle)) {
				try {
					auto delta = target - transform->translate;
					auto &document = session_.Runtime();
					const auto *record = FindObject(document, id);
					if (record && record->typeId == "sprite" && record->settings.value("mode", 0) != 0) {
						delta = SpatialSpriteWorldDelta(*record, document, delta);
					}
					runtimeWorld_->MoveAndCollide(handle, delta);
				} catch (const std::exception &error) {
					panels_->error = error.what();
				}
			}
		};
		panels_->actions.rotateDuringPlay = [this](SceneObjectId id, MagMath::Vector3 radians) {
			if (runtimeWorld_) { runtimeWorld_->SetRotation(runtimeWorld_->Find(id), radians); }
		};
		panels_->actions.useGameCamera = [this](bool enabled) {
			context_->cameraManager->SetViewportCamera(enabled ? nullptr : &camera_);
		};
#ifdef _DEBUG
		if (options.editor) {
			panels_->Register(*context.editorUiSystem);
		}
#endif
		if (!hasApplied_) {
			std::string error;
			// 読込失敗時も編集画面を開けるようにし、原因はパネルに残す。
			if (!ApplyDocument(document_, error)) { throw std::runtime_error(error); }
		}
	}
	ObjectBounds SceneHost::Bounds(const SceneObjectRecord &record) const {
		// NOTE: 設定から決まる境界は記述子、読み込んだ資産から決まる境界は描画実体が持つ。
		if (const auto *type = registry_.Find(record.typeId); type && type->getBounds) { return type->getBounds(record); }
		const auto found = bounds_.find(record.id); return found == bounds_.end() ? ObjectBounds{} : found->second;
	}
	bool SceneHost::ApplyDocument(const SceneDocument &document, std::string &error) {
		if (!store_->ValidateAssets(document, error)) { return false; }
		try {
			bool sameModels = hasApplied_ && document.objects.size() == applied_.objects.size();
			for (const auto &record : document.objects) {
				const auto *previous = FindObject(applied_, record.id);
				if (!previous || registry_.NeedsRecreate(*previous, record)) { sameModels = false; }
			}
			if (sameModels) {
				applied_ = document; error.clear(); return true;
			}
			// GPUが参照中のObject3d定数バッファを交換・破棄しない。
			// 既存実体は型とモデルが一致する場合に再利用する。
			std::map<SceneObjectId, std::unique_ptr<SceneRenderable>> candidate;
			std::map<SceneObjectId, ObjectBounds> bounds;
			std::vector<SceneObjectId> retained;
			for (const auto &record : document.objects) {
				const auto *type = registry_.Find(record.typeId);
				if (!type) { error = record.typeId + ": 型が未登録です"; return false; }
				const auto *previous = hasApplied_ ? FindObject(applied_, record.id) : nullptr;
				if (previous && !registry_.NeedsRecreate(*previous, record)) {
					bounds.emplace(record.id, bounds_.at(record.id));
					retained.push_back(record.id);
					continue;
				}
				if (!type->create) { error = record.typeId + ": 実体の生成処理が未登録です"; return false; }
				auto object = type->create(record); if (!object) { error = record.name + ": 実体を生成できません"; return false; }
				bounds[record.id] = object->GetBounds(); candidate.emplace(record.id, std::move(object));
			}
			auto applied = document;
			if (retained.size() != objects_.size()) { context_->graphics->WaitForGpuIdle(); }
			for (const auto id : retained) { candidate.insert(objects_.extract(id)); }
			objects_ = std::move(candidate);
			bounds_ = std::move(bounds);
			applied_ = std::move(applied);
			hasApplied_ = true;
			error.clear();
			return true;
		} catch (const std::exception &e) { error = e.what(); return false; }
	}
	///=============================================================================
	/// 実行中の姿勢反映
	bool SceneHost::TryApplyTransforms(const SceneDocument &document) {
		if (!hasApplied_ || document.nextId != applied_.nextId || document.objects.size() != applied_.objects.size() || document.postEffects != applied_.postEffects ||
			!IsValidObjectTransform(document.camera)) { return false; }
		// 外部登録型は独自の姿勢制約を持てるため、通常の検証を通す。
		for (size_t index = 0; index < document.objects.size(); ++index) {
			const auto &record = document.objects[index];
			const auto *type = registry_.Find(record.typeId);
			if (!type || !type->transformOnlyUpdate ||
				!EqualObjectConfiguration(record, applied_.objects[index]) || !IsValidObjectTransform(record.transform)) {
				return false;
			}
		}
		// 全件が有効と分かってから反映し、不正な姿勢による部分更新を防ぐ。
		applied_.camera = document.camera;
		for (size_t index = 0; index < document.objects.size(); ++index) {
			applied_.objects[index].transform = document.objects[index].transform;
		}
		return true;
	}
	///=============================================================================
	/// 保存と状態切替はフレーム境界で行う
	bool SceneHost::Save(bool choosePath) {
		try {
			auto destination = scenePath_;
			bool replaceExisting = false;
			if (choosePath || destination.empty() || requiresSaveAs_) {
				const auto scenesRoot = options_.projectRoot / "resources/config/scenes";
				std::filesystem::create_directories(scenesRoot);
				const auto initialFolder = !scenePath_.empty() && !requiresSaveAs_ ? scenePath_.parent_path() : scenesRoot;
				const auto initialName = scenePath_.empty() ? std::wstring(L"scene.json") : scenePath_.filename().wstring();
				wchar_t filename[32768]{};
				initialName.copy(filename, std::size(filename) - 1);
				OPENFILENAMEW dialog{};
				dialog.lStructSize = sizeof(dialog);
				dialog.hwndOwner = context_->graphics->GetWinApp().GetWindowHandle();
				dialog.lpstrFile = filename;
				dialog.nMaxFile = static_cast<DWORD>(std::size(filename));
				dialog.lpstrInitialDir = initialFolder.c_str();
				dialog.lpstrFilter = L"JSON\0*.json\0";
				dialog.lpstrDefExt = L"json";
				dialog.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
				if (!GetSaveFileNameW(&dialog)) {
					if (CommDlgExtendedError()) { panels_->error = "保存先の選択画面を開けません"; }
					return false;
				}
				destination = filename;
				if (_wcsicmp(destination.extension().c_str(), L".json") != 0) {
					panels_->error = "シーンは拡張子 .json で保存してください";
					return false;
				}
				// 通常の上書きは読込時点からの変更を照合する。別の既存ファイルを選んだ場合だけ確認する。
				std::error_code samePathError;
				const bool exists = std::filesystem::exists(destination);
				const bool samePath = exists && !scenePath_.empty() && std::filesystem::equivalent(destination, scenePath_, samePathError);
				if (samePath && requiresSaveAs_) {
					panels_->error = "旧形式の原本を残すため、別の保存先を選んでください";
					return false;
				}
				if (exists && !samePath) {
					const auto message = std::wstring(L"次のファイルを置き換えますか？\n") + destination.native();
					if (MessageBoxW(dialog.hwndOwner, message.c_str(), L"MagEngine シーン保存", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) { return false; }
					replaceExisting = true;
				}
			}
			if (!store_->Save(destination, document_, panels_->error, replaceExisting)) { return false; }
			scenePath_ = std::move(destination);
			requiresSaveAs_ = false;
			saved_ = document_;
			UpdateSceneLabel();
			EnsureCurrentSceneSource();
			return true;
		} catch (const std::exception &error) {
			panels_->error = error.what();
			return false;
		}
	}
	bool SceneHost::OpenScene(const std::filesystem::path &path, bool importBlender, bool allowExternal) {
		SceneDocument candidate;
		bool requiresSaveAs = importBlender;
		// 描画実体の生成まで成功してから、外部変更の照合に使う読込時点を更新する。
		auto candidateStore = *store_;
		const bool loaded = importBlender ? candidateStore.ImportBlender(path, candidate, panels_->error)
			: candidateStore.Load(path, candidate, panels_->error, &requiresSaveAs, allowExternal);
		if (!loaded || !ApplyDocument(candidate, panels_->error)) { return false; }
		*store_ = std::move(candidateStore);
		document_ = std::move(candidate);
		saved_ = importBlender ? SceneDocument{} : document_;
		scenePath_ = path;
		requiresSaveAs_ = requiresSaveAs;
		history_.Reset();
		panels_->selected = 0;
		UpdateSceneLabel();
		EnsureCurrentSceneSource();
		return true;
	}
	void SceneHost::UpdateSceneLabel() {
		auto path = scenePath_.lexically_relative(options_.projectRoot);
		if (path.empty() || *path.begin() == "..") { path = scenePath_; }
		const auto text = path.generic_u8string();
		panels_->sceneName.assign(text.begin(), text.end());
		if (requiresSaveAs_) { panels_->sceneName += "（変換済み・別名保存）"; }
	}
	///=============================================================================
	/// 制作シーンと専用 C++ ソースの管理
	void SceneHost::EnsureCurrentSceneSource() {
		panels_->sceneNotice.clear();
		panels_->sceneSourceName.clear();
		sceneSourcePath_.clear();
		panels_->canDeleteScene = options_.editor && !scenePath_.empty() && !requiresSaveAs_;
		if (!panels_->canDeleteScene) { return; }
		std::error_code fileError;
		if (!std::filesystem::is_regular_file(options_.projectRoot / "MagEngine.vcxproj", fileError)) { return; }
		std::filesystem::path source;
		bool created = false;
		std::string error;
		if (!EnsureSceneSource(options_.projectRoot, scenePath_, source, created, error)) {
			panels_->sceneNotice = "シーン用 C++ の準備に失敗しました: " + error;
			return;
		}
		const auto relative = source.lexically_relative(options_.projectRoot).generic_u8string();
		panels_->sceneSourceName.assign(relative.begin(), relative.end());
		sceneSourcePath_ = std::move(source);
		if (created) {
			InvalidateSceneRegistration(ProjectRelativeScenePath(options_.projectRoot, scenePath_));
			panels_->sceneNotice = "シーン用 C++ を生成しました。Play で動かすには再ビルドしてください。";
		}
	}
	void SceneHost::ResetToEmptyScene() {
		document_ = {};
		saved_ = {};
		scenePath_.clear();
		requiresSaveAs_ = false;
		hasApplied_ = false;
		history_.Reset();
		panels_->selected = 0;
		panels_->sceneName.clear();
		EnsureCurrentSceneSource();
	}
	void SceneHost::DeleteCurrentScene() {
		if (!panels_->canDeleteScene || session_.IsRunning()) { return; }
		if (!session_.Pending().empty()) {
			panels_->error = "削除の前に Play 中の変更の反映候補を確定してください";
			return;
		}
		const std::wstring question = L"開いているシーンと専用 C++ を .magengine/DeletedScenes へ移動しますか？\n未保存の編集は破棄されます。\n\n";
		const auto message = question + scenePath_.native();
		const auto owner = context_->graphics->GetWinApp().GetWindowHandle();
		if (MessageBoxW(owner, message.c_str(), L"MagEngine シーン削除", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) { return; }
		std::filesystem::path archive;
		std::error_code pathError;
		const auto canonicalPath = std::filesystem::weakly_canonical(scenePath_, pathError);
		if (pathError) { panels_->error = "削除元のシーンパスを解決できません"; return; }
		if (!ArchiveSceneFiles(options_.projectRoot, scenePath_, archive, panels_->error)) { return; }
		InvalidateSceneRegistration(ProjectRelativeScenePath(options_.projectRoot, scenePath_));
		store_->ForgetArchivedFile(canonicalPath);
		ResetToEmptyScene();
		const auto relative = archive.lexically_relative(options_.projectRoot).generic_u8string();
		panels_->sceneNotice = "シーンを退避しました: " + std::string(relative.begin(), relative.end());
	}
	bool SceneHost::CanClose() {
		if (!panels_) { return true; }
		panels_->FinishEditing();
		if (!session_.Pending().empty()) { StopRuntime(); panels_->error = "制作操作の反映候補を選んで反映するか、残りを破棄してください"; return false; }
		if (EqualDocument(document_, saved_)) { return true; }
		const wchar_t *question = L"シーンに未保存の変更があります。保存しますか？\nはい: 保存 / いいえ: 破棄 / キャンセル: 編集を続ける";
		const auto window = context_->graphics->GetWinApp().GetWindowHandle();
		const auto result = MessageBoxW(window, question, L"MagEngine シーン編集", MB_YESNOCANCEL | MB_ICONQUESTION);
		if (result == IDCANCEL) { return false; }
		if (result == IDYES) { return Save(); }
		return true;
	}
	void SceneHost::SetSceneFactory(SceneFactory factory) {
		sceneFactory_ = std::move(factory);
		if (!options_.editor && !StartRuntime()) {
			throw std::runtime_error(panels_->error);
		}
	}
	bool SceneHost::StartRuntime() {
		if (!session_.Start(document_, panels_->error)) { return false; }
		hasApplied_ = false;
		try {
			// 通常起動と編集画面の再生で同じ初期姿勢を使い、シーン側は OnEnter から上書きできる。
			if (auto *camera = context_->cameraManager->GetCamera("DefaultCamera")) {
				camera->SetTransform(session_.Runtime().camera);
				camera->Update();
			}
			runtimeWorld_ = std::make_unique<World>(session_.Runtime(),
				[this, cache = std::map<std::string, ObjectBounds>{}](const SceneObjectRecord &record) mutable {
					auto found = cache.find(record.modelPath);
					if (found == cache.end()) {
						found = cache.emplace(record.modelPath, LoadModelBounds(*context_, record.modelPath)).first;
					}
					const auto &bounds = found->second;
					const auto size = bounds.max - bounds.min;
					constexpr float minimum = 0.001f;
					return std::pair{(bounds.min + bounds.max) * 0.5f,
						MagMath::Vector3{(std::max)(size.x, minimum), (std::max)(size.y, minimum), (std::max)(size.z, minimum)}};
				});
			runtimeWorld_->SetEngine(context_);
			runtimeWorld_->SetSpawnValidator([this](const SceneDocument &candidate, std::string &error) {
				return store_->ValidateAssets(candidate, error);
			});
			runtimeScene_ = sceneFactory_ ? sceneFactory_(scenePath_) : nullptr;
			if (runtimeScene_ && !runtimeScene_->OnEnter(*runtimeWorld_, panels_->error)) {
				if (panels_->error.empty()) { panels_->error = "ゲームシーンを開始できません"; }
				StopRuntime();
				return false;
			}
			if (ApplyDocument(session_.Runtime(), panels_->error)) { return true; }
		} catch (const std::exception &e) {
			panels_->error = e.what();
		}
		StopRuntime();
		return false;
	}
	void SceneHost::StopRuntime() {
		runtimeScene_.reset();
		runtimeWorld_.reset();
		runtimeStep_.Reset();
		runtimeWasPaused_ = false;
		context_->input->EndSimulationTick();
		// 作品が開いたマイクを再生の外まで開いたままにしない。
		context_->microphone->Stop();
		session_.Stop();
		hasApplied_ = false;
		if (options_.editor && panels_) {
			panels_->useGameCamera = false;
			context_->cameraManager->SetViewportCamera(&camera_);
		}
	}
	void SceneHost::ProcessRequest() {
		const auto request = request_; request_ = Request::None;
		if (request == Request::None) { return; }
		if (request == Request::Save || request == Request::SaveAs) { Save(request == Request::SaveAs); return; }
		if (request == Request::Stop) { StopRuntime(); return; }
		if (request == Request::Play) { StartRuntime(); return; }
		if (request == Request::DeleteScene) { DeleteCurrentScene(); return; }
		if (!CanClose()) { return; }
		if (request == Request::NewScene) {
			ResetToEmptyScene();
			return;
		}
		const auto initialFolder = scenePath_.empty() ? options_.projectRoot / "resources/config/scenes" : scenePath_.parent_path();
		wchar_t filename[32768]{};
		OPENFILENAMEW dialog{};
		dialog.lStructSize = sizeof(dialog);
		dialog.hwndOwner = context_->graphics->GetWinApp().GetWindowHandle();
		dialog.lpstrFile = filename;
		dialog.nMaxFile = static_cast<DWORD>(std::size(filename));
		dialog.lpstrInitialDir = initialFolder.c_str();
		dialog.lpstrFilter = L"JSON\0*.json\0";
		dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
		if (GetOpenFileNameW(&dialog)) {
			OpenScene(filename, request == Request::Import, true);
		} else if (CommDlgExtendedError()) {
			panels_->error = "読込元の選択画面を開けません";
		}
	}
	void SceneHost::Update(const FrameTime &frameTime) {
		const auto renderSize = context_->graphics->GetRenderSize();
		if (renderSize.width && renderSize.height) {
			camera_.SetAspectRatio(static_cast<float>(renderSize.width) / renderSize.height);
		}
		ProcessRequest();
		if (runtimeWorld_ && session_.IsPaused()) {
			runtimeStep_.Reset();
			runtimeWasPaused_ = true;
			context_->input->EndSimulationTick();
		} else if (runtimeWorld_ && !std::exchange(runtimeWasPaused_, false)) {
			try {
				auto &input = *context_->input;
				input.CaptureSimulationInput();
				const auto tickTime = FrameTime::Create(static_cast<float>(FixedStep::kSeconds));
				const int ticks = runtimeStep_.Advance(frameTime.unscaledDeltaTime);
				for (int tick = 0; tick < ticks; ++tick) {
					input.BeginSimulationTick();
					if (runtimeScene_) { runtimeScene_->OnUpdate(*runtimeWorld_, tickTime.unscaledDeltaTime); }
					runtimeWorld_->Update(tickTime.unscaledDeltaTime);
					input.EndSimulationTick();
				}
			} catch (const std::exception &e) {
				const std::string error = e.what();
				StopRuntime();
				if (!options_.editor) { throw; }
				ApplyDocument(document_, panels_->error);
				panels_->error = error;
			}
		}
		auto &document = panels_->ActiveDocument();
		if (!(runtimeWorld_ && TryApplyTransforms(document)) &&
			(!hasApplied_ || document.nextId != applied_.nextId || !EqualDocument(applied_, document))) {
			if (!ApplyDocument(document, panels_->error) && runtimeWorld_) {
				const auto error = panels_->error;
				StopRuntime();
				if (!options_.editor) { throw std::runtime_error(error); }
				ApplyDocument(document_, panels_->error);
				panels_->error = error;
			}
		}
		if (options_.editor) {
			camera_.SetTransform(panels_->ActiveDocument().camera);
		}
		auto *activeCamera = context_->cameraManager->GetCurrentCamera();
		if (!activeCamera) { return; }
		activeCamera->Update();
		for (const auto &record : applied_.objects) {
			const auto object = objects_.find(record.id);
			if (object != objects_.end()) { object->second->Update(record, applied_, *activeCamera, frameTime); }
		}
		const auto &window = context_->graphics->GetWinApp();
		panels_->DrawRenderedOverlay(applied_, activeCamera->GetViewProjectionMatrix(), activeCamera->GetWorldMatrix(),
			{static_cast<float>(window.GetWindowWidth()), static_cast<float>(window.GetWindowHeight())});
	}
	void SceneHost::RegisterRenderables(RenderWorld &world) {
		if (!context_) { return; }
		const auto &document = hasApplied_ ? applied_ : document_;
		// NOTE: 画面効果は描画登録と同じフレームの文書を使う。Play 中は実行文書の値になる。
		context_->postEffects->SetStack(document.postEffects);
		for (const auto &record : document.objects) {
			const auto found = objects_.find(record.id);
			if (record.visible && found != objects_.end()) { found->second->RegisterRenderables(world); }
		}
	}
	void SceneHost::Finalize() {
		if (!context_) { return; }
		StopRuntime();
#ifdef _DEBUG
		if (context_ && options_.editor) { context_->cameraManager->SetViewportCamera(nullptr); }
		if (panels_ && options_.editor) { panels_->Unregister(*context_->editorUiSystem); }
#endif
		context_->graphics->WaitForGpuIdle(true); objects_.clear(); panels_.reset(); store_.reset(); context_ = nullptr;
	}
}
