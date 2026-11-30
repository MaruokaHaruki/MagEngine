/*********************************************************************
 * \file World.h
 * \brief 再生中のオブジェクトとC++コンポーネントの管理
 *********************************************************************/
#pragma once
#include <span>

#include "engine/scene/SceneDocument.h"
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace MagEngine {
    struct EngineContext;
    ///=============================================================================
    /// 実行時の参照と振る舞い
    struct ObjectHandle {
        SceneObjectId id = 0;
        uint64_t world = 0; // 再生し直して同じ配置IDが使われても区別する。
        explicit operator bool() const { return id != 0 && world != 0; }
    };

    /// @brief 接触した相手と接触時刻。時刻は照会した移動区間に対する割合。
    struct ObjectContact {
        ObjectHandle other;
        ColliderMode mode;
        float fraction; // 移動 API が定義する経路上の接触位置 [0, 1]。
    };

    /// @brief 移動の確定量と、経路中に見つかった接触を呼び出し側へ返す。
    struct ObjectMoveResult {
        MagMath::Vector3 applied{};
        std::vector<ObjectContact> contacts;
    };

    /// @brief 判定に使うワールド軸平行箱。sizeは全幅。
    struct CollisionBox {
        MagMath::Vector3 center;
        MagMath::Vector3 size;
        ColliderMode mode;
    };

    class World;

    /// @brief 実行中の配置オブジェクトに振る舞いを付ける。インスタンスは World が所有する。
    class Component {
    public:
        virtual ~Component() = default;
        /// @brief 所有オブジェクトが生存している間に呼ぶ。dtは秒。
        virtual void OnUpdate(World &, ObjectHandle, float) {}
    };

    /// @brief 実行文書を借用し、コンポーネントと生成・破棄の予約を再生セッション内で管理する。
    class World {
    public:
        /// @brief モデルのローカル中心と全幅を返す境界の取得関数。
        using ModelBox = std::function<std::pair<MagMath::Vector3, MagMath::Vector3>(const SceneObjectRecord &)>;
        /// @brief 判定と可視化で共有するワールド軸平行箱を返す。判定なしでは空を返す。
        static std::optional<CollisionBox> GetCollisionBox(const SceneObjectRecord &record, const ModelBox &modelBox,
            const SceneDocument *document = nullptr);
        /// @brief 静止箱とトリガーの移動判定で共有するワールド単位の許容幅。
        static constexpr float kContactTolerance = 1e-5f;
        /// @brief わずかな丸め誤差を許容して、静止箱の面や辺の接触を判定する。
        static bool Touching(const CollisionBox &first, const CollisionBox &second);
        /// @brief 実行文書を借りて生成する。文書より先に World を破棄する。
        /// @param modelBox 自動判定のモデル境界。未指定時は配置の物理設定にある箱を使う。
        explicit World(SceneDocument &document, ModelBox modelBox = {});
        World(const World &) = delete;
        World &operator=(const World &) = delete;

        ObjectHandle Find(SceneObjectId id) const;
        /// @brief 必須の配置IDを解決する。対象が存在しない場合はID付きの例外を送出する。
        ObjectHandle RequireObject(SceneObjectId id) const;
        bool IsAlive(ObjectHandle handle) const;
        bool HasTag(ObjectHandle handle, std::string_view tag) const;
        /// @brief 現時点で生存する対象を返す。生成・削除の予約は反映後に検索へ現れる。
        std::vector<ObjectHandle> FindByTag(std::string_view tag) const;
        /// @brief ワールド軸の固定を適用し、移動経路の最初の固体接触まで進む。
        /// @details fraction は要求した移動量に対する割合。触れた状態からのトリガー接触は 0。
        ObjectMoveResult MoveAndCollide(ObjectHandle handle, MagMath::Vector3 displacement);
        /// @brief 1 tick 内に要求する移動。物体ごとに1件を渡す。
        struct Motion {
            ObjectHandle object;
            MagMath::Vector3 displacement; ///< ワールド座標での予定変位。
        };
        /// @brief 相対移動中の接触。first と second は配置 ID の昇順。
        struct MotionHit {
            ObjectHandle first, second;
            ColliderMode mode;
            float fraction; ///< 共通の移動区間に対する接触時刻。0 は開始時、1 は終了時。
        };
        /// @brief 共通の開始姿勢と予定変位で接触を照会する。未指定の物体は静止し、姿勢は変更しない。
        /// @details 固体とトリガーを時刻、ID順で返す。停止や命中後の処理は呼出側で決める。
        std::vector<MotionHit> SweepMotions(std::span<const Motion> motions) const;
        /// @brief 停止中も含め、現在触れている相手を取得する。fractionは0。
        std::vector<ObjectContact> Contacts(ObjectHandle handle) const;
        /// @brief 固定した成分を保持して回転を設定する。指定値はラジアン。
        bool SetRotation(ObjectHandle handle, MagMath::Vector3 radians);
        /// @brief 最新の重力更新で生じた接触を値で返す。
        /// @details fraction は双方のステップ開始位置と確定位置を結ぶ相対移動に対する割合。
        std::vector<ObjectContact> GravityContacts(ObjectHandle handle) const;
        /// @brief 生成・破棄の反映まで有効。長期参照にはハンドルを使う。
        MagMath::Transform *TryGetTransform(ObjectHandle handle);
        /// @brief 実行文書の画面効果（上から順に掛ける）。変更は次の描画で反映し、停止すると編集文書の値に戻る。
        /// @warning 未登録の ID や範囲外の値を書くと次の反映で検証に失敗し、再生がエラーで止まる。
        std::vector<PostEffectEntry> &PostEffects() { return document_.postEffects; }
        /// @brief 入力・マイク・音声などエンジンのサービス。再生中は SceneHost が設定する。単体の World では nullptr
        const EngineContext *TryGetEngine() const { return engine_; }
        /// @param engine 非所有。Framework 所有で World より長く生きる
        void SetEngine(const EngineContext *engine) { engine_ = engine; }

        template<class T, class... Args>
        T *AddComponent(ObjectHandle owner, Args &&...args) {
            if (!IsAlive(owner)) { return nullptr; }
            auto component = std::make_unique<T>(std::forward<Args>(args)...);
            auto *result = component.get();
            components_[owner.id].push_back(std::move(component));
            return result;
        }

        template<class T>
        T *TryGetComponent(ObjectHandle owner) {
            if (!IsAlive(owner)) { return nullptr; }
            const auto found = components_.find(owner.id);
            if (found == components_.end()) { return nullptr; }
            for (auto &component : found->second) {
                if (auto *typed = dynamic_cast<T *>(component.get())) { return typed; }
            }
            return nullptr;
        }

        /// @brief 次の更新境界で複製する。設定関数には新しいハンドルを渡す。
        using SpawnSetup = std::function<void(World &, ObjectHandle)>;
        using SpawnValidator = std::function<bool(const SceneDocument &, std::string &)>;
        void SetSpawnValidator(SpawnValidator validator) { spawnValidator_ = std::move(validator); }
        void RequestSpawn(SceneObjectRecord record, SpawnSetup setup = {});
        void RequestDestroy(ObjectHandle handle);
        /// @brief コンポーネント更新後に破棄、生成の順に予約を反映する。
        void Update(float dt);

    private:
        /// @brief 文書を書き換えるまで、生成用の配置値と生成後に実行する処理を保持する。
        struct SpawnRequest {
            SceneObjectRecord record;
            SpawnSetup setup;
        };

        SceneDocument &document_;
        const EngineContext *engine_ = nullptr; // 非所有。SetEngine を参照
        const uint64_t token_;
        ModelBox modelBox_;
        SpawnValidator spawnValidator_;
        void ValidateSpawn(const SceneObjectRecord &record) const;
        std::map<SceneObjectId, std::vector<std::unique_ptr<Component>>> components_;
        /// @brief 配置ごとの落下速度と重力更新で生じた接触を保持する。
        struct GravityState {
            float velocity = 0;
            std::vector<ObjectContact> contacts;
        };
        void UpdateGravity(float dt);
        std::map<SceneObjectId, GravityState> gravity_;
        std::vector<SpawnRequest> spawns_;
        std::vector<SceneObjectId> removals_;
    };

    ///=============================================================================
    /// ゲーム側のシーン
    class Scene {
    public:
        virtual ~Scene() = default;
        /// @brief 配置済みIDを解決し、必須対象が無ければ理由を返す。
        virtual bool OnEnter(World &, std::string &) { return true; }
        /// @brief コンポーネントより先にシーン固有の処理を行う。dtは秒。
        virtual void OnUpdate(World &, float) {}
    };
}
