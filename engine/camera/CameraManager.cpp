/*********************************************************************
 * \file   CameraManager.cpp
 * \brief
 *
 * \author Harukichimaru
 * \date   January 2025
 * \note
 *********************************************************************/
#include "CameraManager.h"
#include "ImguiSetup.h"
#include "Input.h"
#include "LineManager.h" // LineManager をインクルード
#include <algorithm>
#include <cmath>
 ///=============================================================================
 ///                        namespace MagEngine
namespace MagEngine {
	///=============================================================================
	/// 描画寸法を全カメラへ反映する
	void CameraManager::SetRenderAspect(float aspect) {
		if (!std::isfinite(aspect) || aspect <= 0) return;
		renderAspect_ = aspect;
		for (auto &[name, camera] : cameras_) camera->SetAspectRatio(aspect);
	}

	///=============================================================================
	///						終了処理
	void CameraManager::Finalize() {
		cameras_.clear();
	}

	///=============================================================================
	///						初期化
	void CameraManager::Initialize(Input *input) {
		input_ = input;
		if(!cameras_.empty()) {
			return;
		}

		// デバックカメラの追加
		AddCamera("DebugCamera");
		cameraDebugViewFlags_["DebugCamera"] = false; // 初期状態ではデバッグカメラの視覚化はオフ
		// デフォルトカメラの追加
		AddCamera("DefaultCamera");
		cameraDebugViewFlags_["DefaultCamera"] = false; // 初期状態ではデフォルトカメラの視覚化はオフ
		// デフォルトカメラの設定
		SetCurrentCamera("DefaultCamera");

		// デバッグカメラ用パラメータの初期化
		debugCameraTarget_ = { 0.0f, 0.0f, 0.0f };
		debugCameraDistanceToTarget_ = 20.0f; // 初期距離を調整
		isDebugCameraTargetLocked_ = true;	  // 最初はターゲット追従モード
		debugCameraMoveSpeed_ = 0.6f;		  // フリーカメラ時の移動速度
		debugCameraRotateSpeed_ = 0.005f;	  // フリーカメラ時の回転速度
		debugCameraTargetMoveSpeed_ = 0.35f;
		debugCameraPanSpeed_ = 0.02f;
		debugCameraWheelZoomRate_ = 0.82f;
		debugCameraWheelMoveSpeed_ = 6.0f;
		debugCameraFastMultiplier_ = 4.0f;
		debugCameraSlowMultiplier_ = 0.25f;

		// 初期デバッグカメラのトランスフォーム設定
		ResetDebugCameraTransform();
	}

	///=============================================================================
	///                     カメラの追加
	void CameraManager::AddCamera(const std::string &name) {
		if(cameras_.contains(name)) {
			return;
		}

		// カメラを作成
		std::unique_ptr<Camera> camera = std::make_unique<Camera>();
		camera->Initialize();
		if (renderAspect_ > 0) { camera->SetAspectRatio(renderAspect_); camera->Update(); }

		// カメラを登録
		cameras_[name] = std::move(camera);
		// 新しいカメラのデバッグ表示フラグを初期化 (デフォルトはオフ)
		cameraDebugViewFlags_[name] = false;
	}

	///=============================================================================
	///						カメラの取得
	Camera *CameraManager::GetCamera(const std::string &name) const {
		auto it = cameras_.find(name);
		if(it != cameras_.end()) {
			return it->second.get();
		}
		return nullptr;
	}

	///=============================================================================
	///						使用カメラの設定
	void CameraManager::SetCurrentCamera(const std::string &name) {
		if(cameras_.find(name) != cameras_.end()) {
			currentCameraName_ = name;
		}
	}

	///=============================================================================
	///                     現在のカメラの取得
	Camera *CameraManager::GetCurrentCamera() const {
		return viewportCamera_ ? viewportCamera_ : GetCamera(currentCameraName_);
	}

	///=============================================================================
	///                     カメラの更新
	void CameraManager::UpdateAll(LineManager &lineManager, float dt) {
		if (!viewportCamera_ && currentCameraName_ == "DebugCamera") { DebugCameraUpdate(dt); }
		for(auto &pair : cameras_) {
			if(pair.second) {
				pair.second->Update();
			}
		}

		// 現在のカメラをLineManagerに設定 (メインの描画用)
		Camera *currentCam = GetCurrentCamera();
		if(currentCam) {
			lineManager.SetDefaultCamera(currentCam);
		}

		// デバックカメラの更新
		// 操作を適用した姿勢で視錐台を描画する。

		// デバッグ用の視覚情報を描画登録
		DrawDebugVisualizations(lineManager);
	}

