/*********************************************************************
 * \file SceneSources.h
 * \brief シーン文書と対応する C++ ソースの作成・退避
 *********************************************************************/
#pragma once
#include <filesystem>
#include <string>

namespace MagEngine {
	/// @brief Windows のパス大小文字を区別せず制作ルートからの相対パスを求める。ルート外なら空。
	std::filesystem::path ProjectRelativeScenePath(const std::filesystem::path &projectRoot, const std::filesystem::path &scenePath);

	/// @brief シーン専用の C++ ソースがなければ作成する。既存ソースの編集内容は保持する。
	/// @note projectRoot と scenePath は絶対パス。正常終了時だけ sourcePath と created を更新する。
	bool EnsureSceneSource(const std::filesystem::path &projectRoot, const std::filesystem::path &scenePath,
		std::filesystem::path &sourcePath, bool &created, std::string &error);

	/// @brief シーン文書と対応するソースを制作ルート内の復元用フォルダーへ移動する。
	/// @note 階層を保持し、ソース移動に失敗した場合は先に移動した文書を戻す。
	bool ArchiveSceneFiles(const std::filesystem::path &projectRoot, const std::filesystem::path &scenePath,
		std::filesystem::path &archivePath, std::string &error);
}
