/*********************************************************************
 * \file World.cpp
 * \brief 実行文書への反映を更新境界で行う
 *********************************************************************/
#include "World.h"
#include "SceneTransform.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <optional>
#include <tuple>
#include "engine/math/operations/AffineTransformations.h"
#include <stdexcept>

namespace MagEngine {
    namespace {
        std::atomic<uint64_t> nextWorldToken{1};
    }

    ///=============================================================================
    /// 配置済みオブジェクトへのアクセス
    World::World(EditorDocument &document, ModelBox modelBox)
        : document_(document), token_(nextWorldToken.fetch_add(1, std::memory_order_relaxed)), modelBox_(std::move(modelBox)) {}

    ObjectHandle World::Find(EditorObjectId id) const {
        const ObjectHandle handle{id, token_};
        return IsAlive(handle) ? handle : ObjectHandle{};
    }

    ObjectHandle World::RequireObject(EditorObjectId id) const {
        const auto handle = Find(id);
        if (!handle) {
            throw std::runtime_error("シーンの必須オブジェクトが見つかりません (ID: " + std::to_string(id) + ")");
        }
        return handle;
    }

    bool World::IsAlive(ObjectHandle handle) const {
        return handle && handle.world == token_ && FindObject(document_, handle.id);
    }

    MagMath::Transform *World::TryGetTransform(ObjectHandle handle) {
        if (!handle || handle.world != token_) { return nullptr; }
        auto *record = FindObject(document_, handle.id);
        return record ? &record->transform : nullptr;
    }

    ///=============================================================================
    /// タグと移動
    bool World::HasTag(ObjectHandle handle, std::string_view tag) const {
        const auto *record = handle.world == token_ ? FindObject(std::as_const(document_), handle.id) : nullptr;
        return record && std::ranges::find(record->tags, tag) != record->tags.end();
    }

    std::vector<ObjectHandle> World::FindByTag(std::string_view tag) const {
        std::vector<ObjectHandle> result;
        for (const auto &record : document_.objects) {
            if (std::ranges::find(record.tags, tag) != record.tags.end()) { result.push_back({record.id, token_}); }
        }
        return result;
    }

    namespace {
        using MagMath::Vector3;

        Vector3 Multiply(Vector3 a, Vector3 b) {
            return {a.x * b.x, a.y * b.y, a.z * b.z};
        }

        ColliderMode EffectiveMode(const EditorObjectRecord &record) {
            if (record.physics.collider != ColliderMode::Automatic) { return record.physics.collider; }
            return record.typeId == "object3d" && !record.modelPath.empty() ? ColliderMode::Solid : ColliderMode::None;
        }

    }

    std::optional<CollisionBox> World::GetCollisionBox(const EditorObjectRecord &record, const ModelBox &modelBox,
        const EditorDocument *document) {
        const auto mode = EffectiveMode(record);
        if (mode == ColliderMode::None) { return {}; }
        auto center = record.physics.center;
        auto size = record.physics.size;
        if (record.physics.collider == ColliderMode::Automatic && modelBox) {
            std::tie(center, size) = modelBox(record);
        }
        if (document && record.typeId == "sprite" && record.settings.value("mode", 0) != 0) {
            const auto world = SpatialSpriteWorldPose(record, *document);
            const auto &m = world.m;
            return CollisionBox{MagMath::Conversion(center, world), {
                std::abs(m[0][0]) * size.x + std::abs(m[1][0]) * size.y + std::abs(m[2][0]) * size.z,
                std::abs(m[0][1]) * size.x + std::abs(m[1][1]) * size.y + std::abs(m[2][1]) * size.z,
                std::abs(m[0][2]) * size.x + std::abs(m[1][2]) * size.y + std::abs(m[2][2]) * size.z}, mode};
        }
        const auto &transform = record.transform;
        center = Multiply(center, transform.scale);
        size = Multiply(size, transform.scale);
        if (record.physics.collider == ColliderMode::Automatic) {
            // 描画と同じXYZ回転でローカル境界を包むワールド軸平行箱を求める。
            const auto rotation = MagMath::MakeAffineMatrix({1, 1, 1}, transform.rotate, {});
            center = MagMath::Conversion(center, rotation);
            const auto &m = rotation.m;
            size = {
                std::abs(m[0][0]) * size.x + std::abs(m[1][0]) * size.y + std::abs(m[2][0]) * size.z,
                std::abs(m[0][1]) * size.x + std::abs(m[1][1]) * size.y + std::abs(m[2][1]) * size.z,
                std::abs(m[0][2]) * size.x + std::abs(m[1][2]) * size.y + std::abs(m[2][2]) * size.z};
        }
        return CollisionBox{transform.translate + center, size, mode};
    }

