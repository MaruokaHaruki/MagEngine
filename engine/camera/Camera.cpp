/*********************************************************************
 * \file   Camera.cpp
 * \brief
 *
 * \author Harukichimaru
 * \date   December 2024
 * \note
 *********************************************************************/
#include "Camera.h"
#include "WinApp.h"
//---------------------------------------
// 自作数学関数
#include "MagMath.h"
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {

///=============================================================================
///						デフォルトコンストラクタ
	Camera::Camera()
		: transform_({{1, 1, 1}, {0.2f, 0, 0}, {0, 4, -16}}),
		  verticalFov_(0.45f),
		  aspectRatio_(static_cast<float>(WinApp::kWindowWidth_) / WinApp::kWindowHeight_),
		  nearClipRange_(0.1f), farClipRange_(100.0f) {
		Update();
	}

	///=============================================================================
	///						初期化
	void Camera::Initialize() {
	}

	///=============================================================================
	///						更新
	void Camera::Update() {
		// ---------------------------------------
		// cameraTransformからcameraMatrixを作成
		worldMatrix_ = MakeAffineMatrix(transform_.scale, transform_.rotate, transform_.translate);
		// cameraTransformからviewMatrixを作成
		viewMatrix_ = Inverse4x4(worldMatrix_);

		//---------------------------------------
		// 正射影行列の作成
		projectionMatrix_ = MagMath::MakePerspectiveFovMatrix(
			verticalFov_,
			aspectRatio_,
			nearClipRange_,
			farClipRange_);

		//========================================
		// ビュー・プロジェクション行列を計算
		viewProjectionMatrix_ = MagMath::Multiply4x4(viewMatrix_, projectionMatrix_);
	}
}