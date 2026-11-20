/*********************************************************************
 * \file   DebugTextManager.h
 * \brief  デバッグテキスト表示管理クラス
 *
 * \author Harukichimaru
 * \date   February 2025
 * \note   3D空間とスクリーン空間のテキスト表示を管理
 *********************************************************************/
#pragma once
#include "Camera.h"
#include "Object3d.h"
#include "MagMath.h"
#include "WinApp.h"
#include <string>
#include <unordered_map>
#include <vector>

// Forward declaration for ImFont
struct ImFont;

/// @brief デバッグテキストの情報構造体
struct DebugText {
	std::string text;		// 表示テキスト
	MagMath::Vector3 worldPosition;	// 3D空間上の位置
	MagMath::Vector4 color;			// テキストの色
	float scale;			// テキストスケール
	float duration;			// 表示時間（-1で無期限）
	float timer;			// 経過タイマー
	bool useScreenPosition; // true: スクリーン座標使用, false: ワールド座標使用
	MagMath::Vector2 screenPosition; // スクリーン座標（useScreenPositionがtrueの時）
	void *targetObject;		// 追従対象オブジェクト（nullptrで固定位置）
	std::string fontName;	// 使用するフォント名 (空の場合はデフォルトフォント)
	bool isFixedToScreen;	// true: カメラ移動に影響されない位置に表示
	MagMath::Vector2 fixedScreenPos; // 固定スクリーン位置（isFixedToScreenがtrueの時）
	bool isPersistent;		// true: テキストはClearAllTextsで削除されない
};

///=============================================================================
///                        namespace MagEngine
namespace MagEngine {

	/// @brief フレーム中のデバッグ表示要求を集約し、テキスト描画へ渡す。
	class DebugTextManager {
	public:
		// シングルトンインスタンスの取得
		static DebugTextManager *GetInstance();

		// 初期化
		void Initialize(WinApp *winApp);

		// 終了処理
		void Finalize();

		// 更新処理
		void Update();

		// ImGui描画処理
		void DrawImGui();

		// ImGuiでデバッグテキスト一覧を表示・管理するウィンドウを描画
		void DrawDebugTextManagerImGui();

		/// @brief 3D空間上にテキストを追加
		/// @param text 追加するテキスト
		/// @param position 3D空間上の位置
		/// @param color テキストの色（RGBA）
		/// @param duration 表示時間（-1で無期限）
		/// @param scale テキストのスケール
		/// @param fontName 使用するフォント名（空文字でデフォルトフォント）
		/// @param isFixedToScreen スクリーンに固定するかどうか（trueでカメラ移動の影響を受けない）
		/// @param isPersistent 永続的なテキストかどうか（trueでClearAllTextsで削除されない）
		void AddText3D(const std::string &text, const MagMath::Vector3 &position,
			const MagMath::Vector4 &color = { 1.0f, 1.0f, 1.0f, 1.0f },
			float duration = -1.0f, float scale = 1.0f,
			const std::string &fontName = "",
			bool isFixedToScreen = false,
			bool isPersistent = false);

		/// @brief 既存の3Dデバッグテキストの位置と色を更新
		bool UpdateText3D(const std::string &text, const MagMath::Vector3 &position,
			const MagMath::Vector4 &color);

		/// @brief 指定名の3Dデバッグテキストを削除
		void RemoveText3D(const std::string &text);

		// 3D空間上に軸名やポイント名などのデバッグ用のテキストを追加する簡易関数
		// これらは自動的に永続的なテキストになります
		void AddAxisLabels();
		void AddGridLabels(float gridSize = 5.0f, int gridCount = 4);
		void AddPointLabel(const std::string &label, const MagMath::Vector3 &position,
			const MagMath::Vector4 &color = { 1.0f, 1.0f, 1.0f, 1.0f });

		// スクリーン座標にテキスト追加
		// isPersistent: trueの場合、ClearAllTextsでテキストが削除されない
		void AddTextScreen(const std::string &text, const MagMath::Vector2 &position,
			const MagMath::Vector4 &color = { 1.0f, 1.0f, 1.0f, 1.0f },
			float duration = -1.0f, float scale = 1.0f,
			const std::string &fontName = "",
			bool isPersistent = false);

		// 全テキストの削除（永続的なテキストを除く）
		void ClearAllTexts();

		// 全てのテキストを削除（永続的なテキストを含む）
		void ClearAllTextsIncludingPersistent();

		// カメラの設定
		void SetCamera(Camera *camera) {
			camera_ = camera;
		}

		// デバッグテキスト表示切替
		void SetDebugTextEnabled(bool enabled) {
			isDebugTextEnabled_ = enabled;
		}
		bool IsDebugTextEnabled() const {
			return isDebugTextEnabled_;
		}

		// フォントのロード
		// fontName: 管理用のフォント名, filePath: ttf/otfファイルへのパス, size: フォントサイズ
		bool LoadFont(const std::string &fontName, const std::string &filePath, float size);

	private:
		DebugTextManager() = default;
		~DebugTextManager() = default;
		DebugTextManager(const DebugTextManager &) = delete;
		DebugTextManager &operator=(const DebugTextManager &) = delete;

		// 3D空間座標からスクリーン座標への変換
		MagMath::Vector2 WorldToScreen(const MagMath::Vector3 &worldPosition) const;

		// オブジェクトから位置を取得（テンプレート特殊化で各オブジェクトタイプに対応）
		template <typename T>
		MagMath::Vector3 GetObjectPosition(T *object) const;

		// メンバ変数
		static DebugTextManager *instance_;
		//========================================
		// WindowsAPI
		WinApp *winApp_ = nullptr;

		std::vector<DebugText> debugTexts_;
		Camera *camera_ = nullptr;
		bool isDebugTextEnabled_ = true;
		std::unordered_map<std::string, ImFont *> loadedFonts_; // ロード済みフォントのマップ

		// ImGui管理用フラグ
		bool showOnlyPersistent_ = false;  // 永続テキストのみ表示
		bool showOnly3DTexts_ = false;	   // 3Dテキストのみ表示
		bool showOnlyScreenTexts_ = false; // スクリーンテキストのみ表示
	};

	// Object3dクラス用の特殊化（GetPosition関数を持つ前提）
	template <>
	inline MagMath::Vector3 DebugTextManager::GetObjectPosition(Object3d *object) const {
		if(object) {
			return object->GetPosition();
		}
		return MagMath::Vector3{ 0, 0, 0 };
	}
}
