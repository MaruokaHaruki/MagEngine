/*********************************************************************
 * \file   CameraManager.h
 * \brief
 *
 * \author Harukichimaru
 * \date   January 2025
 * \note
 *********************************************************************/
#pragma once
#include "MagMath.h"
#include "Camera.h"
#include <map> // std::map を使用するためインクルード
#include <memory>
#include <string> // std::string を使用するためインクルード
 ///=============================================================================
 ///                        namespace MagEngine
namespace MagEngine {
	class Input;
	class LineManager;
///=============================================================================
///						カメラマネージャークラス
	class CameraManager {
		///--------------------------------------------------------------
		///						 メンバ関数
	public:
		CameraManager() = default;
		/**----------------------------------------------------------------------------
		 * \brief  ~CameraManager デストラクタ
		 */
		~CameraManager();
		/**----------------------------------------------------------------------------
		 * \brief  Finalize 終了処理
		 */
		void Finalize();
		/**----------------------------------------------------------------------------
		 * \brief  Initialize 初期化
		 * \param  input デバッグカメラの操作に使う入力。非所有で Finalize まで有効。nullptr ならデバッグカメラは動かない
		 */
		void Initialize(Input *input);
		/**----------------------------------------------------------------------------
		 * \brief  AddCamera カメラの追加
		 * \param  name カメラ名
		 */
		void AddCamera(const std::string &name);
		/**----------------------------------------------------------------------------
		 * \brief  GetCamera カメラの取得
		 * \param  name カメラ名
		 * \return
		 */
		Camera *GetCamera(const std::string &name) const;

		/// \brief 現在のカメラの設定
		void SetCurrentCamera(const std::string &name);

		/// \brief 現在のカメラの取得
		Camera *GetCurrentCamera() const;

		/// \brief 全てのカメラの更新
		void UpdateAll(LineManager &lineManager, float dt = 1.0f / 60.0f);
		/// @brief 編集ビューのカメラを優先する。呼び出し側が所有し、破棄前に解除する。
		void SetViewportCamera(Camera *camera) { viewportCamera_ = camera; }
		/// @brief 所有する全カメラの縦横比を描画寸法へ合わせる
		void SetRenderAspect(float aspect);

		/// @brief デバックカメラの更新
		void DebugCameraUpdate(float dt = 1.0f / 60.0f);

		/// @brief デバックカメラの呼び出し
		void ChangeDebugCamera();

		/// @brief ImGuiの描画
		void DrawImGui();

		/// @brief デバッグカメラのトランスフォームをリセット
		void ResetDebugCameraTransform();

		/// @brief デバッグカメラのターゲット追従モードを切り替え
		void ToggleDebugCameraTargetLock();

		/// @brief デバッグカメラが見ている方向を取得
		MagMath::Vector3 GetDebugCameraForward() const;

		/// @brief デバッグ用の視覚情報を描画 (ラインなど)
		void DrawDebugVisualizations(LineManager &lineManager);

		/// @brief 特定のカメラのデバッグ表示を切り替える
		void ToggleCameraDebugView(const std::string &cameraName);

		///--------------------------------------------------------------
		///						 メンバ変数
	private:
		CameraManager(const CameraManager &) = delete;
		CameraManager &operator=(const CameraManager &) = delete;
		//========================================
		// カメラのコンテナ
		std::map<std::string, std::unique_ptr<Camera>> cameras_;
		Input *input_ = nullptr; // 非所有。Initialize で受け取り Finalize まで有効
		//========================================
		// 現在のカメラ名
		std::string currentCameraName_;
		Camera *viewportCamera_ = nullptr;
		float renderAspect_ = 0;
		// 過去のカメラ名
		std::string previousCameraName_;

		//========================================
		// デバッグカメラ用パラメータ
		MagMath::Vector3 debugCameraTarget_;
		float debugCameraDistanceToTarget_;
		bool isDebugCameraTargetLocked_;
		float debugCameraMoveSpeed_;
		float debugCameraRotateSpeed_;
		float debugCameraTargetMoveSpeed_;
		float debugCameraPanSpeed_;
		float debugCameraWheelZoomRate_;
		float debugCameraWheelMoveSpeed_;
		float debugCameraFastMultiplier_;
		float debugCameraSlowMultiplier_;

		// 各カメラのデバッグ表示フラグ
		std::map<std::string, bool> cameraDebugViewFlags_;
	};
}
