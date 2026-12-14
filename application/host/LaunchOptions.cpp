/*********************************************************************
 * \file LaunchOptions.cpp
 * \brief Unicode起動引数と制作ルートの入力境界
 *********************************************************************/
#include "LaunchOptions.h"
namespace MagEngine {
	///=============================================================================
	/// 制作元と配布先で、既定のシーンを解決する
	bool ResolveLaunchOptions(LaunchOptions &options, const std::filesystem::path &runtimeRoot, bool editorAvailable, std::string &error) {
		if (!runtimeRoot.is_absolute()) { error = "実行資産ルートには絶対パスが必要です"; return false; }
		if (options.editor && !editorAvailable) { error = "編集画面はDebug構成で起動してください"; return false; }
		auto candidate = options;
		if (candidate.scene.empty()) candidate.editor = editorAvailable;
		std::error_code fileError;
		if (candidate.projectRoot.empty()) {
			candidate.projectRoot = runtimeRoot;
			const auto generated = runtimeRoot.parent_path();
			if (candidate.editor && generated.filename() == "Generated") {
				// 成果物の資産コピーは次回ビルドで更新されるため、制作時は隣のソースを使う。
				const auto source = generated.parent_path() / "project";
				if (std::filesystem::is_regular_file(source / "MagEngine.sln", fileError)) { candidate.projectRoot = source; }
			}
		}
		if (candidate.scene.empty()) {
			const std::filesystem::path defaultScene = "resources/config/scenes/scene.json";
			if (std::filesystem::is_regular_file(candidate.projectRoot / defaultScene, fileError)) { candidate.scene = defaultScene; }
		}
		options = std::move(candidate); error.clear(); return true;
	}
	bool ParseLaunchOptions(std::span<const std::wstring> args, LaunchOptions &options, std::string &error) {
		LaunchOptions candidate;
		for (size_t i = 0; i < args.size(); ++i) {
			if (args[i] == L"--editor") { candidate.editor = true; }
			else if ((args[i] == L"--project" || args[i] == L"--scene") && i + 1 < args.size()) {
				const bool root = args[i] == L"--project"; ++i;
				if (root) { candidate.projectRoot = args[i]; } else { candidate.scene = args[i]; }
			} else { error = "起動引数は--editor --project <絶対パス> --scene <相対パス>を指定してください"; return false; }
		}
		if (!candidate.projectRoot.empty() && !candidate.projectRoot.is_absolute()) { error = "制作ルートは絶対パスで指定してください"; return false; }
		if (!candidate.scene.empty()) {
			const auto normalized = candidate.scene.lexically_normal();
			const bool outside = normalized.is_absolute() || normalized.has_root_name() || normalized.empty() || *normalized.begin() == "..";
			if (outside) {
				error = "シーンは制作ルート内の相対パスで指定してください";
				return false;
			}
			candidate.scene = normalized;
		}
		options = std::move(candidate); error.clear(); return true;
	}
}
