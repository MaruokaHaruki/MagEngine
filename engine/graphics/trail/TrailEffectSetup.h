/*********************************************************************
 * \file   TrailEffectSetup.h
 * \brief  トレイルエフェクトセットアップクラス
 *
 * \author MagEngine
 * \date   March 2026
 * \note   トレイルレンダリング用のルートシグネチャとパイプライン設定を管理
 *********************************************************************/
#pragma once
#include "engine/render/pipeline/PipelineRecipe.h"
#include <d3d12.h>
#include <stdexcept>
#include <wrl/client.h>

///=============================================================================
///                        namespace MagEngine
namespace MagEngine {

	///=============================================================================
	///						前方宣言
	class DirectXCore;
	class Camera;
	class SrvSetup;

	///=============================================================================
	///						クラス
	class TrailEffectSetup {
		///--------------------------------------------------------------
		///						 メンバ関数
	public:
		/**----------------------------------------------------------------------------
		 * \brief  初期化
		 * \param  dxCore DirectXCoreポインタ
		 */
		void Initialize(DirectXCore *dxCore);

		/**----------------------------------------------------------------------------
		 * \brief  共通描画設定
		 * \note   パイプラインとルートシグネチャをセット
		 */
		void CommonDrawSetup();

		///--------------------------------------------------------------
		///						 入出力関数
	public:
		/**----------------------------------------------------------------------------
		 * \brief  GetDXCore DirectXCoreの取得
		 * \return DirectXCoreポインタ
		 */
		DirectXCore *GetDXCore() const {
			return dxCore_;
		}

		/**----------------------------------------------------------------------------
		 * \brief  SetDefaultCamera デフォルトカメラの設定
		 * \param  camera Cameraポインタ
		 */
		void SetDefaultCamera(Camera *camera) {
			defaultCamera_ = camera;
		}

		/**----------------------------------------------------------------------------
		 * \brief  GetDefaultCamera デフォルトカメラの取得
		 * \return Cameraポインタ
		 */
		Camera *GetDefaultCamera() const {
			return defaultCamera_;
		}

		/**----------------------------------------------------------------------------
		 * \brief  SetSrvSetup SrvSetupの設定
		 * \param  srvSetup SrvSetupポインタ
		 */
		void SetSrvSetup(SrvSetup *srvSetup) {
			srvSetup_ = srvSetup;
		}

		/// @brief シェーダーを再コンパイルして PSO を作り直す（Debug の「シェーダー再読込」用）
		/// @note GPU 待機後に呼ぶ。作成に失敗した PSO は差し替えず、例外で理由を返す。
		void ReloadPipeline() { CreateGraphicsPipeline(); }

		///--------------------------------------------------------------
		///						 静的メンバ関数
	private:
		/**----------------------------------------------------------------------------
		 * \brief  ルートシグネチャの作成
		 */
		void CreateRootSignature();

		/**----------------------------------------------------------------------------
		 * \brief  グラフィックスパイプラインの作成
		 */
		void CreateGraphicsPipeline();

		/**----------------------------------------------------------------------------
		 * \brief  所有中のRootSignatureを使ってTrail用Recipeを作成
		 */
		PipelineRecipe CreatePipelineRecipe() const;

	public:
		/**----------------------------------------------------------------------------
		 * \brief  Trail用PSO設定をRecipeとして作成
		 */
		static PipelineRecipe CreateDefaultRecipe(ID3D12RootSignature *rootSignature);

		///--------------------------------------------------------------
		///						 メンバ変数
	private:
		//========================================
		// DirectXCoreポインタ
		DirectXCore *dxCore_ = nullptr;

		//========================================
		// Cameraポインタ
		Camera *defaultCamera_ = nullptr;

		//========================================
		// SrvSetupポインタ
		SrvSetup *srvSetup_ = nullptr;

		//========================================
		// RootSignature
		Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;

		//========================================
		// グラフィックスパイプライン
		Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_;
	};
}
