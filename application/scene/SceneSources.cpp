/*********************************************************************
 * \file SceneSources.cpp
 * \brief シーンの相対パスを専用ソースへ対応付ける
 *********************************************************************/
#include "SceneSources.h"
#define NOMINMAX
#include <Windows.h>
#include <cstdint>
#include <fstream>
#include <stdexcept>

namespace MagEngine {
	std::filesystem::path ProjectRelativeScenePath(const std::filesystem::path &projectRoot, const std::filesystem::path &scenePath) {
		if (!projectRoot.is_absolute() || !scenePath.is_absolute()) { return {}; }
		const auto root = projectRoot.lexically_normal().make_preferred();
		const auto scene = scenePath.lexically_normal().make_preferred();
		auto part = scene.begin();
		for (const auto &base : root) {
			if (base.empty()) { continue; }
			if (part == scene.end() || CompareStringOrdinal(base.c_str(), -1, part->c_str(), -1, TRUE) != CSTR_EQUAL) { return {}; }
			++part;
		}
		std::filesystem::path relative;
		for (; part != scene.end(); ++part) { relative /= *part; }
		return relative;
	}

	namespace {
		namespace fs = std::filesystem;

		/// @brief 同じシーンに対応する配置ファイルと専用C++ソース、そのクラス名をまとめる。
		struct ScenePaths {
			fs::path scene;
			fs::path source;
			std::string className;
		};

		///=============================================================================
		/// 生成先と復元先の境界
		/// NOTE: ジャンクションやシンボリックリンクを経由すると、制作ルート外のファイルを操作し得る。
		void RejectReparsePoints(const fs::path &root, const fs::path &relative) {
			if (relative.empty() || relative.has_root_path() || *relative.begin() == ".." || relative == ".") {
				throw std::runtime_error("シーン関連ファイルは制作ルート内に指定してください");
			}
			auto path = root;
			for (const auto &part : relative) {
				if (part.native().find(L':') != std::wstring::npos) {
					throw std::runtime_error("シーン関連ファイルに代替データストリームを指定できません");
				}
				path /= part;
				const DWORD attributes = GetFileAttributesW(path.c_str());
				if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
					throw std::runtime_error("シーン関連ファイルにはリンクを使用できません");
				}
			}
		}

