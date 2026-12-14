/*********************************************************************
 * \file ProductionRegression.cpp
 * \brief 制作目標の回帰検証
 *********************************************************************/
#include "MagFramework.h"
#if ENABLE_IMGUI
#include "imgui.h"
#endif // ENABLE_IMGUI
#include "Logger.h"
#include "Sprite.h"
#include "engine/scene/World.h"
#include "engine/scene/SceneTransform.h"
#include "engine/base/time/FixedStep.h"
#include "engine/scene/SceneDocumentStore.h"
#include "engine/editor/PlaySession.h"
#include "engine/render/postEffect/PostEffectManager.h"
#include "engine/scene/types/BuiltinObjectTypes.h"
#include "engine/render/pass/RenderWorld.h"
#include "engine/graphics/text/TextRenderer.h"
#include "engine/input/MicrophoneInput.h"
#include "engine/graphics/object3d/Object3d.h"
#include "engine/render/resource/model/ModelManager.h"
#include "application/scene/GameScene.h"
#include "application/host/SceneHost.h"
#include <filesystem>
#include <format>
#include <memory>
#include <fstream>
#include <iterator>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace MagEngine {
	///=============================================================================
	/// 実機回帰用に転送元の保持数と論理バイト数を取得する
	struct TextureUploadTests {
		static std::pair<size_t, uint64_t> RetainedUploads(const DirectXCore &graphics) {
			uint64_t bytes = 0;
			for (const auto &buffer : graphics.textureUploadBuffers_) {
				bytes += buffer->GetDesc().Width;
			}
			return {graphics.textureUploadBuffers_.size(), bytes};
		}
	};

	///=============================================================================
	/// 保存の最終照合が終わった直後に別の書き手を再現する
	struct SceneDocumentStoreTests {
		static bool SaveWithExternalChange(SceneDocumentStore &store, const std::filesystem::path &path,
			const SceneDocument &document, std::string &error) {
			return store.SaveImpl(path, document, error, false, [](const std::filesystem::path &destination) {
				std::ofstream external(destination, std::ios::binary | std::ios::trunc);
				external << "external update";
				external.close();
				if (!external) { throw std::runtime_error("Cannot simulate external update"); }
			});
		}
	};

	///=============================================================================
	/// デバイスに依存しない押下の保持と消費
	struct EditorInputTests {
		static bool VerifySimulationInput() {
			Input input;
			input.keyState_[DIK_SPACE] = 0x80;
			input.CaptureSimulationInput();
			// 1フレーム目にtickがない状態で、次フレームの押下状態に進める。
			input.keyStatePrev_[DIK_SPACE] = 0x80;
			input.CaptureSimulationInput();
			input.BeginSimulationTick();
			const bool first = input.TriggerKey(DIK_SPACE);
			input.EndSimulationTick();
			input.BeginSimulationTick();
			const bool next = input.TriggerKey(DIK_SPACE);
			input.EndSimulationTick();
			return first && !next && input.PushKey(DIK_SPACE);
		}
	};
}

namespace {
	///=============================================================================
	/// テクスチャ読込と再試行
	void Require(bool condition, const char *message) {
		if (!condition) { throw std::runtime_error(message); }
	}

