/*********************************************************************
 * \file EditorPanels.h
 * \brief 選択・設定・資産・保存・再生をつなぐ制作パネル
 *********************************************************************/
#pragma once
#include "PlaySession.h"
#include "engine/scene/ObjectTypeRegistry.h"
#include "EditorViewportMath.h"
#include <functional>
#include <filesystem>
struct ImDrawList;
namespace MagEngine {
	class EditorUiSystem;
	/// @brief 制作画面からホストへ操作を依頼するためのコールバック群。
	struct EditorPanelActions {
		std::function<void()> save, load, importBlender, play, stop;
		/// @brief 別の保存先を選ぶ。ファイル選択はフレーム境界で行う。
		std::function<void()> saveAs;
		/// @brief 保存確認を経て空の編集文書を開く。
		std::function<void()> newScene;
		/// @brief 開いているシーンと専用 C++ ソースを退避する。
		std::function<void()> deleteScene;
		/// @brief 専用ソースを Windows の関連付けで開く。
		std::function<void()> openSceneSource;
		std::function<uint64_t()> sceneTexture;
		std::function<ObjectBounds(const SceneObjectRecord &)> bounds;
		std::function<void(SceneObjectId, MagMath::Vector3)> moveDuringPlay;
		/// @brief 再生中の回転をワールドへ要求する。角度はラジアン。
		std::function<void(SceneObjectId, MagMath::Vector3)> rotateDuringPlay;
		/// @brief 再生ビューがカメラマネージャーの選択に従うかを切り替える。
		std::function<void(bool)> useGameCamera;
	};
	///=============================================================================
	/// 制作画面。参照先とコールバックの所有者はGame側Hostで、解除まで存続する
	class EditorPanels {
	public:
		/// @param postEffects 非所有。画面効果パネルの候補と項目。nullptr ならパネルは何も表示しない
		EditorPanels(SceneDocument &document, SceneDocument &saved, EditorHistory &history, PlaySession &session, ObjectTypeRegistry &registry, std::filesystem::path root,
			const PostEffectRegistry *postEffects = nullptr);
		void Register(EditorUiSystem &system);
		void Unregister(EditorUiSystem &system);
		EditorPanelActions actions;
		std::string error;
		std::string sceneName; // 制作ルートからの表示用パス。未保存なら空。
		std::string sceneSourceName; // 制作ルートからの C++ ソースの表示用パス。
		bool canDeleteScene = false;
		std::string sceneNotice;
		SceneObjectId selected = 0;
		bool viewportFocused = false;
		bool useGameCamera = false;
		/// @brief 描画に使用したカメラとSpriteの論理サイズで、判定と操作の目印を重ねる。
		void DrawRenderedOverlay(const SceneDocument &document, const MagMath::Matrix4x4 &viewProjection,
			const MagMath::Matrix4x4 &cameraWorld, MagMath::Vector2 spriteCanvasSize);
		/// @brief 前フレームのフォーカスに加え、現在の入力位置が画像内か確認する
		bool ContainsViewportPoint(MagMath::Vector2 point) const {
			const bool insideX = point.x >= imageRect_.x && point.x < imageRect_.x + imageRect_.width;
			const bool insideY = point.y >= imageRect_.y && point.y < imageRect_.y + imageRect_.height;
			return viewportFocused && insideX && insideY;
		}
		/// @brief 編集確定前の候補も含む現在の文書
		SceneDocument &ActiveDocument();
		/// @brief 終了やモード切替より先に、現在の入力操作を確定する
		void FinishEditing() {
			FlushEdit();
			FinishPostEffectEdit();
		}
	private:
		void DrawToolbar();
		void DrawFileMenu();
		void DrawHierarchy();
		void DrawInspector();
		void DrawAssets();
		void DrawViewportOverlay(const ViewportRect &rect);
		void DrawPlayChanges();
		void DrawPostEffects();
		/// @brief ドラッグ中の画面効果の値を 1 操作として履歴へ確定する。編集中でなければ何もしない
		void FinishPostEffectEdit();
		/// @brief 型固有の設定の変更を文書へ直接反映する。最初の変更で変更前の配置を記録する
		void ApplySettingsPreview(SceneObjectRecord edited);
		/// @brief 型固有の設定の編集を 1 操作として履歴へ確定する。cancel なら変更前へ戻すだけ。編集中でなければ何もしない
		void FinishSettingsEdit(bool cancel = false);
		void Commit(SceneDocument candidate);
		void TrackEdit(bool changed, const SceneDocument &before, std::string_view property);
		/// @brief 変更をプレビューし、再生時は物理制約を適用する。履歴は操作確定時に記録する。
		void PreviewTransform(SceneObjectRecord &object, std::string_view property, MagMath::Vector3 value);
		void FlushEdit(bool cancel = false);
		SceneDocument &document_, &saved_;
		EditorHistory &history_;
		PlaySession &session_;
		ObjectTypeRegistry &registry_;
		std::filesystem::path root_;
		std::vector<std::string> assets_;
		std::string search_;
		std::string modelSearch_; // 資産パネルのモデル検索欄。パネルの寿命と同じ
		SceneObjectId tagInputObject_ = 0;
		char tagInput_[128]{};
		SceneDocument editStart_;
		EditorPropertyKey editKey_;
		nlohmann::json editValue_;
		bool editing_ = false;
		int mode_ = 0;
		int axis_ = -1;
		float dragStart_ = 0;
		MagMath::Vector3 dragValue_{};
		std::vector<EditorPropertyKey> selectedChanges_;
		ViewportRect imageRect_;
		ImDrawList *overlayDrawList_ = nullptr;
		const SceneDocument *renderedDocument_ = nullptr; // Hostが所有する適用済み文書。パネル解除まで参照する。
		MagMath::Matrix4x4 renderedViewProjection_{};
		MagMath::Matrix4x4 renderedCameraWorld_{};
		MagMath::Vector2 renderedSpriteCanvasSize_{};
		EditorUiSystem *system_ = nullptr; // 非所有。Unregisterで参照とコールバックを解除する
		const PostEffectRegistry *postEffects_ = nullptr; // 非所有。Host が渡す Framework 所有の登録簿
		std::vector<PostEffectEntry> postEffectEditStart_; // ドラッグ開始時の値。postEffectEditing_ の間だけ有効
		bool postEffectEditing_ = false;
		SceneObjectRecord settingsEditStart_; // 型固有の設定の編集開始時の配置。settingsEditing_ の間だけ有効
		bool settingsEditing_ = false;
	};
}