    bool World::Touching(const CollisionBox &first, const CollisionBox &second) {
        const auto offset = first.center - second.center;
        const auto half = (first.size + second.size) * 0.5f;
        return std::abs(offset.x) <= half.x + World::kContactTolerance && std::abs(offset.y) <= half.y + World::kContactTolerance &&
            std::abs(offset.z) <= half.z + World::kContactTolerance;
    }

    namespace {
        ColliderMode PairMode(ColliderMode first, ColliderMode second) {
            if (first == ColliderMode::None || second == ColliderMode::None) { return ColliderMode::None; }
            return first == ColliderMode::Trigger || second == ColliderMode::Trigger
                ? ColliderMode::Trigger : ColliderMode::Solid;
        }

        std::optional<float> SweepBox(const CollisionBox &moving, const CollisionBox &other, Vector3 displacement, ColliderMode mode) {
            const Vector3 offset = moving.center - other.center;
            const Vector3 half = (moving.size + other.size) * 0.5f;
            const std::array origins{offset.x, offset.y, offset.z};
            const std::array limits{half.x, half.y, half.z};
            const std::array deltas{displacement.x, displacement.y, displacement.z};
            float begin = 0;
            float end = 1;
            bool inside = true;
            float penetration = std::numeric_limits<float>::infinity();
            bool escaping = false;
            for (size_t axis = 0; axis < origins.size(); ++axis) {
                const float origin = origins[axis], delta = deltas[axis];
                const float limit = limits[axis] + (mode == ColliderMode::Trigger ? World::kContactTolerance : 0.0f);
                inside &= std::abs(origin) < limit;
                const float depth = limit - std::abs(origin);
                // 同じ高さの固体から下へ抜けると着地を飛ばす。垂直方向の脱出は上を優先する。
                const bool outward = delta != 0 && (origin != 0 ? (origin > 0) == (delta > 0) : axis != 1 || delta > 0);
                if (depth < penetration) {
                    penetration = depth;
                    escaping = outward;
                } else if (depth == penetration) {
                    escaping |= outward;
                }
                if (delta == 0) {
                    // 固体の面に沿う移動は止めず、同じ境界をトリガーでは接触として扱う。
                    if (mode == ColliderMode::Trigger ? std::abs(origin) > limit : std::abs(origin) >= limit) {
                        return {};
                    }
                    continue;
                }
                const float a = (-limit - origin) / delta, b = (limit - origin) / delta;
                begin = (std::max)(begin, (std::min)(a, b));
                end = (std::min)(end, (std::max)(a, b));
                if (begin > end || (mode == ColliderMode::Solid && end <= 0)) { return {}; }
            }
            if (inside && escaping && mode == ColliderMode::Solid) { return {}; }
            return begin;
        }
    }