		std::wstring Lowercase(const std::wstring &value) {
			const int size = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, value.c_str(), -1, nullptr, 0, nullptr, nullptr, 0);
			std::wstring result(static_cast<size_t>(size), L'\0');
			if (!size || !LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, value.c_str(), -1, result.data(), size, nullptr, nullptr, 0)) {
				throw std::runtime_error("シーンパスを正規化できません");
			}
			result.pop_back();
			return result;
		}

		ScenePaths ResolvePaths(const fs::path &root, const fs::path &scenePath) {
			if (!root.is_absolute() || !scenePath.is_absolute() || Lowercase(scenePath.extension().native()) != L".json") {
				throw std::runtime_error("制作ルートとシーン JSON の絶対パスが必要です");
			}
			auto relative = ProjectRelativeScenePath(root, scenePath);
			RejectReparsePoints(root, relative);
			if (!fs::is_regular_file(root / relative)) { throw std::runtime_error("シーン JSON が見つかりません"); }
			const auto key = fs::path(Lowercase(relative.native())).generic_u8string();
			// 同名ファイルでも階層が違えば別のクラスにする。ハッシュにはプロジェクト相対パスを使用する。
			uint64_t hash = 14695981039346656037ull;
			for (const char8_t byte : key) { hash = (hash ^ byte) * 1099511628211ull; }
			std::string className = "Scene_";
			for (const wchar_t ch : Lowercase(relative.stem().native())) {
				if (className.size() == 38) { break; }
				className += (ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9') ? static_cast<char>(ch) : '_';
			}
			className += '_';
			constexpr char hex[] = "0123456789abcdef";
			for (int shift = 60; shift >= 0; shift -= 4) { className += hex[(hash >> shift) & 0xf]; }
			const auto source = fs::path("application/scene/generated") / (className + ".cpp");
			RejectReparsePoints(root, source);
			return {relative, source, className};
		}

		///=============================================================================
		/// 専用ソース
		/// NOTE: Unicode をバイト列として埋め込み、文字コード設定や16進エスケープの曖昧さを避ける。
		std::string ScenePathLiteral(const fs::path &path) {
			constexpr char hex[] = "0123456789abcdef";
			std::string literal = "u8\"";
			bool previousEscape = false;
			for (const char8_t byte : fs::path(Lowercase(path.native())).generic_u8string()) {
				const bool hexDigit = (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'f');
				previousEscape = byte < ' ' || byte > '~' || byte == '"' || byte == '\\' || (previousEscape && hexDigit);
				if (previousEscape) {
					literal += "\\x";
					literal += hex[byte >> 4];
					literal += hex[byte & 0xf];
				} else {
					literal += static_cast<char>(byte);
				}
			}
			literal += '"';
			return literal;
		}

		std::string SourceMarker(const ScenePaths &paths) {
			return "// MagEngine Scene: " + ScenePathLiteral(paths.scene);
		}

		std::string SourceContents(const ScenePaths &paths) {
			return SourceMarker(paths) + R"(
/*********************************************************************
 * \file )" + paths.className + R"(.cpp
 * \brief この配置に対応するゲーム処理
 * \note 自動生成と対応付けに使うため、先頭の MagEngine Scene 行は保持してください。
 *********************************************************************/
#include "application/scene/GameScene.h"

namespace {
	///=============================================================================
	/// シーン開始とフレーム更新
	class )" + paths.className + R"( final : public MagEngine::Scene {
	public:
		/// @brief 再生開始時に１度だけ呼ばれる。初期配置を World から取得できる。
		bool OnEnter(MagEngine::World &world, std::string &error) override {
			(void)world;
			error.clear();
			return true;
		}

		/// @brief コンポーネントと物理更新の前に呼ばれる。dt は秒。
		void OnUpdate(MagEngine::World &world, float dt) override {
			(void)world;
			(void)dt;
		}
	};

	std::unique_ptr<MagEngine::Scene> CreateScene() {
		return std::make_unique<)" + paths.className + R"(>();
	}

	// 配置の相対パスを登録し、ビルド後の Play と通常起動で同じクラスを使う。
	[[maybe_unused]] const bool registered = MagEngine::RegisterScene(std::filesystem::path()" +
				ScenePathLiteral(paths.scene) + R"(), &CreateScene);
}
)";
		}

		void RequireMatchingSource(const fs::path &path, const ScenePaths &paths) {
			std::ifstream source(path);
			std::string marker;
			std::getline(source, marker);
			// Visual Studio が UTF-8 BOM を付けた場合も同じソースとして扱う。
			if (marker.starts_with("\xef\xbb\xbf")) { marker.erase(0, 3); }
			if (marker != SourceMarker(paths)) {
				throw std::runtime_error("対応する C++ ソースを特定できません。ファイル先頭の MagEngine Scene 行を確認してください");
			}
		}
	}

	///=============================================================================
	/// 専用ソースを初回だけ作成する
	bool EnsureSceneSource(const fs::path &projectRoot, const fs::path &scenePath,
		fs::path &sourcePath, bool &created, std::string &error) {
		try {
			const auto paths = ResolvePaths(projectRoot, scenePath);
			auto destination = projectRoot / paths.source;
			if (fs::exists(destination)) {
				RequireMatchingSource(destination, paths);
				sourcePath = std::move(destination);
				created = false;
				error.clear();
				return true;
			}
			fs::create_directories(destination.parent_path());
			RejectReparsePoints(projectRoot, paths.source);
			const auto contents = SourceContents(paths);
			// CREATE_NEW により、並行して作成されたソースや既存の編集を上書きしない。
			const HANDLE file = CreateFileW(destination.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE) {
				if (GetLastError() != ERROR_FILE_EXISTS) { throw std::runtime_error("シーンの C++ ソースを作成できません"); }
				RequireMatchingSource(destination, paths);
				created = false;
			} else {
				DWORD written = 0;
				const bool complete = WriteFile(file, contents.data(), static_cast<DWORD>(contents.size()), &written, nullptr) &&
					written == contents.size() && FlushFileBuffers(file);
				const bool closed = CloseHandle(file) != 0;
				if (!complete || !closed) {
					DeleteFileW(destination.c_str());
					throw std::runtime_error("シーンの C++ ソースを書き込めません");
				}
				created = true;
			}
			sourcePath = std::move(destination);
			error.clear();
			return true;
		} catch (const std::exception &failure) {
			error = failure.what();
			return false;
		}
	}

	///=============================================================================
	/// シーンと C++ ソースを、復元できる形で制作対象から外す
	bool ArchiveSceneFiles(const fs::path &projectRoot, const fs::path &scenePath,
		fs::path &archivePath, std::string &error) {
		try {
			const auto paths = ResolvePaths(projectRoot, scenePath);
			const auto source = projectRoot / paths.source;
			const bool hasSource = fs::exists(source);
			if (hasSource) { RequireMatchingSource(source, paths); }

			const fs::path archiveRoot = ".magengine/DeletedScenes";
			RejectReparsePoints(projectRoot, archiveRoot);
			fs::create_directories(projectRoot / archiveRoot);
			const auto stamp = std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64());
			fs::path archive;
			for (int suffix = 0; suffix < 100; ++suffix) {
				const auto candidate = projectRoot / archiveRoot / (stamp + L"_" + std::to_wstring(suffix));
				if (CreateDirectoryW(candidate.c_str(), nullptr)) { archive = candidate; break; }
				if (GetLastError() != ERROR_ALREADY_EXISTS) { break; }
			}
			if (archive.empty()) { throw std::runtime_error("シーンの復元用フォルダーを作成できません"); }

			// 相対階層を残すため、同名のシーンを別フォルダーから削除しても元の場所を識別できる。
			const auto archivedScene = archive / paths.scene;
			const auto archivedSource = archive / paths.source;
			fs::create_directories(archivedScene.parent_path());
			if (hasSource) { fs::create_directories(archivedSource.parent_path()); }
			const auto originalScene = projectRoot / paths.scene;
			// 退避・復元とも、並行処理で同じ場所に作成されたファイルは置換しない。
			if (!MoveFileExW(originalScene.c_str(), archivedScene.c_str(), 0)) {
				throw std::runtime_error("シーン文書を退避できません");
			}
			if (hasSource && !MoveFileExW(source.c_str(), archivedSource.c_str(), 0)) {
				if (!MoveFileExW(archivedScene.c_str(), originalScene.c_str(), 0)) {
						const auto location = archivedScene.u8string();
						throw std::runtime_error("シーンを元に戻せません。退避した文書: " + std::string(location.begin(), location.end()));
				}
				throw std::runtime_error("C++ ソースを退避できません。シーン文書は元の場所に戻しました");
			}
			archivePath = std::move(archive);
			error.clear();
			return true;
		} catch (const std::exception &failure) {
			error = failure.what();
			return false;
		}
	}
}
