/*********************************************************************
 * \file EditorLaunchOptions.h
 * \brief 通常起動と編集用起動の引数解析
 *********************************************************************/
#pragma once
#include <filesystem>
#include <span>
#include <string>
namespace MagEngine {
	/// @brief 通常起動と編集用起動で使用するルートとシーンを保持する。既定値は解決処理で補う。
	struct EditorLaunchOptions {
		bool editor = false;
		std::filesystem::path projectRoot;
		std::filesystem::path scene;
	};
	/// @brief 不正な引数や制作ルート外のシーンを拒否し、出力を保持する
	bool ParseEditorLaunchOptions(std::span<const std::wstring> args, EditorLaunchOptions &options, std::string &error);
	/// @brief 制作ルートと既定シーンを解決する。runtimeRoot は実行資産の絶対パス。
	/// @note 明示シーンは編集指定がない限り実行モードになる。失敗時は options を変更しない。
	bool ResolveEngineLaunchOptions(EditorLaunchOptions &options, const std::filesystem::path &runtimeRoot, bool editorAvailable, std::string &error);
}