    ObjectMoveResult World::MoveAndCollide(ObjectHandle handle, MagMath::Vector3 displacement) {
        ObjectMoveResult result;
        if (handle.world != token_) { return result; }
        auto *moving = FindObject(document_, handle.id);
        if (!moving || !std::isfinite(displacement.x) || !std::isfinite(displacement.y) ||
            !std::isfinite(displacement.z)) { return result; }
        const auto &lock = moving->physics.lockPosition;
        displacement = {lock[0] ? 0 : displacement.x, lock[1] ? 0 : displacement.y, lock[2] ? 0 : displacement.z};
        const bool stationary = displacement == MagMath::Vector3{};

        float stop = 1;
        const auto movingMode = EffectiveMode(*moving);
        if (movingMode != ColliderMode::None) {
            const auto movingBox = *GetCollisionBox(*moving, modelBox_, &document_);
            for (const auto &other : document_.objects) {
                const auto mode = PairMode(movingMode, EffectiveMode(other));
                if (other.id == handle.id || mode == ColliderMode::None ||
                    (stationary && mode == ColliderMode::Solid)) { continue; }
                const auto fraction = SweepBox(movingBox, *GetCollisionBox(other, modelBox_, &document_), displacement, mode);
                if (!fraction) { continue; }
                result.contacts.push_back({{other.id, token_}, mode, *fraction});
                if (mode == ColliderMode::Solid) { stop = (std::min)(stop, *fraction); }
            }
            std::erase_if(result.contacts, [stop](const auto &contact) { return contact.fraction > stop; });
            std::ranges::stable_sort(result.contacts, {}, &ObjectContact::fraction);
        }
        result.applied = displacement * stop;
        const auto local = moving->typeId == "sprite" && moving->settings.value("mode", 0) != 0
            ? SpatialSpriteLocalDelta(*moving, document_, result.applied) : result.applied;
        moving->transform.translate = moving->transform.translate + local;
        return result;
    }

    ///=============================================================================
    /// 動体の予定を同時に評価する
    std::vector<World::MotionHit> World::SweepMotions(std::span<const Motion> motions) const {
        if (motions.empty()) { return {}; }
        std::map<EditorObjectId, MagMath::Vector3> planned;
        for (const auto &motion : motions) {
            if (!IsAlive(motion.object)) { throw std::invalid_argument("Motion object is not alive"); }
            const auto &delta = motion.displacement;
            if (!std::isfinite(delta.x) || !std::isfinite(delta.y) || !std::isfinite(delta.z)) {
                throw std::invalid_argument("Motion displacement must be finite");
            }
            const auto &lock = FindObject(document_, motion.object.id)->physics.lockPosition;
            if (!planned.try_emplace(motion.object.id, MagMath::Vector3{
                lock[0] ? 0 : delta.x, lock[1] ? 0 : delta.y, lock[2] ? 0 : delta.z}).second) {
                throw std::invalid_argument("Only one motion per object is allowed");
            }
        }
        /// @brief 一括判定の開始時の境界と予定変位。移動要求の有無は変位ゼロと区別する。
        struct Body {
            EditorObjectId id;
            CollisionBox box;
            MagMath::Vector3 displacement;
            bool requested;
        };
        std::vector<Body> bodies;
        for (const auto &record : document_.objects) {
            if (const auto box = GetCollisionBox(record, modelBox_, &document_)) {
                const auto motion = planned.find(record.id);
                const bool requested = motion != planned.end();
                bodies.push_back({record.id, *box, requested ? motion->second : MagMath::Vector3{}, requested});
            }
        }
        // 移動要求のある物体を先頭に集め、静止物体同士の組を列挙しない。
        const auto stationary = std::ranges::partition(bodies, &Body::requested).begin();
        const auto movingCount = static_cast<size_t>(stationary - bodies.begin());
        std::vector<MotionHit> hits;
        for (size_t i = 0; i < movingCount; ++i) {
            for (size_t j = i + 1; j < bodies.size(); ++j) {
                const auto [a, b] = std::minmax(bodies[i], bodies[j],
                    [](const Body &left, const Body &right) { return left.id < right.id; });
                const auto mode = PairMode(a.box.mode, b.box.mode);
                const auto fraction = SweepBox(a.box, b.box, a.displacement - b.displacement, mode);
                if (fraction) { hits.push_back({{a.id, token_}, {b.id, token_}, mode, *fraction}); }
            }
        }
        std::ranges::sort(hits, [](const MotionHit &a, const MotionHit &b) {
            return std::tie(a.fraction, a.first.id, a.second.id) < std::tie(b.fraction, b.first.id, b.second.id);
        });
        return hits;
    }

