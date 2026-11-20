/*********************************************************************
 * \file   ModelManager.h
 * \brief  読込済みモデルの所有と共有
 *
 * \author Harukichimaru
 * \date   November 2024
 * \note
 *********************************************************************/
#pragma once
//========================================
// 自作ヘッダファイル
#include "Model.h"
#include "ModelSetup.h"
//========================================
// 標準ライブラリ
#include <map>
#include <memory>
#include <string>
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {
	class TextureManager;
	/// @brief モデルを資産パスで管理し、利用側に非所有参照を提供する。
	class ModelManager {
		///--------------------------------------------------------------
		///						 シングルトン化
	private:
		// コンストラクタ
		ModelManager() = default;
		// デストラクタ
		~ModelManager() = default;
		// コピーコンストラクタ
		ModelManager(const ModelManager &) = delete;
		// 代入演算子
		ModelManager &operator=(const ModelManager &) = delete;

		///--------------------------------------------------------------
		///							メンバ関数
	public:
		/// \brief 初期化
		void Initialize(DirectXCore *dxCore, TextureManager &textureManager);

		/**----------------------------------------------------------------------------
		 * \brief  LoadModel モデルの読み込み
		 * \param  filePath ファイルパス
		 * \note 検証・GPU生成・テクスチャ読込の成功後に登録する。失敗は資産名付き例外で通知する。
		 */
		void LoadModel(const std::string &filePath);

		/**----------------------------------------------------------------------------
		 * \brief  FindModel モデルデータの検索
		 * \param  filePath ファイルパス
		 * \note 検証・GPU生成・テクスチャ読込の成功後に登録する。失敗は資産名付き例外で通知する。
		 * \return Model* モデルデータ
		 * \note
		 */
		Model *FindModel(const std::string &filePath);

		/**----------------------------------------------------------------------------
		 * \brief  Finalize 終了処理
		 * \note
		 */
		void Finalize();

		///--------------------------------------------------------------
		///							静的メンバ関数
	public:
		///--------------------------------------------------------------
		///							入出力関数

		// \brief  GetModelSetup モデルセットアップの取得
		// \return ModelSetup* モデルセットアップポインタ
		ModelSetup *GetModelSetup() const {
			return modelSetup_.get();
		}

	public:
		/**----------------------------------------------------------------------------
		 * \brief  GetInstance インスタンス取得
		 * \return ModelManager* インスタンス
		 * \note
		 */
		static ModelManager *GetInstance();

		///--------------------------------------------------------------
		///							メンバ変数
	private:
		//========================================
		// モデル共通部
		std::unique_ptr<ModelSetup> modelSetup_ = nullptr;

		//========================================
		// モデルデータコンテナ
		// NOTE:vectorだと検索が遅いのでmapを使う
		std::map<std::string, std::unique_ptr<Model>> models_;
	};
}
