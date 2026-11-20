/*********************************************************************
 * \file   ImguiSetup.h
 * \brief  ImGui セットアップと管理クラス
 *
 * \author Harukichimaru
 * \date   December 2024
 * \note   ImGui初期化、スタイル設定、イベント処理を管理
 *********************************************************************/
#pragma once
//---------------------------------------
// base
#include "DirectXCore.h"
#include "WinApp.h"
//---------------------------------------
// ImGui
#include "imgui.h"
#include "imgui_internal.h"
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>
///=============================================================================
///                        namespace MagEngine
namespace MagEngine {

	//---------------------------------------
	// imguiStyle
	enum Style {
		DARK,
		LIGHT,
		CLASSIC,
		EDITOR,
		CYBER,
		GREEN,
	};

	///=============================================================================
	///						ImGuiのセットアップ
	class ImguiSetup {

		///--------------------------------------------------------------
		///							メンバ関数
	public:
		/// \brief 初期化 使用カラーの設定
		void Initialize(WinApp *winApp, DirectXCore *dxCore, Style style = Style::DARK);

		/**----------------------------------------------------------------------------
		 * \brief  Begin ImGui受付開始処理
		 */
		void Begin();

		/**----------------------------------------------------------------------------
		 * \brief  End ImGui受付終了処理
		 */
		void End();

		/**----------------------------------------------------------------------------
		 * \brief  Draw 描画
		 */
		void Draw();

		/**----------------------------------------------------------------------------
		 * \brief  Finalize 終了処理
		 */
		void Finalize();

		/**----------------------------------------------------------------------------
		 * \brief  StyleColorsCyberGreen ImGuiのサイバースタイル
		 * \param  style スタイル
		 */
		void StyleColorsCyberGreen(ImGuiStyle &style);

		/**----------------------------------------------------------------------------
		 * \brief  StyleColorsDarkGreen
		 * \param  style
		 */
		void StyleColorsDarkGreen(ImGuiStyle &style);

		/**----------------------------------------------------------------------------
		 * \brief  StyleColorsEditorDark エディター向けの視認性重視スタイル
		 * \param  style スタイル
		 */
		void StyleColorsEditorDark(ImGuiStyle &style);

		/**----------------------------------------------------------------------------
		 * \brief  ShowPerformanceMonitor
		 */
		void ShowPerformanceMonitor();

		/**----------------------------------------------------------------------------
		 * \brief  RegisterTextureForImGui ImGui用にテクスチャハンドルを登録
		 * \param  resource D3D12リソース
		 * \return ImGui用テクスチャハンドル
		 */
		ImTextureID RegisterTextureForImGui(ID3D12Resource *resource);

		/**----------------------------------------------------------------------------
		 * \brief  GetSrvDescriptorHeap ImGui用SRVディスクリプタヒープ取得
		 * \return ディスクリプタヒープポインタ
		 */
		ID3D12DescriptorHeap *GetSrvDescriptorHeap() const {
			return dxCore_ ? dxCore_->GetResourceAllocator().GetHeap() : nullptr;
		}
		/**----------------------------------------------------------------------------
		 * \brief  LoadFont フォントをロード
		 * \param  fontName 管理用のフォント名
		 * \param  filePath フォントファイルへのパス
		 * \param  size フォントサイズ
		 * \return ロードに成功したか
		 */
		bool LoadFont(const std::string &fontName, const std::string &filePath, float size);

		/**----------------------------------------------------------------------------
		 * \brief  RebuildFonts フォント情報をImGuiに反映
		 */
		void RebuildFonts();
		/// @brief フレーム開始前に基準寸法とフォントを再構築。GPU完了待ちを含む
		void ApplyDpi(float scale);

		/**----------------------------------------------------------------------------
		 * \brief  GetFont ロード済みフォントを取得
		 * \param  fontName フォント名
		 * \return ImFont ポインタ (見つからない場合はnullptr)
		 */
		ImFont *GetFont(const std::string &fontName) const;
		///--------------------------------------------------------------
		///							静的メンバ関数
	private:
		///--------------------------------------------------------------
		///							入出力関数
	public:
		///--------------------------------------------------------------
		///							メンバ変数
	private:
		//========================================
		// WinAppのポインタ
		WinApp *winApp_ = nullptr;
		// DirectXCoreのポインタ
		DirectXCore *dxCore_ = nullptr;

		//========================================
		// ImGuiフォント用Descriptor
		DescriptorHandle fontDescriptor_{};

		// 描画コール数などのカウンタ（例: 自身のエンジンやゲームループで管理）
		int drawCallCount = 0;
		int triangleCount = 0;
		float logicTime = 0.0f;		// ゲームロジック処理時間（ms）
		float renderingTime = 0.0f; // レンダリング処理時間（ms）

		//========================================
		// ロード済みフォントのマップ
		std::unordered_map<std::string, ImFont *> loadedFonts_;
		/// @brief DPI変更時にフォントを作り直すためのパスと基準サイズを保持する。
		struct FontSource { std::string path; float size; };
		std::unordered_map<std::string, FontSource> fontSources_;
		float dpiScale_ = 1;
		// フォントがリビルドされたか
		bool fontsDirty_ = false;
	};
}
