/*********************************************************************
 * \file EditorDocumentStore.h
 * \brief 制作ルートに限定した編集文書の安全な保存
 *********************************************************************/
#pragma once
#include "EditorDocument.h"
#include <filesystem>
#include <map>
namespace MagEngine {
	class EditorTypeRegistry;
	class EditorDocumentStore {
	public:
		/// @brief rootは制作プロジェクトの絶対パス。資産はroot/resources基準
		explicit EditorDocumentStore(std::filesystem::path root, const EditorTypeRegistry *registry = nullptr);
		/// @brief 制作ルート内のシーンを検証後に適用する。失敗時は文書を変更しない。
		/// @param requiresSaveAs 変換元を保護するため別名保存が必要な場合に true を返す。成功時のみ更新する。
		/// @param allowExternal ファイル選択で明示された外部のシーンを読取専用の変換元として許可する。
		bool Load(const std::filesystem::path &path, EditorDocument &document, std::string &error, bool *requiresSaveAs = nullptr, bool allowExternal = false);
		/// @brief 検証済み文書を一時ファイルから置換する。読込後の外部更新や旧形式の変換元は置換しない。
		/// @param replaceExisting 読み込んでいない既存ファイルの上書きが UI で明示承認された場合だけ true。
		bool Save(const std::filesystem::path &path, const EditorDocument &document, std::string &error, bool replaceExisting = false);
		/// @brief 制作ルート外の Blender ファイルも変換する。変換元は保存先にできない。
		bool ImportBlender(const std::filesystem::path &path, EditorDocument &document, std::string &error);
		bool ValidateAssets(const EditorDocument &document, std::string &error) const;
		/// @brief 削除直後のファイルを照合対象から外す。削除前に正規化したパスを渡す。
		void ForgetArchivedFile(const std::filesystem::path &canonicalPath) { knownFiles_.erase(canonicalPath); }
	private:
		std::filesystem::path root_;
		const EditorTypeRegistry *registry_ = nullptr; // 非所有。Storeより長寿命の登録情報
		struct KnownFile {
			std::string bytes; // 外部更新の確認に使う、最後に読込・保存した時点の内容。
			bool requiresSaveAs = false;
		};
		std::map<std::filesystem::path, KnownFile> knownFiles_;
	};
}