    std::vector<ObjectContact> World::Contacts(ObjectHandle handle) const {
        const auto *record = handle.world == token_ ? FindObject(std::as_const(document_), handle.id) : nullptr;
        if (!record || EffectiveMode(*record) == ColliderMode::None) { return {}; }
        const auto box = *GetCollisionBox(*record, modelBox_, &document_);
        std::vector<ObjectContact> result;
        for (const auto &other : document_.objects) {
            const auto mode = PairMode(EffectiveMode(*record), EffectiveMode(other));
            if (other.id == handle.id || mode == ColliderMode::None) { continue; }
            const auto target = *GetCollisionBox(other, modelBox_, &document_);
            if (Touching(box, target)) {
                result.push_back({{other.id, token_}, mode, 0});
            }
        }
        return result;
    }

    bool World::SetRotation(ObjectHandle handle, MagMath::Vector3 radians) {
        auto *record = handle.world == token_ ? FindObject(document_, handle.id) : nullptr;
        if (!record || !std::isfinite(radians.x) || !std::isfinite(radians.y) || !std::isfinite(radians.z)) { return false; }
        const auto &lock = record->physics.lockRotation;
        auto &rotation = record->transform.rotate;
        rotation = {lock[0] ? rotation.x : radians.x, lock[1] ? rotation.y : radians.y, lock[2] ? rotation.z : radians.z};
        return true;
    }

    std::vector<ObjectContact> World::GravityContacts(ObjectHandle handle) const {
        if (!IsAlive(handle)) { return {}; }
        const auto found = gravity_.find(handle.id);
        if (found == gravity_.end()) { return {}; }
        auto contacts = found->second.contacts;
        std::erase_if(contacts, [this](const auto &contact) { return !IsAlive(contact.other); });
        return contacts;
    }

    ///=============================================================================
    /// 重力の予測と着地
    /// NOTE: 重力は下向きに限るため、支持面から上の箱へ移動量を伝えれば配置順に依存しない。
    void World::UpdateGravity(float dt) {
        if (!std::isfinite(dt) || dt <= 0) { return; }

        const auto falls = [](const EditorObjectRecord &record) {
            return record.physics.gravity && !record.physics.lockPosition[1];
        };
        if (std::ranges::none_of(document_.objects, falls)) {
            gravity_.clear();
            return;
        }

        /// @brief 位置をまとめて反映するまで、重力ステップの判定に使う境界と変位を保持する。
        struct Body {
            EditorObjectRecord *record;
            std::optional<CollisionBox> box; // ステップ開始時点の境界。位置確定までは全対象がこれを参照する。
            GravityState *state; // gravity_ が保持する状態への非所有参照。固定物はnullptr。
            float distance; // 確定位置までの下向きの変位（ワールド単位）。
        };

        std::vector<Body> bodies;
        bodies.reserve(document_.objects.size());
        for (auto &record : document_.objects) {
            auto box = GetCollisionBox(record, modelBox_, &document_);
            if (!falls(record)) {
                gravity_.erase(record.id);
                if (box) { bodies.push_back({&record, box, nullptr, 0}); }
                continue;
            }
            auto &state = gravity_[record.id];
            constexpr float acceleration = -9.81f; // ワールド単位をメートルとみなした毎秒毎秒の加速度。
            const float distance = (state.velocity + 0.5f * acceleration * dt) * dt;
            state.velocity += acceleration * dt;
            state.contacts.clear();
            bodies.push_back({&record, box, &state, distance});
        }

        std::ranges::sort(bodies, {}, [](const Body &body) {
            return body.box ? body.box->center.y : 0.0f;
        });
        for (auto &body : bodies) {
            if (!body.state || !body.box || body.box->mode != ColliderMode::Solid) { continue; }
            const float requested = body.distance;
            float supportVelocity = std::numeric_limits<float>::lowest();
            for (const auto &other : bodies) {
                if (&other == &body || !other.box || other.box->mode != ColliderMode::Solid) { continue; }
                const float otherY = other.box->center.y;
                if (otherY > body.box->center.y) { break; }
                // 同じ高さの動体は上下関係が決まらない。固定物との初期重なりだけ落下を止める。
                if (otherY == body.box->center.y && other.state) { continue; }
                const float relative = requested - other.distance;
                if (relative >= 0) { continue; }
                const auto fraction = SweepBox(*body.box, *other.box, {0, relative, 0}, ColliderMode::Solid);
                if (!fraction) { continue; }
                const float allowed = std::lerp(other.distance, requested, *fraction);
                if (allowed < body.distance) { continue; }
                if (allowed > body.distance) {
                    body.state->contacts.clear();
                    supportVelocity = std::numeric_limits<float>::lowest();
                    body.distance = allowed;
                }
                const float velocity = other.state ? other.state->velocity : 0.0f;
                supportVelocity = (std::max)(supportVelocity, velocity);
                const auto otherId = other.record->id;
                body.state->contacts.push_back({{otherId, token_}, ColliderMode::Solid, *fraction == 0 ? 0.0f : 1.0f});
            }
            if (!body.state->contacts.empty()) {
                // 落下中の箱に着地した上箱は支持面と同じ速度から次の更新を始める。押し返しは行わない。
                body.state->velocity = supportVelocity;
            }
        }

        for (auto &body : bodies) {
            if (!body.state) { continue; }
            if (body.box) {
                for (const auto &other : bodies) {
                    if (&other == &body || !other.box ||
                        PairMode(body.box->mode, other.box->mode) != ColliderMode::Trigger) { continue; }
                    // 固体に止められた先のトリガーを拾わないよう、双方の確定移動量で掃引する。
                    const float relative = body.distance - other.distance;
                    if (const auto fraction = SweepBox(*body.box, *other.box, {0, relative, 0}, ColliderMode::Trigger)) {
                        body.state->contacts.push_back({{other.record->id, token_}, ColliderMode::Trigger, *fraction});
                    }
                }
                std::ranges::sort(body.state->contacts, [](const ObjectContact &a, const ObjectContact &b) {
                    return std::tie(a.fraction, a.other.id) < std::tie(b.fraction, b.other.id);
                });
            }
            const MagMath::Vector3 displacement{0, body.distance, 0};
            auto &record = *body.record;
            record.transform.translate = record.transform.translate +
                (record.typeId == "sprite" && record.settings.value("mode", 0) != 0
                    ? SpatialSpriteLocalDelta(record, document_, displacement) : displacement);
        }
    }