	///=============================================================================
	///						デバックカメラの更新
	void CameraManager::DebugCameraUpdate(float dt) {
		auto *camera = GetCamera("DebugCamera");
		if (!camera) { return; }

		auto *input = input_;
		if (!input) { return; }
		auto pose = camera->GetTransform();
		const auto mouse = input->GetMouseMove();
		const float wheel = input->GetMouseWheel() / 16.0f;
		const bool shift = input->PushKey(DIK_LSHIFT) || input->PushKey(DIK_RSHIFT);
		const bool ctrl = input->PushKey(DIK_LCONTROL) || input->PushKey(DIK_RCONTROL);
		const bool dragging = input->PushMouseButton(1);
		const float speed = (shift ? debugCameraFastMultiplier_ : 1.0f) * (ctrl ? debugCameraSlowMultiplier_ : 1.0f);
		const float frameScale = std::clamp(dt, 0.0f, 0.1f) * 60.0f;

		if (dragging && !shift) {
			pose.rotate.x = std::clamp(pose.rotate.x + mouse.y * debugCameraRotateSpeed_, -1.55f, 1.55f);
			pose.rotate.y = std::remainder(pose.rotate.y + mouse.x * debugCameraRotateSpeed_, 6.283185307f);
		}

		const auto basis = MagMath::MakeAffineMatrix({1, 1, 1}, pose.rotate, {});
		const MagMath::Vector3 right{basis.m[0][0], basis.m[0][1], basis.m[0][2]};
		const MagMath::Vector3 up{basis.m[1][0], basis.m[1][1], basis.m[1][2]};
		const MagMath::Vector3 forward{basis.m[2][0], basis.m[2][1], basis.m[2][2]};
		const auto axis = [](bool positive, bool negative) {
			return static_cast<float>(positive) - static_cast<float>(negative);
		};
		const auto movement = MagMath::Normalize(
			right * axis(input->PushKey(DIK_D) || input->PushKey(DIK_RIGHTARROW), input->PushKey(DIK_A) || input->PushKey(DIK_LEFTARROW)) +
			forward * axis(input->PushKey(DIK_W) || input->PushKey(DIK_UPARROW), input->PushKey(DIK_S) || input->PushKey(DIK_DOWNARROW)) +
			MagMath::Vector3{0, axis(input->PushKey(DIK_E), input->PushKey(DIK_Q)), 0});
		const auto pan = dragging && shift ? right * -mouse.x + up * mouse.y : MagMath::Vector3{};
		if (isDebugCameraTargetLocked_) {
			const float distanceScale = (std::max)(debugCameraDistanceToTarget_, 1.0f) * 0.05f;
			debugCameraTarget_ = debugCameraTarget_ + (movement * (debugCameraTargetMoveSpeed_ * speed * frameScale) +
				pan * debugCameraPanSpeed_) * distanceScale;
			debugCameraDistanceToTarget_ = std::clamp(debugCameraDistanceToTarget_ *
				std::pow(debugCameraWheelZoomRate_, wheel * speed), 0.1f, 5000.0f);
			pose.translate = debugCameraTarget_ - forward * debugCameraDistanceToTarget_;
		} else {
			pose.translate = pose.translate + movement * (debugCameraMoveSpeed_ * speed * frameScale) +
				pan * (debugCameraPanSpeed_ * speed) + forward * (wheel * debugCameraWheelMoveSpeed_ * speed);
		}
		camera->SetTransform(pose);
	}

	///=============================================================================
	///						デバックカメラへの切り替え
	void CameraManager::ChangeDebugCamera() {
		if(currentCameraName_ != "DebugCamera") {
			previousCameraName_ = currentCameraName_;
			SetCurrentCamera("DebugCamera");
		} else {
			SetCurrentCamera(previousCameraName_);
		}
	}

