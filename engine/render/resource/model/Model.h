/*********************************************************************
 * \file   Model.h
 * \brief  モデル資産の読み込みと描画
 *
 * \author Harukichimaru
 * \date   November 2024
 * \note
 *********************************************************************/
#pragma once
#include "MagMath.h"
//========================================
// DX12include
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <optional>
#pragma comment(lib, "d3d12.lib")	
#pragma comment(lib, "dxgi.lib")
//========================================
// DXC
#include <dxcapi.h>
#pragma comment(lib, "dxcompiler.lib")
//---------------------------------------
// assimpライブラリ
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {
	class ModelSetup;
	/// @brief モデルの頂点バッファと全範囲で共有するマテリアル定数を所有する。
	class Model {

		///--------------------------------------------------------------
		///							メンバ関数
	public:
		/// \brief 初期化
		/// @note 成功時のみ描画資源を公開する。失敗は資産名付き例外。生成済みモデルへの再初期化は拒否する。
		void Initialize(ModelSetup *modelSetup, const std::string &directorypath, const std::string &filename);

		/// \brief 更新
		void Update();

		/// @brief モデル所有のCPU頂点と読込時の材質範囲。モデル破棄まで有効な読み取り専用参照
		const MagMath::ModelData &GetModelData() const { return modelData_; }

		/// \brief 描画
		void Draw();

		/// @brief 四角形向けに先頭の最大 2 三角形をインスタンス描画する。
		void InstancingDraw(uint32_t instanceCount);

		/// @brief 読み込み済みモデルの全範囲で使う diffuse テクスチャを差し替える。
		/// @note モデルを共有するすべてのオブジェクトに適用する。読込失敗時は直前の表示を維持する。
		void ChangeTexture(const std::string &textureFilePath);

		///--------------------------------------------------------------
		///							静的メンバ関数
	private:
		friend struct AssetSafetyTests; // デバイス非依存の読み込み境界を直接検証するための限定アクセス
		/**----------------------------------------------------------------------------
		 * \brief  LoadMaterialTemplateFile .mtlファイル読み込み
		 * \param  directoryPath ディレクトリパス
		 * \param  filename ファイルネーム
		 * \return materialData マテリアルデータ
		 * \note
		 */
		MagMath::MaterialData LoadMaterialTemplateFile(const std::string &directoryPath, const std::string &filename);

		/**----------------------------------------------------------------------------
		 * \brief  LoadObjFile .objファイル読み込み
		 * \param  directoryPath ディレクトリパス
		 * \param  filename ファイルネーム
		 * \note   GPU生成前にCPUデータ全体を検証し、失敗はファイル名付き例外で通知する。
		 */
		static MagMath::ModelData LoadModelFile(const std::string &directoryPath, const std::string &filename);

		/// @brief ReadNode ノードの読み込み
		/// @param node ノード
		/// @return ノードデータ
		MagMath::Node ReadNode(aiNode *node);

		/**----------------------------------------------------------------------------
		 * \brief  頂点バッファの作成
		 * \note
		 */
		void CreateVertexBuffer();

		/**----------------------------------------------------------------------------
		 * \brief  マテリアルバッファの作成
		 * \note
		 */
		void CreateMaterialBuffer();

		/// @brief 先頭から指定頂点数までを、材質範囲と重なる区間ごとに描画する。
		/// @note 呼び出し元で頂点ビューとマテリアル定数バッファを設定しておく。
		void DrawMeshRanges(ID3D12GraphicsCommandList *commandList, uint32_t instanceCount, uint32_t vertexCount);

		///--------------------------------------------------------------
		///							入出力関数
	public:
		/**----------------------------------------------------------------------------
		 * \brief  SetMaterialColor マテリアルカラーの設定
		 * \param  color カラー
		 */
		void SetMaterialColor(const MagMath::Vector4 &color) {
			materialData_->color = color;
		}

		/**----------------------------------------------------------------------------
		 * \brief  GetMaterialColor マテリアルカラーの取得
		 * \return
		 */
		MagMath::Vector4 GetMaterialColor() const {
			return materialData_->color;
		}

		/**----------------------------------------------------------------------------
		 * \brief  SetShininess 光沢度の設定
		 * \param  shininess
		 */
		void SetShininess(float shininess) {
			materialData_->shininess = shininess;
		}

		/**----------------------------------------------------------------------------
		 * \brief  GetShininess 光沢度の取得
		 * \return
		 */
		float GetShininess() const {
			return materialData_->shininess;
		}

		/**----------------------------------------------------------------------------
		 * \brief  SetEnvironmentMapEnabled 環境マップの有効/無効設定
		 * \param  enabled 有効フラグ
		 */
		void SetEnvironmentMapEnabled(bool enabled) {
			materialData_->enableEnvironmentMap = enabled ? 1 : 0;
		}

		/**----------------------------------------------------------------------------
		 * \brief  GetEnvironmentMapEnabled 環境マップの有効/無効取得
		 * \return
		 */
		bool GetEnvironmentMapEnabled() const {
			return materialData_->enableEnvironmentMap != 0;
		}

		/**----------------------------------------------------------------------------
		 * \brief  SetEnvironmentMapStrength 環境マップの強度設定
		 * \param  strength 強度
		 */
		void SetEnvironmentMapStrength(float strength) {
			materialData_->environmentMapStrength = strength;
		}

		/**----------------------------------------------------------------------------
		 * \brief  GetEnvironmentMapStrength 環境マップの強度取得
		 * \return
		 */
		float GetEnvironmentMapStrength() const {
			return materialData_->environmentMapStrength;
		}

		///--------------------------------------------------------------
		///							メンバ変数
	private:
		//---------------------------------------
		// ModelSetupポインタ
		ModelSetup *modelSetup_ = nullptr;

		//---------------------------------------
		// モデルデータ
		MagMath::ModelData modelData_;

		//---------------------------------------
		// 頂点データ
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexBuffer_;
		// マテリアル
		Microsoft::WRL::ComPtr<ID3D12Resource> materialBuffer_;

		///---------------------------------------
		/// バッファリソース内のデータを指すポインタ
		// 頂点
		MagMath::VertexData *vertexData_ = nullptr;
		// マテリアル
		MagMath::Material *materialData_ = nullptr;

		///---------------------------------------
		/// バッファリソースの使い道を指すポインタ
		// 頂点
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView_ = {};

		//---------------------------------------
		// 全範囲に共通の差し替え用SRV。テクスチャはTextureManagerが所有する。
		std::optional<D3D12_GPU_DESCRIPTOR_HANDLE> textureOverride_;
	};
}