    ///=============================================================================
    /// 更新と構造変更
    void World::RequestSpawn(EditorObjectRecord record, SpawnSetup setup) {
        ValidateSpawn(record);
        spawns_.push_back({std::move(record), std::move(setup)});
    }

    void World::ValidateSpawn(const EditorObjectRecord &record) const {
        // 発行予定のIDと親参照を実行文書に反映する前に確認する。
        auto candidate = document_;
        if (!AddObject(candidate, record)) { throw std::overflow_error("実行時オブジェクトのIDを発行できません"); }
        std::string error;
        if (!ValidateDocument(candidate, error) || (spawnValidator_ && !spawnValidator_(candidate, error))) {
            throw std::invalid_argument(error);
        }
    }

    void World::RequestDestroy(ObjectHandle handle) {
        if (IsAlive(handle)) { removals_.push_back(handle.id); }
    }

    void World::Update(float dt) {
        // 更新中に追加されたコンポーネントは次のフレームから動かす。
        std::vector<std::pair<ObjectHandle, Component *>> updates;
        for (const auto &[id, components] : components_) {
            for (const auto &component : components) {
                updates.emplace_back(ObjectHandle{id, token_}, component.get());
            }
        }
        for (const auto &[owner, component] : updates) {
            if (IsAlive(owner)) { component->OnUpdate(*this, owner, dt); }
        }

        UpdateGravity(dt);

        auto removals = std::exchange(removals_, {});
        auto spawns = std::exchange(spawns_, {});
        for (const auto id : removals) {
            components_.erase(id);
            gravity_.erase(id);
            ClearImageParent(document_, id);
        }
        if (!removals.empty()) {
            std::sort(removals.begin(), removals.end());
            std::erase_if(document_.objects, [&](const auto &record) {
                return std::binary_search(removals.begin(), removals.end(), record.id);
            });
        }
        for (auto &spawn : spawns) {
            ValidateSpawn(spawn.record);
            const auto id = AddObject(document_, std::move(spawn.record));
            if (!id) { throw std::runtime_error("実行時オブジェクトのIDを発行できません"); }
            if (spawn.setup) { spawn.setup(*this, {id, token_}); }
        }
    }
}
