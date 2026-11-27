/*********************************************************************
 * \file EditorHost.cpp
 * \brief フレーム境界で編集値を実体へ適用し、既存ゲームと分離する
 *********************************************************************/
#include "EditorHost.h"
#include "application/scene/GameScene.h"
#include "application/scene/SceneSources.h"
#include "CameraManager.h"
#include "DirectXCore.h"
#include "ModelManager.h"
#include "EditorUiSystem.h"
#include "LineManager.h"
#include "Input.h"
#include "Sprite.h"
#include "Cloud.h"
#include "WinApp.h"
#include "PostEffectManager.h"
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
	namespace {
		///=============================================================================
		/// Object3dを制作型の契約へ接続する。描画方式自体は変更しない
		std::string ModelName(const std::string &modelPath) {
			const auto path = std::filesystem::path(std::u8string(modelPath.begin(), modelPath.end()));
			if (path.empty() || *path.begin() != "model") { throw std::runtime_error("モデルは resources/model 内に指定してください"); }
			const auto encoded = path.lexically_relative("model").generic_u8string();
			return {encoded.begin(), encoded.end()};
		}

		EditorBounds ModelBounds(const Model &model) {
			const auto &vertices = model.GetModelData().vertices;
			if (vertices.empty()) { return {}; }
			const auto &first = vertices.front().position;
			EditorBounds bounds{{first.x, first.y, first.z}, {first.x, first.y, first.z}};
			for (const auto &vertex : vertices) {
				bounds.min.x = (std::min)(bounds.min.x, vertex.position.x); bounds.min.y = (std::min)(bounds.min.y, vertex.position.y); bounds.min.z = (std::min)(bounds.min.z, vertex.position.z);
				bounds.max.x = (std::max)(bounds.max.x, vertex.position.x); bounds.max.y = (std::max)(bounds.max.y, vertex.position.y); bounds.max.z = (std::max)(bounds.max.z, vertex.position.z);
			}
			return bounds;
		}

		/// @brief 配置された画像を所有し、空間画像と画面画像の設定を描画へ反映する。
		class SpriteEditorInstance final : public EditorRenderable {
		public:
			SpriteEditorInstance(const EngineContext &context, const EditorObjectRecord &record) : context_(context) {
				const auto texture = record.settings.value("texture", std::string{});
				if (texture.empty()) { return; }
				sprite_ = std::make_unique<Sprite>();
				sprite_->Initialize(context.spriteSetup, texture);
				sprite_->SetAnchorPoint({0.5f, 0.5f});
			}

			void Update(const EditorObjectRecord &record, const EditorDocument &document, Camera &camera, const FrameTime &) override {
				if (!sprite_) { return; }
				const auto &settings = record.settings;
				const auto rgba = settings.value("color", std::array<float, 4>{1, 1, 1, 1});
				sprite_->SetColor({rgba[0], rgba[1], rgba[2], rgba[3]});
				const int mode = settings.value("mode", 0);
				if (mode == 0) {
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

			void RegisterRenderables(RenderWorld &world) override { if (sprite_) { sprite_->RegisterRenderables(world); } }
			EditorBounds GetBounds() const override { return {{-0.5f, -0.5f, -0.01f}, {0.5f, 0.5f, 0.01f}}; }
		private:
			const EngineContext &context_;
			std::unique_ptr<Sprite> sprite_;
		};

		/// @brief 配置された雲の描画実体を所有し、文書側の姿勢と設定を毎フレーム反映する。
		class CloudEditorInstance final : public EditorRenderable {
		public:
			explicit CloudEditorInstance(const EngineContext &context) { cloud_.Initialize(context.cloudSetup); }

			void Update(const EditorObjectRecord &record, const EditorDocument &, Camera &camera, const FrameTime &time) override {
				const auto size = record.settings.value("size", std::array<float, 3>{20, 5, 20});
				const auto &scale = record.transform.scale;
				cloud_.SetPosition(record.transform.translate);
				cloud_.SetSize({size[0] * scale.x, size[1] * scale.y, size[2] * scale.z});
				auto &params = cloud_.GetMutableParams();
				params.density = record.settings.value("density", 4.0f);
				params.noiseSpeed = record.settings.value("speed", 0.01f);
				cloud_.Update(camera, time.unscaledDeltaTime);
			}

			void RegisterRenderables(RenderWorld &world) override { cloud_.RegisterRenderables(world); }
			EditorBounds GetBounds() const override { return {}; }
		private:
			Cloud cloud_;
		};

		bool SameRenderAsset(const EditorObjectRecord &left, const EditorObjectRecord &right) {
			return left.typeId == right.typeId && left.modelPath == right.modelPath &&
				(left.typeId != "sprite" || left.settings.value("texture", std::string{}) == right.settings.value("texture", std::string{}));
		}

		/// @brief 配置されたモデルの描画実体と選択用境界を保持する。
		class Object3dEditorInstance final : public EditorRenderable {
		public:
			Object3dEditorInstance(const EngineContext &context, const EditorObjectRecord &record) {
				if (record.modelPath.empty()) { return; }
				const auto name = ModelName(record.modelPath);
				context.modelManager->LoadModel(name); const auto *model = context.modelManager->FindModel(name);
				if (!model) { throw std::runtime_error("モデルの登録に失敗しました"); }
				object_ = std::make_unique<Object3d>(); object_->Initialize(context.object3dSetup); object_->SetModel(name);
				bounds_ = ModelBounds(*model);
			}

			void Update(const EditorObjectRecord &record, const EditorDocument &, Camera &camera, const FrameTime &) override { if (object_) { object_->SetTransform(record.transform); object_->SetCamera(&camera); object_->Update(); } }
			void RegisterRenderables(RenderWorld &world) override { if (object_) { object_->RegisterRenderables(world); } }
			EditorBounds GetBounds() const override { return bounds_; }
		private:
			std::unique_ptr<Object3d> object_;
			EditorBounds bounds_;
		};
	}
	///=============================================================================
	/// 初期化と型の接続
	void EditorHost::Initialize(const EngineContext &context, const EditorLaunchOptions &options) {
		context_ = &context; options_ = options;
		store_ = std::make_unique<EditorDocumentStore>(options.projectRoot, &registry_, &context.postEffects->GetRegistry());
		panels_ = std::make_unique<EditorPanels>(document_, saved_, history_, session_, registry_, options.projectRoot, &context.postEffects->GetRegistry());
		EditorTypeDescriptor type; type.typeId = "object3d"; type.getBounds = [this](const auto &record) { return Bounds(record); };
		type.validate = [](const auto &record, std::string &error) {
			if (!record.settings.empty()) { error = record.name + ": 初期版Object3dの設定はTransform・モデル・表示に限定します"; return false; } return true;
		};
		type.create = [this](const auto &record) { return std::make_unique<Object3dEditorInstance>(*context_, record); };
		registry_.Register(std::move(type));

		EditorTypeDescriptor sprite; sprite.typeId = "sprite";
		sprite.create = [this](const auto &record) { return std::make_unique<SpriteEditorInstance>(*context_, record); };
		registry_.Register(std::move(sprite));

		EditorTypeDescriptor cloud; cloud.typeId = "cloud";
		cloud.create = [this](const auto &) { return std::make_unique<CloudEditorInstance>(*context_); };
		registry_.Register(std::move(cloud));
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
		panels_->actions.moveDuringPlay = [this](EditorObjectId id, MagMath::Vector3 target) {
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
		panels_->actions.rotateDuringPlay = [this](EditorObjectId id, MagMath::Vector3 radians) {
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
	EditorBounds EditorHost::Bounds(const EditorObjectRecord &record) const {
		if (record.typeId == "cloud") {
			const auto size = record.settings.value("size", std::array<float, 3>{20, 5, 20});
			const MagMath::Vector3 half{size[0] * 0.5f, size[1] * 0.5f, size[2] * 0.5f};
			return {-half, half};
		}
		const auto found = bounds_.find(record.id); return found == bounds_.end() ? EditorBounds{} : found->second;
	}
	bool EditorHost::ApplyDocument(const EditorDocument &document, std::string &error) {
		if (!store_->ValidateAssets(document, error)) { return false; }
		try {
			bool sameModels = hasApplied_ && document.objects.size() == applied_.objects.size();
			for (const auto &record : document.objects) {
				const auto *previous = FindObject(applied_, record.id);
				if (!previous || !SameRenderAsset(*previous, record)) { sameModels = false; }
			}
			if (sameModels) {
				applied_ = document; error.clear(); return true;
			}
			// GPUが参照中のObject3d定数バッファを交換・破棄しない。
			// 既存実体は型とモデルが一致する場合に再利用する。
			std::map<EditorObjectId, std::unique_ptr<EditorRenderable>> candidate;
			std::map<EditorObjectId, EditorBounds> bounds;
			std::vector<EditorObjectId> retained;
			for (const auto &record : document.objects) {
				const auto *type = registry_.Find(record.typeId);
				if (!type) { error = record.typeId + ": 型が未登録です"; return false; }
				const auto *previous = hasApplied_ ? FindObject(applied_, record.id) : nullptr;
				if (previous && SameRenderAsset(*previous, record)) {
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
	bool EditorHost::TryApplyTransforms(const EditorDocument &document) {
		if (!hasApplied_ || document.nextId != applied_.nextId || document.objects.size() != applied_.objects.size() || document.postEffects != applied_.postEffects ||
			!IsValidEditorTransform(document.camera)) { return false; }
		// 外部登録型は独自の姿勢制約を持てるため、通常の検証を通す。
		for (size_t index = 0; index < document.objects.size(); ++index) {
			const auto &record = document.objects[index];
			if ((record.typeId != "object3d" && record.typeId != "sprite" && record.typeId != "cloud") ||
				!EqualObjectConfiguration(record, applied_.objects[index]) || !IsValidEditorTransform(record.transform)) {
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
	bool EditorHost::Save(bool choosePath) {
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
	bool EditorHost::OpenScene(const std::filesystem::path &path, bool importBlender, bool allowExternal) {
		EditorDocument candidate;
		bool requiresSaveAs = importBlender;
		// 描画実体の生成まで成功してから、外部変更の照合に使う読込時点を更新する。
		auto candidateStore = *store_;
		const bool loaded = importBlender ? candidateStore.ImportBlender(path, candidate, panels_->error)
			: candidateStore.Load(path, candidate, panels_->error, &requiresSaveAs, allowExternal);
		if (!loaded || !ApplyDocument(candidate, panels_->error)) { return false; }
		*store_ = std::move(candidateStore);
		document_ = std::move(candidate);
		saved_ = importBlender ? EditorDocument{} : document_;
		scenePath_ = path;
		requiresSaveAs_ = requiresSaveAs;
		history_.Reset();
		panels_->selected = 0;
		UpdateSceneLabel();
		EnsureCurrentSceneSource();
		return true;
	}
	void EditorHost::UpdateSceneLabel() {
		auto path = scenePath_.lexically_relative(options_.projectRoot);
		if (path.empty() || *path.begin() == "..") { path = scenePath_; }
		const auto text = path.generic_u8string();
		panels_->sceneName.assign(text.begin(), text.end());
		if (requiresSaveAs_) { panels_->sceneName += "（変換済み・別名保存）"; }
	}
	///=============================================================================
	/// 制作シーンと専用 C++ ソースの管理
	void EditorHost::EnsureCurrentSceneSource() {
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
	void EditorHost::ResetToEmptyScene() {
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
	void EditorHost::DeleteCurrentScene() {
		if (!panels_->canDeleteScene || session_.IsRunning()) { return; }
		if (!session_.Pending().empty()) {
			panels_->error = "削除の前に Play 中の変更の反映候補を確定してください";
			return;
		}
		const auto message = std::wstring(L"開いているシーンと専用 C++ を .magengine/DeletedScenes へ移動しますか？\n未保存の編集は破棄されます。\n\n") + scenePath_.native();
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
	bool EditorHost::CanClose() {
		if (!panels_) { return true; }
		panels_->FinishEditing();
		if (!session_.Pending().empty()) { StopRuntime(); panels_->error = "制作操作の反映候補を選んで反映するか、残りを破棄してください"; return false; }
		if (EqualDocument(document_, saved_)) { return true; }
		const auto result = MessageBoxW(context_->graphics->GetWinApp().GetWindowHandle(), L"シーンに未保存の変更があります。保存しますか？\nはい: 保存 / いいえ: 破棄 / キャンセル: 編集を続ける", L"MagEngine シーン編集", MB_YESNOCANCEL | MB_ICONQUESTION);
		if (result == IDCANCEL) { return false; }
		if (result == IDYES) { return Save(); }
		return true;
	}
	void EditorHost::SetSceneFactory(SceneFactory factory) {
		sceneFactory_ = std::move(factory);
		if (!options_.editor && !StartRuntime()) {
			throw std::runtime_error(panels_->error);
		}
	}
	bool EditorHost::StartRuntime() {
		if (!session_.Start(document_, panels_->error)) { return false; }
		hasApplied_ = false;
		try {
			// 通常起動と編集画面の再生で同じ初期姿勢を使い、シーン側は OnEnter から上書きできる。
			if (auto *camera = context_->cameraManager->GetCamera("DefaultCamera")) {
				camera->SetTransform(session_.Runtime().camera);
				camera->Update();
			}
			runtimeWorld_ = std::make_unique<World>(session_.Runtime(),
				[this, cache = std::map<std::string, EditorBounds>{}](const EditorObjectRecord &record) mutable {
					auto found = cache.find(record.modelPath);
					if (found == cache.end()) {
						const auto name = ModelName(record.modelPath);
						context_->modelManager->LoadModel(name);
						const auto *model = context_->modelManager->FindModel(name);
						if (!model) { throw std::runtime_error("当たり判定用のモデルを読み込めません"); }
						found = cache.emplace(record.modelPath, ModelBounds(*model)).first;
					}
					const auto &bounds = found->second;
					const auto size = bounds.max - bounds.min;
					constexpr float minimum = 0.001f;
					return std::pair{(bounds.min + bounds.max) * 0.5f,
						MagMath::Vector3{(std::max)(size.x, minimum), (std::max)(size.y, minimum), (std::max)(size.z, minimum)}};
				});
			runtimeWorld_->SetSpawnValidator([this](const EditorDocument &candidate, std::string &error) {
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
	void EditorHost::StopRuntime() {
		runtimeScene_.reset();
		runtimeWorld_.reset();
		runtimeStep_.Reset();
		runtimeWasPaused_ = false;
		Input::GetInstance()->EndSimulationTick();
		session_.Stop();
		hasApplied_ = false;
		if (options_.editor && panels_) {
			panels_->useGameCamera = false;
			context_->cameraManager->SetViewportCamera(&camera_);
		}
	}
	void EditorHost::ProcessRequest() {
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
	void EditorHost::Update(const FrameTime &frameTime) {
		const auto renderSize = context_->graphics->GetRenderSize();
		if (renderSize.width && renderSize.height) {
			camera_.SetAspectRatio(static_cast<float>(renderSize.width) / renderSize.height);
		}
		ProcessRequest();
		if (runtimeWorld_ && session_.IsPaused()) {
			runtimeStep_.Reset();
			runtimeWasPaused_ = true;
			Input::GetInstance()->EndSimulationTick();
		} else if (runtimeWorld_ && !std::exchange(runtimeWasPaused_, false)) {
			try {
				auto &input = *Input::GetInstance();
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
	void EditorHost::RegisterRenderables(RenderWorld &world) {
		if (!context_) { return; }
		const auto &document = hasApplied_ ? applied_ : document_;
		// NOTE: 画面効果は描画登録と同じフレームの文書を使う。Play 中は実行文書の値になる。
		context_->postEffects->SetStack(document.postEffects);
		for (const auto &record : document.objects) { const auto found = objects_.find(record.id); if (record.visible && found != objects_.end()) { found->second->RegisterRenderables(world); } }
	}
	void EditorHost::Finalize() {
		if (!context_) { return; }
		StopRuntime();
#ifdef _DEBUG
		if (context_ && options_.editor) { context_->cameraManager->SetViewportCamera(nullptr); }
		if (panels_ && options_.editor) { panels_->Unregister(*context_->editorUiSystem); }
#endif
		context_->graphics->WaitForGpuIdle(true); objects_.clear(); panels_.reset(); store_.reset(); context_ = nullptr;
	}
}