	///=============================================================================
	///						Imgui描画
	void CameraManager::DrawImGui() {
		if (viewportCamera_) {
			ImGui::TextUnformatted("編集ビューのカメラを使用中");
			ImGui::TextUnformatted("右ドラッグで回転 / WASD・QE で移動 / ホイールで前後移動");
			return;
		}
		// EditorUiSystemがPanelの所有Windowを生成するため、ここでは内容だけを描画する。
		// カメラの情報を表示
		ImGui::Text("Current Camera: %s", currentCameraName_.c_str());
		if(ImGui::Button("Switch Main/Debug Camera")) {
			ChangeDebugCamera();
		}
		ImGui::Separator();

		ImGui::Text("Debug Camera Controls (for 'DebugCamera'):");
		ImGui::Text("RMB: Rotate / Shift+RMB: Pan / Wheel: Zoom or Move");
		ImGui::Text("WASD or Arrows: Move / Q,E: Down,Up / Shift: Fast / Ctrl: Slow");
		bool lockTarget = isDebugCameraTargetLocked_;
		if (ImGui::Checkbox("Lock Target", &lockTarget)) { ToggleDebugCameraTargetLock(); }
		if(ImGui::Button("Reset Debug Camera")) {
			ResetDebugCameraTransform();
		}

		if(isDebugCameraTargetLocked_) {
			ImGui::DragFloat3("Target Position", &debugCameraTarget_.x, 0.1f);
			ImGui::DragFloat("Distance to Target", &debugCameraDistanceToTarget_, 0.1f, 0.1f, 1000.0f);
			ImGui::DragFloat("Target Move Speed", &debugCameraTargetMoveSpeed_, 0.01f, 0.01f, 10.0f);
		} else {
			ImGui::DragFloat("Move Speed (Free)", &debugCameraMoveSpeed_, 0.01f, 0.01f, 10.0f);
		}
		ImGui::DragFloat("Rotate Speed", &debugCameraRotateSpeed_, 0.001f, 0.001f, 0.1f);
		ImGui::DragFloat("Pan Speed", &debugCameraPanSpeed_, 0.001f, 0.001f, 1.0f);
		ImGui::DragFloat("Wheel Zoom Rate", &debugCameraWheelZoomRate_, 0.001f, 0.5f, 0.98f);
		ImGui::DragFloat("Wheel Move Speed", &debugCameraWheelMoveSpeed_, 0.1f, 0.1f, 100.0f);
		ImGui::DragFloat("Fast Multiplier", &debugCameraFastMultiplier_, 0.1f, 1.0f, 20.0f);
		ImGui::DragFloat("Slow Multiplier", &debugCameraSlowMultiplier_, 0.01f, 0.01f, 1.0f);

		ImGui::Separator();
		ImGui::Text("All Cameras Info & Debug View:");
		for(auto &pair : cameras_) {
			if(pair.second) {
				ImGui::PushID(pair.first.c_str()); // IDの重複を避ける
				ImGui::Text("Name: %s", pair.first.c_str());
				MagMath::Transform camTransform = pair.second->GetTransform();
				ImGui::Text("Pos: %.2f, %.2f, %.2f", camTransform.translate.x, camTransform.translate.y, camTransform.translate.z);
				ImGui::Text("Rot: %.2f, %.2f, %.2f", camTransform.rotate.x, camTransform.rotate.y, camTransform.rotate.z);
				if(ImGui::Button("Set as Current")) {
					SetCurrentCamera(pair.first);
				}
				// 現在使用していないカメラの場合のみ、デバッグ表示のトグルを表示
				if(pair.first != currentCameraName_) {
					ImGui::SameLine();
					bool debugViewEnabled = cameraDebugViewFlags_[pair.first];
					if(ImGui::Checkbox("Show Debug Info", &debugViewEnabled)) {
						ToggleCameraDebugView(pair.first);
					}
				}
				ImGui::PopID();
				ImGui::Separator();
			}
		}
	}

	///=============================================================================
	///                     デバッグカメラのトランスフォームをリセット
	void CameraManager::ResetDebugCameraTransform() {
		debugCameraTarget_ = { 0.0f, 0.0f, 0.0f };
		debugCameraDistanceToTarget_ = 20.0f;
		// isDebugCameraTargetLocked_ は現在の設定を維持

		Camera *debugCamera = GetCamera("DebugCamera");
		if(debugCamera) {
			MagMath::Transform camTransform;
			camTransform.scale = { 1.0f, 1.0f, 1.0f };
			// 少し見下ろすような初期回転
			camTransform.rotate = { 0.3f, 0.0f, 0.0f };

			MagMath::Matrix4x4 rotationMatrix = MagMath::MakeAffineMatrix({1, 1, 1}, camTransform.rotate, {});
			MagMath::Vector3 directionToCamera = { 0.0f, 0.0f, -1.0f }; // カメラはターゲットのZ軸負方向
			directionToCamera = Conversion(directionToCamera, rotationMatrix);
			camTransform.translate = debugCameraTarget_ + directionToCamera * debugCameraDistanceToTarget_;

			debugCamera->SetTransform(camTransform);
		}
	}

	///=============================================================================
	///                     デバッグカメラのターゲット追従モードを切り替え
	void CameraManager::ToggleDebugCameraTargetLock() {
		isDebugCameraTargetLocked_ = !isDebugCameraTargetLocked_;
		if (isDebugCameraTargetLocked_) {
			if (const auto *camera = GetCamera("DebugCamera")) {
				const auto pose = camera->GetTransform();
				const auto basis = MagMath::MakeAffineMatrix({1, 1, 1}, pose.rotate, {});
				debugCameraTarget_ = pose.translate + MagMath::Conversion({0, 0, 1}, basis) * debugCameraDistanceToTarget_;
			}
		}
	}

