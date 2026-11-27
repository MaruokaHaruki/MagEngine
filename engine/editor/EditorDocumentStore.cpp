/*********************************************************************
 * \file EditorDocumentStore.cpp
 * \brief 検証後の読込と元ファイルを維持する置換保存
 *********************************************************************/
#include "EditorDocumentStore.h"
#include "EditorTypeRegistry.h"
#define NOMINMAX
#include <Windows.h>
#include <fstream>
#include <numbers>
#include <stdexcept>

namespace MagEngine {
	namespace {
		using Json = nlohmann::json;
		Json Vector(const MagMath::Vector3 &v) { return Json::array({v.x, v.y, v.z}); }
		MagMath::Vector3 Vector(const Json &v) {
			if (!v.is_array() || v.size() != 3) { throw std::runtime_error("Vector3は3要素が必要です"); }
			return {v.at(0).get<float>(), v.at(1).get<float>(), v.at(2).get<float>()};
		}
		Json Transform(const MagMath::Transform &v) { return {{"position", Vector(v.translate)}, {"rotation", Vector(v.rotate)}, {"scale", Vector(v.scale)}}; }
		MagMath::Transform Transform(const Json &v) { return {Vector(v.at("scale")), Vector(v.at("rotation")), Vector(v.at("position"))}; }

		/// @brief 文書形式の版。3 で画面効果を追加した。旧ビルドが画面効果を黙って捨てないよう版を上げている
		constexpr int kDocumentVersion = 3;

		Json EncodePostEffects(const std::vector<PostEffectEntry> &entries) {
			Json array = Json::array();
			for (const auto &entry : entries) {
				Json params = Json::object();
				for (const auto &[name, value] : entry.params) {
					params[name] = Json::array({value[0], value[1], value[2], value[3]});
				}
				array.push_back({{"id", entry.id}, {"enabled", entry.enabled}, {"params", std::move(params)}});
			}
			return array;
		}

		std::vector<PostEffectEntry> DecodePostEffects(const Json &json) {
			if (!json.is_array()) { throw std::runtime_error("シーンの postEffects には配列が必要です"); }
			std::vector<PostEffectEntry> entries;
			for (const auto &item : json) {
				PostEffectEntry entry;
				entry.id = item.at("id").get<std::string>();
				entry.enabled = item.at("enabled").get<bool>();
				const auto &params = item.at("params");
				if (!params.is_object()) { throw std::runtime_error(entry.id + ": 画面効果の params には連想配列が必要です"); }
				for (const auto &[name, value] : params.items()) {
					if (!value.is_array() || value.size() != 4) { throw std::runtime_error(entry.id + ": 画面効果の値は 4 要素が必要です (" + name + ")"); }
					entry.params[name] = {value[0].get<float>(), value[1].get<float>(), value[2].get<float>(), value[3].get<float>()};
				}
				entries.push_back(std::move(entry));
			}
			return entries;
		}

		std::string Read(const std::filesystem::path &path) {
			std::ifstream stream(path, std::ios::binary);
			if (!stream) {
				const auto utf8Path = path.u8string();
				throw std::runtime_error("ファイルを開けません: " + std::string(utf8Path.begin(), utf8Path.end()));
			}
			std::string bytes((std::istreambuf_iterator<char>(stream)), {});
			if (stream.bad()) { throw std::runtime_error("ファイル読込失敗"); }
			return bytes;
		}
		bool Within(const std::filesystem::path &root, const std::filesystem::path &path) {
			auto rel = std::filesystem::weakly_canonical(path).lexically_relative(std::filesystem::weakly_canonical(root));
			return !rel.empty() && !rel.is_absolute() && *rel.begin() != "..";
		}

