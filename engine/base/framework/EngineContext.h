/*********************************************************************
 * \file   EngineContext.h
 * \brief  エンジン共通サービスへの非所有参照をまとめるコンテキスト
 *
 * \author Harukichimaru
 * \date   June 2026
 * \note   NOTE: エンジンのサービスはすべて Framework が所有し、この Context で非所有参照として渡す（GetInstance は持たない）
 *********************************************************************/
#pragma once

#include <cassert>

namespace MagEngine {
	class Input;
	class MicrophoneInput;
	class CameraManager;
	class LightManager;
	class TextureManager;
	class ModelManager;
	class AudioManager;
	class DirectXCore;
	class SpriteSetup;
	class Object3dSetup;
	class ParticleSetup;
	class SkyboxSetup;
	class CloudSetup;
	class TrailEffectSetup;
	class TrailEffectManager;
	class DebugTextManager;
	class LineManager;
	class EditorUiSystem;
	class TextRenderer;
	class PostEffectManager;

	///=============================================================================
	///                         エンジンコンテキスト
	/// NOTE: 所有権は各ManagerやFramework側に残し、Sceneへ長寿命サービスを明示的に渡す。
	struct EngineContext {
		Input *input = nullptr;
		MicrophoneInput *microphone = nullptr; // Framework が所有。作品が Start するまで機器は開かない
		CameraManager *cameraManager = nullptr;
		LightManager *lightManager = nullptr;
		TextureManager *textureManager = nullptr;
		ModelManager *modelManager = nullptr;
		AudioManager *audio = nullptr;
		DirectXCore *graphics = nullptr;
		SpriteSetup *spriteSetup = nullptr;
		Object3dSetup *object3dSetup = nullptr;
		ParticleSetup *particleSetup = nullptr;
		SkyboxSetup *skyboxSetup = nullptr;
		CloudSetup *cloudSetup = nullptr;
		TrailEffectSetup *trailEffectSetup = nullptr;
		TrailEffectManager *trailEffectManager = nullptr;
		DebugTextManager *debugTextManager = nullptr;
		LineManager *lineManager = nullptr;
		EditorUiSystem *editorUiSystem = nullptr;
		TextRenderer *textRenderer = nullptr;
		PostEffectManager *postEffects = nullptr; // Framework が所有。画面効果の登録と適用リストの受け渡し

		/// \brief 必須サービスが設定済みか検証する
		void Validate() const {
			// 処理内容：SceneとScene所有ゲームロジックが必ず使う依存を検証する
			// 理由：初期化順の誤りを Debug 時に明確化するため
			assert(input);
			assert(microphone);
			assert(cameraManager);
			assert(lightManager);
			assert(textureManager);
			assert(modelManager);
			assert(audio);
			assert(graphics);
			assert(spriteSetup);
			assert(object3dSetup);
			assert(particleSetup);
			assert(skyboxSetup);
			assert(cloudSetup);
			assert(trailEffectSetup);
			assert(trailEffectManager);
			assert(debugTextManager);
			assert(lineManager);
			assert(postEffects);
			// NOTE: ReleaseではEditor UIを生成しない。
#ifdef _DEBUG
			assert(editorUiSystem);
#endif // _DEBUG
		}
	};
}