	///=============================================================================
	///                     デバッグカメラが見ている方向を取得
	MagMath::Vector3 CameraManager::GetDebugCameraForward() const {
		Camera *debugCamera = GetCamera("DebugCamera");
		if(!debugCamera) {
			return { 0.0f, 0.0f, 1.0f };
		}

		MagMath::Transform cameraTransform = debugCamera->GetTransform();
		if(isDebugCameraTargetLocked_) {
			MagMath::Vector3 targetDirection = debugCameraTarget_ - cameraTransform.translate;
			if(Length(targetDirection) > 0.001f) {
				return Normalize(targetDirection);
			}
		}

		// ターゲットロック解除時は、移動処理と同じローカルZ+を正面として扱う。
		MagMath::Matrix4x4 rotationMatrix = MagMath::MakeAffineMatrix({1, 1, 1}, cameraTransform.rotate, {});
		MagMath::Vector3 forward = { 0.0f, 0.0f, 1.0f };
		forward = Conversion(forward, rotationMatrix);
		return Normalize(forward);
	}

	///=============================================================================
	///						デバッグ用の視覚情報を描画
	void CameraManager::DrawDebugVisualizations(LineManager &lineManager) {
		// LineManagerが現在使用しているカメラを一時的に保存
		Camera *originalLineManagerCamera = lineManager.GetDefaultCamera();
		Camera *currentActiveMainCamera = GetCurrentCamera(); // メインの描画に使用するカメラ

		for(auto const &[name, cam_ptr] : cameras_) {
			// 現在アクティブなカメラはスキップ
			if(name == currentCameraName_) {
				continue;
			}

			// デバッグ表示フラグがオフのカメラはスキップ
			if(cameraDebugViewFlags_.count(name) && !cameraDebugViewFlags_[name]) {
				continue;
			}

			Camera *targetCamera = cam_ptr.get();
			if(!targetCamera) {
				continue;
			}

			// LineManagerのカメラを一時的にメインの描画カメラに設定
			// これにより、非アクティブカメラの情報が、現在アクティブなカメラの視点から描画される
			if(currentActiveMainCamera) {
				lineManager.SetDefaultCamera(currentActiveMainCamera);
			}

			MagMath::Transform camTransform = targetCamera->GetTransform();
			MagMath::Matrix4x4 rotationMatrix = MagMath::MakeAffineMatrix({1, 1, 1}, camTransform.rotate, {});

			MagMath::Vector3 camPos = camTransform.translate;
			float axisLength = 1.5f;
			float arrowHeadSize = 0.15f;

			// カメラの前方ベクトル (Z軸) - 青
			MagMath::Vector3 forward = { 0.0f, 0.0f, 1.0f };
			forward = Conversion(forward, rotationMatrix);
			forward = Normalize(forward);
			lineManager.DrawArrow(camPos, camPos + forward * axisLength, { 0.0f, 0.0f, 1.0f, 1.0f }, arrowHeadSize);

			// カメラの上方ベクトル (Y軸) - 緑
			MagMath::Vector3 up = { 0.0f, 1.0f, 0.0f };
			up = Conversion(up, rotationMatrix);
			up = Normalize(up);
			lineManager.DrawArrow(camPos, camPos + up * axisLength, { 0.0f, 1.0f, 0.0f, 1.0f }, arrowHeadSize);

			// カメラの右方ベクトル (X軸) - 赤
			MagMath::Vector3 right = { 1.0f, 0.0f, 0.0f };
			right = Conversion(right, rotationMatrix);
			right = Normalize(right);
			lineManager.DrawArrow(camPos, camPos + right * axisLength, { 1.0f, 0.0f, 0.0f, 1.0f }, arrowHeadSize);

			// "DebugCamera" の場合、ターゲット情報を表示 (ターゲット追従モードがオンの場合)
			if(name == "DebugCamera" && isDebugCameraTargetLocked_) {
				lineManager.DrawLine(camPos, debugCameraTarget_, { 1.0f, 1.0f, 0.0f, 1.0f });
				lineManager.DrawSphere(debugCameraTarget_, 0.1f, { 1.0f, 1.0f, 0.0f, 1.0f }, 8);
			}
		}

		// LineManagerのカメラを元に戻す
		if(originalLineManagerCamera) {
			lineManager.SetDefaultCamera(originalLineManagerCamera);
		} else if(currentActiveMainCamera) {
			lineManager.SetDefaultCamera(currentActiveMainCamera);
		}
	}

	///=============================================================================
	///                     特定のカメラのデバッグ表示を切り替える
	void CameraManager::ToggleCameraDebugView(const std::string &cameraName) {
		if(cameraDebugViewFlags_.count(cameraName)) {
			cameraDebugViewFlags_[cameraName] = !cameraDebugViewFlags_[cameraName];
		}
	}

	///=============================================================================
	///                     デストラクタ
	CameraManager::~CameraManager() {
		cameras_.clear();
	}
}