		///=============================================================================
		/// 旧レベルの変換
		MagMath::Vector3 LegacyPosition(MagMath::Vector3 value) {
			value.z = -value.z;
			return value;
		}
		MagMath::Vector3 LegacyVector(const Json &object, const char *key, MagMath::Vector3 fallback = {}) {
			if (!object.is_object()) { throw std::runtime_error("旧レベルの設定にはオブジェクトが必要です"); }
			const auto value = object.find(key);
			return value == object.end() ? fallback : Vector(*value);
		}
		std::string LegacyModelPath(std::string name) {
			if (name.empty()) { return {}; }
			auto path = std::filesystem::path(std::u8string(name.begin(), name.end()));
			if (path.has_root_path()) { throw std::runtime_error("モデルの指定には相対パスが必要です"); }
			auto first = path.begin();
			if (*first == "resources" && ++first != path.end() && *first == "model") {
				path = path.lexically_relative("resources");
			} else if (*path.begin() != "model") {
				path = std::filesystem::path("model") / path;
			}
			const auto utf8 = path.generic_u8string();
			return {utf8.begin(), utf8.end()};
		}
		void AppendLegacyObject(const Json &item, const MagMath::Transform &parent, EditorDocument &document) {
			EditorObjectRecord object;
			object.name = item.value("name", "Object");
			const auto type = item.at("type").get<std::string>();
			if (type != "MESH" && type != "EMPTY") { throw std::runtime_error(object.name + ": 未対応の旧オブジェクト種別 " + type); }
			object.modelPath = LegacyModelPath(item.value("file_name", ""));
			if (item.contains("transform")) {
				const auto &t = item.at("transform");
				// 旧形式の度数を、描画と保存が使うラジアンへ一度だけ変換する。
				const auto rotation = LegacyVector(t, "rotation") * (std::numbers::pi_v<float> / 180.0f);
				object.transform = {LegacyVector(t, "scale", {1, 1, 1}), {rotation.x, -rotation.y, -rotation.z},
					LegacyPosition(LegacyVector(t, "translation"))};
			}
			// 旧形式の合成則で親の影響を焼き込み、平坦な配置文書へ変換する。
			auto &pose = object.transform;
			pose.translate = parent.translate + MagMath::Vector3{
				pose.translate.x * parent.scale.x, pose.translate.y * parent.scale.y, pose.translate.z * parent.scale.z};
			pose.rotate = parent.rotate + pose.rotate;
			pose.scale = {pose.scale.x * parent.scale.x, pose.scale.y * parent.scale.y, pose.scale.z * parent.scale.z};
			if (item.contains("collider")) {
				const auto &box = item.at("collider");
				const auto colliderType = box.value("type", "BOX");
				if (colliderType != "BOX") { throw std::runtime_error(object.name + ": 未対応の旧コライダー種別 " + colliderType); }
				object.physics.collider = ColliderMode::Solid;
				object.physics.center = LegacyPosition(LegacyVector(box, "center"));
				object.physics.size = LegacyVector(box, "size", {1, 1, 1});
			}
			const auto combined = pose;
			if (!AddObject(document, std::move(object))) { throw std::runtime_error("ID上限です"); }
			if (item.contains("children")) {
				const auto &children = item.at("children");
				if (!children.is_array()) { throw std::runtime_error("旧レベルの children には配列が必要です"); }
				for (const auto &child : children) { AppendLegacyObject(child, combined, document); }
			}
		}
		EditorDocument DecodeLegacyScene(const Json &json) {
			if (!json.is_object() || json.contains("version") || json.contains("nextId") || json.contains("camera") ||
				!json.contains("objects") || !json.at("objects").is_array()) {
				throw std::runtime_error("旧レベルの JSON 形式ではありません");
			}
			EditorDocument document;
			const MagMath::Transform identity{{1, 1, 1}, {}, {}};
			for (const auto &item : json.at("objects")) { AppendLegacyObject(item, identity, document); }
			return document;
		}
	}
	///=============================================================================
	/// 保存境界
	EditorDocumentStore::EditorDocumentStore(std::filesystem::path root, const EditorTypeRegistry *registry, const PostEffectRegistry *postEffects)
		: root_(std::move(root)), registry_(registry), postEffects_(postEffects) {
		if (!root_.is_absolute()) { throw std::invalid_argument("制作ルートは絶対パスで指定してください"); }
	}
	bool EditorDocumentStore::ValidateAssets(const EditorDocument &document, std::string &error) const {
		if (!ValidateDocument(document, error)) { return false; }
		if (postEffects_ && !postEffects_->Validate(document.postEffects, error)) { return false; }
		for (const auto &object : document.objects) {
			const auto *type = registry_ ? registry_->Find(object.typeId) : nullptr;
			if ((registry_ && !type) || (!registry_ && object.typeId != "object3d")) { error = object.name + ": 未対応の型です"; return false; }
			if (type && type->validate && !type->validate(object, error)) { return false; }
			if (object.typeId == "sprite") {
				if (const auto it = object.settings.find("texture"); it != object.settings.end()) {
					if (!it->is_string()) { error = object.name + ": 画像パスが不正です"; return false; }
					const auto utf8 = it->get<std::string>();
					if (!utf8.empty()) {
						const auto relative = std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
						const auto root = root_ / "resources/texture";
						const auto asset = root / relative;
						if (relative.is_absolute() || !Within(root, asset) || !std::filesystem::is_regular_file(asset)) {
							error = object.name + ": 画像が存在しないかテクスチャフォルダー外です"; return false;
						}
					}
				}
			}
			if (object.typeId != "object3d" || object.modelPath.empty()) { continue; } // EMPTYはモデルを持たない
			const auto relative = std::filesystem::path(std::u8string(object.modelPath.begin(), object.modelPath.end()));
			const auto asset = root_ / "resources" / relative;
			if (relative.has_root_path() || *relative.begin() != "model" || !Within(root_ / "resources", asset) ||
				!Within(root_ / "resources/model", asset) ||
				!std::filesystem::is_regular_file(asset)) {
				error = object.name + ": モデルが存在しないかモデルフォルダー外です: " + object.modelPath;
				return false;
			}
		}
		return true;
	}
	bool EditorDocumentStore::Load(const std::filesystem::path &path, EditorDocument &document, std::string &error, bool *requiresSaveAs, bool allowExternal) {
		try {
			const bool external = !Within(root_, path);
			if (external && !allowExternal) { throw std::runtime_error("読込先は制作ルート内に指定してください"); }
			const auto bytes = Read(path); const auto json = Json::parse(bytes);
			const bool legacy = !json.contains("version");
			EditorDocument candidate;
			if (legacy) {
				candidate = DecodeLegacyScene(json);
			} else {
				const auto &version = json.at("version");
				if (!version.is_number_integer() || version < 1 || version > kDocumentVersion) { throw std::runtime_error("未対応の文書バージョンです"); }
				candidate.nextId = json.at("nextId").get<EditorObjectId>();
				candidate.camera = Transform(json.at("camera"));
				if (version >= 3) { candidate.postEffects = DecodePostEffects(json.at("postEffects")); }
				const auto &objects = json.at("objects");
				if (!objects.is_array()) { throw std::runtime_error("シーンの objects には配列が必要です"); }
				for (const auto &item : objects) {
					EditorObjectRecord object;
					object.id = item.at("id").get<EditorObjectId>(); object.name = item.at("name").get<std::string>();
					object.typeId = item.at("type").get<std::string>(); object.modelPath = item.at("model").get<std::string>();
					object.visible = item.at("visible").get<bool>(); object.transform = Transform(item.at("transform")); object.settings = item.at("settings");
					if (item.contains("tags")) { object.tags = item.at("tags").get<std::vector<std::string>>(); }
					if (item.contains("physics")) { object.physics = DecodeObjectPhysics(item.at("physics")); }
					if (version == 1 && object.typeId == "object3d" && !object.modelPath.empty()) {
						object.modelPath = LegacyModelPath(std::move(object.modelPath));
						// 既定値の移行でも、明示された物理設定は保持する。
						if (!item.contains("physics")) { object.physics.collider = ColliderMode::Automatic; }
					}
					candidate.objects.push_back(std::move(object));
				}
			}
			if (!ValidateAssets(candidate, error)) { return false; }
			const bool readOnlySource = legacy || external;
			knownFiles_[std::filesystem::weakly_canonical(path)] = {bytes, readOnlySource};
			document = std::move(candidate);
			if (requiresSaveAs) { *requiresSaveAs = readOnlySource; }
			error.clear();
			return true;
		} catch (const std::exception &e) { error = e.what(); return false; }
	}
	bool EditorDocumentStore::Save(const std::filesystem::path &path, const EditorDocument &document, std::string &error, bool replaceExisting) {
		return SaveImpl(path, document, error, replaceExisting, nullptr);
	}

