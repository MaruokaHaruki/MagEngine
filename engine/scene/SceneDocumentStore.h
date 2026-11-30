/*********************************************************************
 * \file SceneDocumentStore.h
 * \brief 制作ルートに限定したシーン文書の読み込み・検証・安全な保存
 *********************************************************************/
#pragma once
#include "engine/scene/SceneDocument.h"
#include <filesystem>
#include <map>
namespace MagEngine {
	class ObjectTypeRegistry;
	/// @brief 保存先と資産を検証し、読み込み・保存時点の内容を外部更新の照合に使う。
	class SceneDocumentStore {
	public:
		/// @brief rootは制作プロジェクトの絶対パス。資産はroot/resources基準
		/// @param postEffects 非所有。指定時は画面効果の ID と項目の範囲も検証する。Store より長く生存する
		explicit SceneDocumentStore(std::filesystem::path root, const ObjectTypeRegistry *registry = nullptr, const PostEffectRegistry *postEffects = nullptr);
		/// @brief 制作ルート内のシーンを検証後に適用する。失敗時は文書を変更しない。
		/// @param requiresSaveAs 変換元を保護するため別名保存が必要な場合に true を返す。成功時のみ更新する。
		/// @param allowExternal ファイル選択で明示された外部のシーンを読取専用の変換元として許可する。
		bool Load(const std::filesystem::path &path, SceneDocument &document, std::string &error, bool *requiresSaveAs = nullptr, bool allowExternal = false);
		/// @brief 検証済み文書を一時ファイルから置換する。照合で外部更新を検出した場合は置換を拒否する。
		/// @param replaceExisting 読み込んでいない既存ファイルの上書きが UI で明示承認された場合だけ true。
		/// @note 最終照合後に競合した場合は、置換前の内容を退避して false を返す。旧形式の変換元は保存先にできない。
		bool Save(const std::filesystem::path &path, const SceneDocument &document, std::string &error, bool replaceExisting = false);
		/// @brief 制作ルート外の Blender ファイルも変換する。変換元は保存先にできない。
		bool ImportBlender(const std::filesystem::path &path, SceneDocument &document, std::string &error);
		bool ValidateAssets(const SceneDocument &document, std::string &error) const;
		/// @brief 削除直後のファイルを照合対象から外す。削除前に正規化したパスを渡す。
		void ForgetArchivedFile(const std::filesystem::path &canonicalPath) { knownFiles_.erase(canonicalPath); }
	private:
		friend struct SceneDocumentStoreTests;

		/// @brief 上書き保存を実行する。テストでは最終照合と置換の間に外部更新を再現できる。
		bool SaveImpl(const std::filesystem::path &path, const SceneDocument &document, std::string &error,
			bool replaceExisting, void (*beforeReplace)(const std::filesystem::path &));

		std::filesystem::path root_;
		const ObjectTypeRegistry *registry_ = nullptr; // 非所有。Storeより長寿命の登録情報
		const PostEffectRegistry *postEffects_ = nullptr; // 非所有。Storeより長寿命の画面効果の登録簿
		/// @brief パスごとの照合元。変換元の場合は別名保存を要求する。
		struct KnownFile {
			std::string bytes; // 外部更新の確認に使う、最後に読込・保存した時点の内容。
			bool requiresSaveAs = false;
		};
		std::map<std::filesystem::path, KnownFile> knownFiles_;
	};

	/// @brief path が root の内側にあるか（シンボリックリンク等を解決した実体で比べる）。型別の資産検査で使う
	bool IsWithinDirectory(const std::filesystem::path &root, const std::filesystem::path &path);
}