	template<class Operation>
	void RequireFailure(Operation operation, const char *expected) {
		try { operation(); }
		catch (const std::runtime_error &error) {
			Require(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
			return;
		}
		throw std::runtime_error("Expected failure: " + std::string(expected));
	}

	/// @brief 実機 D3D12 の制作回帰。転送用の検証データと描画実体を短いフレーム列で使う。
	/// @brief 作品専用パスへ渡す描画対象の例。フレーム番号だけを持つ
	struct CustomPassItem {
		int frame = 0;
	};

	/// @brief 汎用一覧から自分の型の対象だけを受け取れるか数える作品専用パス
	class CustomCountingPass final : public MagEngine::IRenderPass {
	public:
		explicit CustomCountingPass(int &executedItems) : executedItems_(executedItems) {}
		void Execute(MagEngine::RenderContext &, const MagEngine::RenderWorld &renderWorld) override {
			executedItems_ += static_cast<int>(renderWorld.GetCustom<CustomPassItem>().size());
		}
	private:
		int &executedItems_; // 回帰アプリが所有し、Renderer より長く生存する
	};

	class ProductionRegression final : public MagEngine::MagFramework {
		void RegisterApplicationRenderPasses(MagEngine::Renderer &renderer) override {
			using namespace MagEngine;
			const auto customId = static_cast<RenderPassId>(static_cast<uint8_t>(RenderPassId::FirstCustom) + 1);
			renderer.AddPass(RenderPassEntry{customId, RenderPhase::Overlay, 500, true,
				{{RenderResourceId::SceneColor, RenderResourceAccess::ReadWrite, RenderResourceState::RenderTarget}},
				std::make_unique<CustomCountingPass>(customPassItems_)});
			bool rejected = false;
			try {
				renderer.AddPass(RenderPassEntry{customId, RenderPhase::Overlay, 501, true, {}, std::make_unique<CustomCountingPass>(customPassItems_)});
			} catch (const std::invalid_argument &) {
				rejected = true;
			}
			Require(rejected, "Duplicate render pass id was accepted in Release");
		}

		void InitializeApplication() override {
			auto &textures = *textureManager_;
			engineContext_.modelManager->LoadModel("multiMaterial.obj");
			Require(textures.GetSrvHandleGPU("uvChecker.dds").ptr != textures.GetSrvHandleGPU("monsterBall.dds").ptr,
				"Multi-material model did not load both diffuse textures");
			const auto &multi = engineContext_.modelManager->FindModel("multiMaterial.obj")->GetModelData();
			Require(multi.vertices.size() == 42 && multi.meshRanges.size() == 2,
				"Multi-material model did not preserve the two ranges");
			Require(multi.meshRanges[0].firstVertex == 0 && multi.meshRanges[0].vertexCount == 6 &&
				multi.meshRanges[0].material.textureFilePath == "uvChecker.dds" &&
				multi.meshRanges[1].firstVertex == 6 && multi.meshRanges[1].vertexCount == 36 &&
				multi.meshRanges[1].material.textureFilePath == "monsterBall.dds",
				"Multi-material model bound a diffuse texture to the wrong vertices");
			engineContext_.modelManager->LoadModel("axis.obj");
			const auto &single = engineContext_.modelManager->FindModel("axis.obj")->GetModelData();
			Require(single.meshRanges.size() == 1 && single.meshRanges[0].firstVertex == 0 &&
				single.meshRanges[0].vertexCount == single.vertices.size() &&
				single.meshRanges[0].material.textureFilePath == "uvChecker.dds", "Single-material draw was split");
			modelObject_.Initialize(object3dSetup_.get());
			modelObject_.SetModel("multiMaterial.obj");
			auto &allocator = dxCore_->GetResourceAllocator();
			const auto allocated = allocator.GetAllocatedCount();
			for (const char *path : {"RegressionMissing.bmp", "RegressionCorrupt.png", "RegressionCorrupt.dds"}) {
				RequireFailure([&] { textures.LoadTexture(path); }, path);
				RequireFailure([&] { (void)textures.GetSrvHandleGPU(path); }, "not loaded");
				Require(allocator.GetAllocatedCount() == allocated, "Failed image consumed an SRV");
			}
			const auto source = std::filesystem::path("resources/texture/RegressionValid.bmp");
			for (const char *path : {"RegressionMissing.bmp", "RegressionCorrupt.png"}) {
				std::filesystem::copy_file(source, source.parent_path() / path, std::filesystem::copy_options::overwrite_existing);
				textures.LoadTexture(path);
				Require(textures.GetMetadata(path).width == 2, "Retry did not load the replacement image");
			}
			const auto [count, bytes] = MagEngine::TextureUploadTests::RetainedUploads(*dxCore_);
			Require(count >= 2 && bytes > 0, "Texture upload buffers were released before submission");
			Logger::Log(std::format("Texture upload buffers before submission: {} ({} logical bytes)", count, bytes));
			sprite_ = std::make_unique<MagEngine::Sprite>();
			sprite_->Initialize(spriteSetup_.get(), "RegressionMissing.bmp");
			MagEngine::LaunchOptions options;
			options.projectRoot = std::filesystem::current_path();
			sceneHost_.Initialize(engineContext_, options);
			initializedSceneHost_ = true;
			ApplySpriteScene("RegressionMissing.bmp");
			VerifyTextColors();
			Require(engineContext_.microphone && !engineContext_.microphone->IsCapturing(), "Microphone was opened before the game started it");
		}

		///=============================================================================
		/// 同じフレームの色違いの文字列が、描画範囲ごとの別領域に色を持つ（1 領域の上書きで最後の色にならない）
		void VerifyTextColors() {
			MagEngine::TextRenderer text;
			text.Initialize(*spriteSetup_, "font_atlas.png", "resources/config/ui/font_atlas.json");
			text.BeginFrame();
			const MagMath::Vector4 red{1, 0, 0, 1};
			const MagMath::Vector4 blue{0, 0, 1, 1};
			text.AddText({"A", {10, 10}, red, 1.0f, 0.0f, 0.0f});
			text.AddText({"A", {10, 60}, blue, 1.0f, 0.0f, 1.0f});
			MagEngine::RenderWorld world;
			text.RegisterRenderables(world);
			const auto first = text.GetWrittenRangeColorForTesting(0);
			const auto second = text.GetWrittenRangeColorForTesting(1);
			const auto same = [](const MagMath::Vector4 &a, const MagMath::Vector4 &b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; };
			Require(first && second && same(*first, red) && same(*second, blue), "Text ranges did not keep their own colors");
			text.Finalize();
		}

		///=============================================================================
		/// 配置文書の切替経路を使い、古い描画実体を差し替える
		void ApplySpriteScene(const char *texture) {
			MagEngine::SceneDocument document;
			MagEngine::SceneObjectRecord record;
			record.typeId = "sprite";
			record.settings = {{"texture", texture}};
			MagEngine::AddObject(document, std::move(record));
			document.postEffects = postEffects_;
			std::string error;
			if (!sceneHost_.ApplyDocument(document, error)) { throw std::runtime_error(error); }
		}

		///=============================================================================
		/// 同じ効果を 2 回含む 3 段の画面効果を設定する
		void ApplyPostEffectStack() {
			MagEngine::PostEffectEntry first{"vignette", true, {{"strength", {0.5f, 0.0f, 0.0f, 0.0f}}}};
			MagEngine::PostEffectEntry disabled{"crt", false, {}};
			MagEngine::PostEffectEntry second{"grayscale", true, {}};
			MagEngine::PostEffectEntry third{"vignette", true, {{"power", {4.0f, 0.0f, 0.0f, 0.0f}}}};
			postEffects_ = {first, disabled, second, third};
			ApplySpriteScene("RegressionRuntime0.bmp");
		}

		/// @brief シェーダー再読込：成功、壊れたシェーダーでの失敗（直前の PSO を維持）、復旧
		/// @note 以降のフレームは再読込した PSO と維持した PSO で描くため、D3D12 デバッグ層でも確認される。
		void VerifyShaderReload() {
			std::string errors;
			Require(ReloadShaders(errors), "Shader reload failed with valid shaders");
			const auto shader = std::filesystem::path("resources/shader/Grayscale.PS.hlsl");
			std::ifstream original(shader, std::ios::binary);
			const std::string source((std::istreambuf_iterator<char>(original)), std::istreambuf_iterator<char>());
			original.close();
			Require(!source.empty(), "Cannot read the grayscale shader fixture");
			const auto write = [&](const std::string &text) {
				std::ofstream output(shader, std::ios::binary | std::ios::trunc);
				output << text;
				output.close();
				Require(static_cast<bool>(output), "Cannot write the grayscale shader fixture");
			};
			write("this is not HLSL");
			Require(!ReloadShaders(errors) && errors.find("grayscale") != std::string::npos,
				"Broken post effect shader was not reported by name");
			write(source);
			Require(ReloadShaders(errors), "Shader reload did not recover after the shader was fixed");
		}

		/// @brief 前フレームに 3 段を実際に掛け、遷移と調整値が計画どおりだったか確認する
		void VerifyPostEffectFrame() {
			const auto &manager = *postEffectManager_;
			Require(manager.GetActiveEffectCount() == 3, "Disabled post effect was applied or an enabled one was skipped");
			const auto comparison = manager.CompareResourceTransitionPlanWithRecordedTransitions();
			// NOTE: 中間 RT へ書く段ごとに、RT への切替と入力への戻しが 1 組ずつ発生する。
			//       BackBuffer へ書く構成では最終段を除く 2 段、エディター表示（ImGui あり）では 3 段すべて。
			const bool toTexture = manager.IsOutputToTexture();
			Require(comparison.isMatch && comparison.plannedCount == (toTexture ? 6u : 4u), "Post effect transitions did not follow the ping-pong plan");
			// 3 段を交互に書くと、最終段の結果はシーン画像ではない側の RT に入る。
			const uint32_t sceneIndex = dxCore_->GetRenderResourceIndex();
			Require(manager.GetOutputIndex() == (toTexture ? 1 - sceneIndex : sceneIndex), "Viewport would show the wrong post effect output");
			const auto *firstParams = manager.GetWrittenParamsForTesting(0);
			const auto *thirdParams = manager.GetWrittenParamsForTesting(2);
			Require(firstParams && (*firstParams)[0][0] == 0.5f && (*firstParams)[1][0] == 2.0f,
				"First vignette did not receive its saved strength and default power");
			Require(thirdParams && (*thirdParams)[0][0] == 0.8f && (*thirdParams)[1][0] == 4.0f,
				"Repeated vignette shared parameters with the first instance");
		}

		void UpdateApplication(const FrameTime &) override {
#if ENABLE_IMGUI
			// NOTE: 制作画面と同じく、画面効果の後に ImGui が描画コマンドを出す状態にする（描画先の取り違えを検出する）。
			ImGui::Begin("Regression");
			ImGui::TextUnformatted("post effect output");
			ImGui::End();
#endif // ENABLE_IMGUI
			if (frames_ != 0) {
				const auto [count, bytes] = MagEngine::TextureUploadTests::RetainedUploads(*dxCore_);
				Require(count == 0 && bytes == 0, "Texture upload buffers survived the submission fence");
				Require(textureManager_->GetSrvHandleGPU("RegressionMissing.bmp").ptr != 0,
					"Texture SRV did not survive upload buffer release");
				Logger::Log("Texture upload buffers after submission fence: 0 (0 logical bytes)");
			}
			if (frames_ == 1) {
				modelObject_.ChangeTexture("uvChecker.dds");
				RequireFailure([&] { modelObject_.ChangeTexture("RegressionMissingReplacement.dds"); },
					"RegressionMissingReplacement.dds");
				const auto source = std::filesystem::path("resources/texture/RegressionValid.bmp");
				for (int i = 0; i < 12; ++i) {
					const auto name = std::format("RegressionRuntime{}.bmp", i);
					std::filesystem::copy_file(source, source.parent_path() / name);
					textureManager_->LoadTexture(name);
				}
				const auto [count, bytes] = MagEngine::TextureUploadTests::RetainedUploads(*dxCore_);
				Require(count == 12 && bytes > 0, "Runtime texture upload buffers were released before submission");
				Logger::Log(std::format("Runtime texture upload buffers before submission: {} ({} logical bytes)", count, bytes));
				sprite_->SetTexture("RegressionRuntime0.bmp");
				ApplyPostEffectStack();
			}
			if (frames_ == 2) {
				VerifyPostEffectFrame();
				VerifyShaderReload();
				const auto source = std::filesystem::path("resources/texture/RegressionValid.bmp");
				std::filesystem::copy_file(source, source.parent_path() / "RegressionScene.bmp");
				ApplySpriteScene("RegressionScene.bmp");
				const auto [count, bytes] = MagEngine::TextureUploadTests::RetainedUploads(*dxCore_);
				Require(count == 1 && bytes > 0, "Scene replacement released an unsubmitted upload");
			}
			if (frames_ == 3) {
				// NOTE: 3 フレーム描画済み。毎フレーム 2 件を足し、Clear されていれば累計は 6 件になる。
				Require(customPassItems_ == 6, "Custom render pass did not receive exactly this frame's items");
				Require(textureManager_->GetSrvHandleGPU("RegressionScene.bmp").ptr != 0,
					"Scene replacement texture did not survive its fence");
			}
			modelObject_.Update();
			sprite_->Update();
			isEndRequest_ = ++frames_ == 4;
			if (!isEndRequest_) { return; }
			auto &textures = *textureManager_;
			auto &allocator = dxCore_->GetResourceAllocator();
			while (allocator.GetRemainingCount() != 0) {
				Require(allocator.Allocate().IsValid(), "Failed to fill regression heap");
			}
			RequireFailure([&] { textures.LoadTexture("RegressionValid.bmp"); }, "SRV capacity");
			RequireFailure([&] { (void)textures.GetTextureIndex("RegressionValid.bmp"); }, "not loaded");
			textures.LoadTexture("RegressionMissing.bmp");
		}

		void RegisterApplicationRenderables(MagEngine::RenderWorld &renderWorld) override {
			modelObject_.RegisterRenderables(renderWorld);
			sprite_->RegisterRenderables(renderWorld);
			sceneHost_.RegisterRenderables(renderWorld);
			renderWorld.AddCustom(CustomPassItem{frames_});
			renderWorld.AddCustom(CustomPassItem{frames_});
		}

		MagEngine::Object3d modelObject_;

		void FinalizeApplication() override {
			if (initializedSceneHost_) { sceneHost_.Finalize(); }
			sprite_.reset();
		}

		std::unique_ptr<MagEngine::Sprite> sprite_;
		std::vector<MagEngine::PostEffectEntry> postEffects_; // 文書を差し替えても維持する画面効果
		MagEngine::SceneHost sceneHost_;
		bool initializedSceneHost_ = false;
		int customPassItems_ = 0; // 作品専用パスが受け取った対象の累計
		int frames_ = 0;
	};

	///=============================================================================
	/// 生成前検証と親付き画像の座標
	void VerifyWorld() {
		using namespace MagEngine;
		SceneDocument document;
		SceneObjectRecord parent;
		parent.transform.translate = {10, 0, 0};
		parent.transform.scale = {2, 1, 1};
		const auto parentId = AddObject(document, parent);
		World world(document);
		SceneObjectRecord sprite;
		sprite.typeId = "sprite";
		sprite.settings = {{"mode", 1}, {"parent", parentId}};
		sprite.physics.collider = ColliderMode::Trigger;
		sprite.transform.translate = {2, 0, 0};
		auto invalid = sprite;
		invalid.transform.scale.x = -1;
		try {
			world.RequestSpawn(invalid);
			throw std::runtime_error("Invalid scale was queued");
		} catch (const std::invalid_argument &) {}
		Require(document.objects.size() == 1 && document.nextId == 2, "Invalid spawn changed the document");
		world.RequestSpawn(sprite);
		world.Update(0);
		const auto handle = world.RequireObject(2);
		const auto &record = *FindObject(document, handle.id);
		const auto box = World::GetCollisionBox(record, {}, &document);
		const auto pose = SpatialSpriteWorldPose(record, document);
		Require(box && box->center.x == 14 && box->center.x == pose.m[3][0] && box->size.x == 2,
			"Parent transform does not affect the collider and render pose equally");
		world.MoveAndCollide(handle, {2, 0, 0});
		Require(world.TryGetTransform(handle)->translate.x == 3, "World move did not convert to parent-local motion");
	}

	///=============================================================================
	/// 固定tickと動体の相対掃引
	void VerifyFixedMotion() {
		using namespace MagEngine;
		for (const int rate : {30, 60, 144}) {
			FixedStep clock;
			SceneDocument document;
			SceneObjectRecord box;
			box.physics.collider = ColliderMode::Solid;
			box.transform.translate.x = -2;
			const auto a = AddObject(document, box);
			box.transform.translate.x = 2;
			const auto b = AddObject(document, box);
			World world(document);
			int executed = 0;
			for (int frame = 0; frame < rate; ++frame) {
				const int ticks = clock.Advance(1.0f / static_cast<float>(rate));
				for (int tick = 0; tick < ticks; ++tick) {
					const World::Motion first{world.Find(a), {2, 0, 0}}, second{world.Find(b), {-2, 0, 0}};
					const auto hits = world.SweepMotions(std::array{first, second});
					const auto reversed = world.SweepMotions(std::array{second, first});
					Require(hits.size() == 1 && reversed.size() == 1 && hits.front().first.id == a &&
						hits.front().second.id == b && reversed.front().first.id == a &&
						reversed.front().second.id == b && hits.front().fraction == 0.75f &&
						reversed.front().fraction == hits.front().fraction, "Relative motion changed with update or request order");
					++executed;
				}
			}
			Require(executed == 60, "Frame rate changed the number of fixed ticks");
			Require(clock.Advance(0.1f) == 4 && clock.Advance(0.001f) == 0, "Tick limit left a catch-up backlog");
			clock.Reset();
			Require(clock.Advance(0.016f) == 0, "Pause reset retained elapsed time");
		}
		SceneDocument document;
		SceneObjectRecord box;
		box.physics.collider = ColliderMode::Solid;
		const auto left = AddObject(document, box);
		const auto overlapping = AddObject(document, box);
		box.transform.translate.x = 4;
		const auto moving = AddObject(document, box);
		World world(document);
		const auto hits = world.SweepMotions(std::array{World::Motion{world.Find(moving), {-4, 0, 0}}});
		Require(hits.size() == 2 && hits[0].first.id == left && hits[1].first.id == overlapping &&
			hits[0].second.id == moving && hits[1].second.id == moving &&
			hits[0].fraction == 0.75f && hits[1].fraction == hits[0].fraction,
			"Sparse motion lost a static contact or changed the canonical ID order");
	}

	///=============================================================================
	/// Blender旧形式の親子姿勢と判定箱の変換
	void VerifyLegacyImport() {
		using namespace MagEngine;
		const auto root = std::filesystem::current_path();
		const auto path = root / "LegacyImport.json";
		{
			std::ofstream file(path);
			file << R"({"objects":[{"type":"EMPTY","name":"Parent",
				"transform":{"translation":[10,0,3],"scale":[2,3,4]},
				"children":[{"type":"MESH","name":"Child","file_name":"Bullet.obj",
				"transform":{"translation":[1,2,3],"rotation":[0,90,0]},
				"collider":{"type":"BOX","center":[0,0,2],"size":[1,2,3]}}]}]})";
			file.close();
			Require(static_cast<bool>(file), "Cannot write legacy import fixture");
		}
		SceneDocument document;
		std::string error;
		SceneDocumentStore store(root);
		Require(store.ImportBlender(path, document, error), "Cannot import legacy Blender scene");
		Require(document.objects.size() == 2 && document.objects.front().modelPath.empty(),
			"Legacy EMPTY and MESH were not flattened");
		const auto &child = document.objects.back();
		const auto &pose = child.transform;
		Require(child.modelPath == "model/Bullet.obj" && pose.translate.x == 12 && pose.translate.y == 6 &&
			pose.translate.z == -15 && pose.scale.x == 2 && pose.scale.y == 3 && pose.scale.z == 4 &&
			std::abs(pose.rotate.y + std::numbers::pi_v<float> / 2) < 1e-5f,
			"Legacy model path or parent transform changed");
		Require(child.physics.collider == ColliderMode::Solid && child.physics.center.z == -2 &&
			child.physics.size.x == 1 && child.physics.size.y == 2 && child.physics.size.z == 3,
			"Legacy BOX was not converted to a solid collider");
	}

	///=============================================================================
	/// 保存競合後の外部版と編集内容の回収
	void VerifySceneSaveConflict() {
		using namespace MagEngine;
		const auto root = std::filesystem::current_path();
		const auto path = root / "SaveConflict.json";
		SceneDocument document;
		SceneDocumentStore store(root);
		std::string error;
		Require(store.Save(path, document, error), "Cannot create save conflict fixture");
		document.camera.translate.x = 5;
		Require(store.Save(path, document, error), "Normal overwrite failed");
		document.camera.translate.x = 10;
		Require(!SceneDocumentStoreTests::SaveWithExternalChange(store, path, document, error),
			"Save accepted a late external update");
		const auto diagnostic = error;
		Require(store.Save(root / "SaveConflictCopy.json", document, error),
			"Edited document could not be saved separately");
		bool recovered = false;
		for (const auto &entry : std::filesystem::directory_iterator(root)) {
			if (!entry.is_directory() || entry.path().extension() != ".recovery") { continue; }
			const auto backup = entry.path() / "external.json";
			const auto utf8 = backup.u8string();
			if (diagnostic.find(std::string(utf8.begin(), utf8.end())) == std::string::npos) { continue; }
			std::ifstream stream(backup, std::ios::binary);
			const std::string bytes((std::istreambuf_iterator<char>(stream)), {});
			recovered = bytes == "external update";
		}
		Require(recovered, "External update was not preserved at the reported path");
	}

	///=============================================================================
	/// 同梱の配置型：登録順・型別の検証・実体の再生成判定が記述子だけで決まる
	void VerifyBuiltinEditorTypes() {
		using namespace MagEngine;
		const auto root = std::filesystem::current_path();
		// NOTE: 検証と再生成判定は描画基盤を使わないため、空のコンテキストで記述子を作る（create は呼ばない）。
		const EngineContext context{};
		ObjectTypeRegistry registry;
		Require(RegisterBuiltinObjectTypes(registry, context, root), "Cannot register built-in editor types");
		const auto &ordered = registry.Ordered();
		Require(ordered.size() == 3 && ordered[0]->typeId == "object3d" && ordered[1]->typeId == "sprite" && ordered[2]->typeId == "cloud",
			"Built-in editor types are not listed in registration order");
		Require(!registry.Register(CreateCloudObjectType(context)), "Duplicate editor type was accepted");

		//========================================
		// 型別の検証は保存・読込と同じ ValidateAssets 経路で効く
		SceneDocumentStore store(root, &registry);
		const auto validates = [&](std::string typeId, nlohmann::json settings) {
			SceneDocument document;
			SceneObjectRecord record;
			record.typeId = std::move(typeId);
			record.settings = std::move(settings);
			AddObject(document, std::move(record));
			std::string error;
			return store.ValidateAssets(document, error);
		};
		Require(validates("sprite", {{"texture", "RegressionValid.bmp"}, {"mode", 2}}), "Valid sprite was rejected");
		Require(!validates("sprite", {{"mode", 3}}), "Sprite display mode out of range was accepted");
		Require(!validates("sprite", {{"mode", "screen"}}), "Sprite mode with the wrong JSON type was accepted");
		Require(!validates("sprite", {{"texture", "../model/Bullet.obj"}}), "Sprite texture outside the texture folder was accepted");
		Require(!validates("cloud", {{"density", -1.0f}}), "Negative cloud density was accepted");
		Require(!validates("object3d", {{"unexpected", 1}}), "Object3d settings were accepted");
		Require(!validates("unknown", nlohmann::json::object()), "Unregistered type was accepted");

		//========================================
		// 実体の再生成は読み込む資産が変わったときだけ
		SceneObjectRecord before;
		before.typeId = "sprite";
		before.settings = {{"texture", "a.png"}};
		auto moved = before;
		moved.transform.translate.x = 3;
		moved.settings["mode"] = 1;
		auto retextured = before;
		retextured.settings["texture"] = "b.png";
		Require(!registry.NeedsRecreate(before, moved), "Sprite was recreated for a non-asset change");
		Require(registry.NeedsRecreate(before, retextured), "Sprite texture change did not recreate the instance");
		const auto bounds = registry.Find("cloud")->getBounds(SceneObjectRecord{.typeId = "cloud", .settings = {{"size", {4, 2, 6}}}});
		Require(bounds.max.x == 2 && bounds.min.z == -3, "Cloud bounds did not follow its settings");
	}

	///=============================================================================
	/// マイクの解析：無音、低い周波数の正弦波（声と判定）、符号が毎回変わる信号（雑音と判定）
	void VerifyMicrophoneAnalysis() {
		using MagEngine::MicrophoneInput;
		const MagEngine::MicrophoneSettings settings;
		std::vector<float> samples(MicrophoneInput::kAnalysisWindow, 0.0f);
		const auto silence = MicrophoneInput::Analyze(samples, settings, MicrophoneInput::kSilenceDb);
		Require(silence.rmsDb == MicrophoneInput::kSilenceDb && !silence.voiceDetected, "Silence was not analyzed as silent");
		for (size_t i = 0; i < samples.size(); ++i) {
			samples[i] = 0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 200.0f * static_cast<float>(i) / 48000.0f);
		}
		const auto tone = MicrophoneInput::Analyze(samples, settings, MicrophoneInput::kSilenceDb);
		Require(std::abs(tone.rms - 0.3536f) < 0.01f && tone.zeroCrossingRate < 0.02f && tone.voiceDetected, "Low tone was not detected as voice");
		const float expectedSmoothed = MicrophoneInput::kSilenceDb + (tone.rmsDb - MicrophoneInput::kSilenceDb) * settings.smoothing;
		Require(std::abs(tone.smoothedDb - expectedSmoothed) < 0.001f, "Microphone smoothing used the wrong factor");
		// 符号の情報を捨てる（絶対値で保存する）とゼロクロス率が 0 になり、この信号も声と判定してしまう。
		for (size_t i = 0; i < samples.size(); ++i) {
			samples[i] = i % 2 ? -0.5f : 0.5f;
		}
		const auto noise = MicrophoneInput::Analyze(samples, settings, MicrophoneInput::kSilenceDb);
		Require(noise.zeroCrossingRate > 0.99f && !noise.voiceDetected, "Alternating noise was detected as voice");
	}

	///=============================================================================
	/// 画面効果の保存・再読込と、登録簿による拒否
	void VerifyPostEffectDocument() {
		using namespace MagEngine;
		PostEffectRegistry registry;
		std::string error;
		for (auto &descriptor : BuiltinPostEffects()) {
			Require(registry.Register(std::move(descriptor), error), "Cannot register built-in post effect");
		}
		Require(!registry.Register(BuiltinPostEffects().front(), error), "Duplicate post effect id was accepted");

		//========================================
		// 保存・再読込で順序・有効・値が保たれる
		const auto root = std::filesystem::current_path();
		const auto path = root / "PostEffectRoundTrip.json";
		SceneDocument document;
		document.postEffects = {
			{"vignette", true, {{"strength", {0.25f, 0.0f, 0.0f, 0.0f}}}},
			{"grayscale", false, {}},
			{"vignette", true, {{"color", {1.0f, 0.0f, 0.0f, 1.0f}}}},
		};
		SceneDocumentStore store(root, nullptr, &registry);
		Require(store.Save(path, document, error), "Cannot save post effects");
		SceneDocument reopened;
		SceneDocumentStore reader(root, nullptr, &registry);
		Require(reader.Load(path, reopened, error) && EqualDocument(reopened, document), "Post effects did not round trip");
		document.postEffects[1].enabled = true;
		Require(!EqualDocument(reopened, document), "Post effect change was not detected as an edit");

		//========================================
		// 未登録・未定義項目・範囲外・非有限は拒否する
		const auto rejects = [&](PostEffectEntry entry, const char *message) {
			SceneDocument invalid;
			invalid.postEffects = {std::move(entry)};
			std::string reason;
			Require(!store.ValidateAssets(invalid, reason) && !reason.empty(), message);
		};
		rejects({"missing", true, {}}, "Unknown post effect id was accepted");
		rejects({"vignette", true, {{"unknown", {}}}}, "Unknown post effect parameter was accepted");
		rejects({"vignette", true, {{"strength", {2.0f, 0.0f, 0.0f, 0.0f}}}}, "Out-of-range post effect value was accepted");
		rejects({"vignette", true, {{"strength", {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 0.0f}}}},
			"Non-finite post effect value was accepted");
		SceneDocument tooMany;
		tooMany.postEffects.assign(kMaxPostEffectStack + 1, PostEffectEntry{"grayscale", true, {}});
		Require(!store.ValidateAssets(tooMany, error), "Post effect stack above the constant buffer capacity was accepted");
	}

	///=============================================================================
	/// 保存・専用C++実行・選択反映の回帰
	void VerifyProductionScene() {
		using namespace MagEngine;
		const auto root = std::filesystem::current_path();
		const auto scenePath = std::filesystem::path("resources/config/scenes/production_preview.json");
		const auto savedPath = root / "ProductionRoundTrip.json";
		SceneDocument source;
		std::string error;
		SceneDocumentStore author(root);
		Require(author.Load(root / scenePath, source, error), "Cannot load production preview");
		Require(author.Save(savedPath, source, error), "Cannot save production preview");
		SceneDocument edited;
		SceneDocumentStore reopened(root);
		Require(reopened.Load(savedPath, edited, error) && EqualDocument(edited, source), "Saved scene did not round trip");

		PlaySession play;
		Require(play.Start(edited, error), "Cannot start preview play session");
		World world(play.Runtime());
		auto scene = CreateGameScene(scenePath);
		Require(scene->OnEnter(world, error), "Preview scene OnEnter failed");
		scene->OnUpdate(world, 1.0f / 60);
		Require(world.TryGetTransform(world.RequireObject(1))->rotate.y > 0, "Dedicated C++ did not rotate preview");
		Require(play.RecordUserEdit(1, "name", "Selected edit", error), "Cannot record preview edit");
		Require(play.RecordUserEdit(1, "visible", false, error), "Cannot record second preview edit");
		play.Stop();
		EditorHistory history;
		const std::array selected{EditorPropertyKey{1, "name"}};
		Require(play.ApplySelected(edited, selected, history, error), "Cannot apply selected Preview edit");
		Require(edited.objects.front().name == "Selected edit" && edited.objects.front().visible &&
			edited.objects.front().transform.rotate.y == 0, "Unselected or runtime motion leaked into saved state");
		Require(history.Undo(edited) && EqualDocument(edited, source), "Undo did not restore the editing scene");
		Require(reopened.Save(savedPath, edited, error), "Cannot save after undo");
	}
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
	try {
		VerifyWorld();
		VerifyFixedMotion();
		VerifyLegacyImport();
		VerifySceneSaveConflict();
		VerifyBuiltinEditorTypes();
		VerifyPostEffectDocument();
		VerifyMicrophoneAnalysis();
		Require(MagEngine::EditorInputTests::VerifySimulationInput(), "Input was lost before a tick or repeated across ticks");
		VerifyProductionScene();
		ProductionRegression regression;
		regression.Run();
		return 0;
	} catch (const std::exception &error) {
		Logger::Log(error.what(), Logger::LogLevel::Error);
		return 1;
	}
}