	///=============================================================================
	/// 最終照合と置換前の内容の退避
	bool EditorDocumentStore::SaveImpl(const std::filesystem::path &path, const EditorDocument &document,
		std::string &error, bool replaceExisting, void (*beforeReplace)(const std::filesystem::path &)) {
		std::filesystem::path temporary;
		try {
			if (!Within(root_, path)) { throw std::runtime_error("保存先は制作ルート内に指定してください"); }
			if (CompareStringOrdinal(path.extension().c_str(), -1, L".json", -1, TRUE) != CSTR_EQUAL) {
				throw std::runtime_error("保存先は.jsonファイルを指定してください");
			}
			if (!ValidateAssets(document, error)) { return false; }
			const auto key = std::filesystem::weakly_canonical(path);
			const auto known = knownFiles_.find(key);
			if (known != knownFiles_.end() && known->second.requiresSaveAs) {
				throw std::runtime_error("旧レベルの変換元を保護するため、別名で保存してください");
			}
			const bool exists = std::filesystem::exists(path);
			std::string expected;
			if (exists) {
				if (known == knownFiles_.end() && !replaceExisting) {
					throw std::runtime_error("同名シーンが既にあります。読込または別名保存を選んでください");
				}
				expected = Read(path);
				if (known != knownFiles_.end() && expected != known->second.bytes) {
					throw std::runtime_error("保存先が外部で変更されています。再読込または別名保存してください");
				}
			} else if (known != knownFiles_.end()) {
				throw std::runtime_error("保存先が外部で削除されています。別名保存してください");
			}
			Json json{{"version", kDocumentVersion}, {"nextId", document.nextId}, {"camera", Transform(document.camera)}, {"postEffects", EncodePostEffects(document.postEffects)}, {"objects", Json::array()}};
			for (const auto &o : document.objects) { json["objects"].push_back({{"id", o.id}, {"name", o.name}, {"type", o.typeId}, {"model", o.modelPath}, {"visible", o.visible}, {"transform", Transform(o.transform)}, {"settings", o.settings}, {"tags", o.tags}, {"physics", EncodeObjectPhysics(o.physics)}}); }
			const auto bytes = json.dump(2);
			std::filesystem::create_directories(path.parent_path());
			// 同名の既存一時ファイルを上書きしない。CREATE_NEWで排他的に作る。
			temporary = path; temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
			HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE) { temporary.clear(); throw std::runtime_error("保存用一時ファイルを作成できません"); }
			DWORD written = 0;
			const bool complete = bytes.size() <= MAXDWORD && WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size() && FlushFileBuffers(file);
			const bool closed = CloseHandle(file) != 0;
			if (!complete || !closed) { throw std::runtime_error("文書の書込に失敗しました"); }
			if (exists) {
				auto backupDirectory = temporary;
				backupDirectory += L"." + std::to_wstring(GetTickCount64()) + L".recovery";
				if (!std::filesystem::create_directory(backupDirectory)) {
					throw std::runtime_error("保存前の退避先を確保できません");
				}
				const auto backup = backupDirectory / L"external.json";
				const auto backupUtf8 = backup.u8string();
				const std::string backupName(backupUtf8.begin(), backupUtf8.end());
				try {
					if (Read(path) != expected) { throw std::runtime_error("保存中に外部更新されました"); }
					if (beforeReplace) { beforeReplace(path); }
					// 実際に置換した内容を保持し、照合との間に入った外部更新を回収できるようにする。
					if (!ReplaceFileW(path.c_str(), temporary.c_str(), backup.c_str(), 0, nullptr, nullptr)) {
						throw std::runtime_error("保存先の置換に失敗しました: Windows error " + std::to_string(GetLastError()));
					}
					if (Read(backup) != expected) { throw std::runtime_error("保存中に外部更新されました"); }
				} catch (const std::exception &failure) {
					std::error_code cleanup;
					// 空の退避先だけを削除する。外部版を戻す際の再競合を避け、復旧は利用者に委ねる。
					if (std::filesystem::remove(backupDirectory, cleanup)) { throw; }
					throw std::runtime_error(std::string(failure.what()) + "。編集内容を別名保存し、退避版を確認してください: " + backupName);
				}
				std::error_code cleanup;
				std::filesystem::remove(backup, cleanup);
				std::filesystem::remove(backupDirectory, cleanup);
			} else if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) {
				throw std::runtime_error("保存先の作成に失敗しました: Windows error " + std::to_string(GetLastError()));
			}
			knownFiles_[key] = {bytes, false}; error.clear(); return true;
		} catch (const std::exception &e) {
			if (!temporary.empty()) { std::error_code ignored; std::filesystem::remove(temporary, ignored); }
			error = e.what(); return false;
		}
	}
	bool EditorDocumentStore::ImportBlender(const std::filesystem::path &path, EditorDocument &document, std::string &error) {
		try {
			const auto bytes = Read(path);
			auto candidate = DecodeLegacyScene(Json::parse(bytes));
			if (!ValidateAssets(candidate, error)) { return false; }
			knownFiles_[std::filesystem::weakly_canonical(path)] = {bytes, true};
			document = std::move(candidate); error.clear(); return true;
		} catch (const std::exception &e) { error = e.what(); return false; }
	}
}
