/*********************************************************************
 * \file   ParticleSetup.h
 * \brief
 *
 * \author Harukichimaru
 * \date   December 2024
 * \note
 *********************************************************************/
#pragma once
#include "Camera.h"
#include "DirectXCore.h"
#include "SrvSetup.h"
#include "engine/render/pipeline/PipelineRecipe.h"
 ///=============================================================================
 ///                        namespace MagEngine
namespace MagEngine {
	class TextureManager;
	/// @brief 粒子のインスタンス描画に共通のパイプラインを管理する。
	class ParticleSetup {
		///--------------------------------------------------------------
		///						 メンバ関数
	public:
		/**----------------------------------------------------------------------------
		 * \brief  Initialize 初期化
		 * \param  dxManager ダイレクトXマネージャー
		 */
		void Initialize(DirectXCore *dxCore, SrvSetup *srvSetup, TextureManager &textureManager);

		/**----------------------------------------------------------------------------
		 * \brief  CommonDrawSetup 共通描画設定
		 */
		void CommonDrawSetup();

		/// @brief シェーダーを再コンパイルして PSO を作り直す（Debug の「シェーダー再読込」用）
		/// @note GPU 待機後に呼ぶ。作成に失敗した PSO は差し替えず、例外で理由を返す。
		void ReloadPipeline() { CreateGraphicsPipeline(); }

		///--------------------------------------------------------------
		///						 静的メンバ関数
	private:
		/**----------------------------------------------------------------------------
		 * \brief  CreateRootSignature ルートシグネチャーの作成
		 */
		void CreateRootSignature();

		/**----------------------------------------------------------------------------
		 * \brief  CreateGraphicsPipeline グラフィックスパイプラインの作成
		 */
		void CreateGraphicsPipeline();

		/// @brief 所有中のRootSignatureを使ってParticle用Recipeを作成
		PipelineRecipe CreateRecipe() const;

		///--------------------------------------------------------------
		///							入出力関数
	public:
		/**----------------------------------------------------------------------------
		 * \brief  GetDXManager DirectXCore取得
		 * \return
		 */
		DirectXCore *GetDXManager() const {
			return dxCore_;
		}

		/**----------------------------------------------------------------------------
		 * \brief  GetSrvSetup SrvSetup取得
		 * \return
		 */
		SrvSetup *GetSrvSetup() const {
			return srvSetup_;
		}

		TextureManager &GetTextureManager() const {
			return *textureManager_;
		}

		/**----------------------------------------------------------------------------
		 * \brief  SetCamera デフォルトカメラの設定
		 * \param  camera
		 */
		void SetDefaultCamera(Camera *camera) {
			this->defaultCamera_ = camera;
		}
		/*
		 * \brief  GetCamera デフォルトカメラの取得
		 * \return
		 */
		Camera *GetDefaultCamera() {
			return defaultCamera_;
		}

		/**----------------------------------------------------------------------------
		 * \brief  GetRootSignature ルートシグネチャの取得
		 * \return
		 */
		Microsoft::WRL::ComPtr<ID3D12RootSignature> GetRootSignature() const {
			return rootSignature_;
		}

		/**----------------------------------------------------------------------------
		 * \brief  GetGraphicsPipelineState グラフィックスパイプラインステートの取得
		 * \return
		 */
		Microsoft::WRL::ComPtr<ID3D12PipelineState> GetGraphicsPipelineState() const {
			return graphicsPipelineState_;
		}

		/// @brief Particle用PSO設定をRecipeとして作成
		static PipelineRecipe CreateDefaultRecipe(ID3D12RootSignature *rootSignature);

		///--------------------------------------------------------------
		///							メンバ変数
	private:
		//========================================
		// DirectXCoreポインタ
		DirectXCore *dxCore_ = nullptr;
		// SrvSetupポインタ
		SrvSetup *srvSetup_ = nullptr;
		// テクスチャ管理器はFrameworkが所有するため、ここでは寿命を持たない
		TextureManager *textureManager_ = nullptr;

		//========================================
		// RootSignature
		Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;

		//========================================
		// グラフィックスパイプライン
		Microsoft::WRL::ComPtr<ID3D12PipelineState> graphicsPipelineState_;

		//========================================
		// デフォルトカメラ
		Camera *defaultCamera_ = nullptr;
	};
}
