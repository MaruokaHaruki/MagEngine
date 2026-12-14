/*********************************************************************
 * \file BuiltinObjectTypes.cpp
 * \brief エンジン同梱の配置型（3D モデル・画像・雲）の記述子
 *********************************************************************/
#include "engine/scene/types/BuiltinObjectTypes.h"

namespace MagEngine {
	bool RegisterBuiltinObjectTypes(ObjectTypeRegistry &registry, const EngineContext &context, const std::filesystem::path &projectRoot) {
		return registry.Register(CreateObject3dObjectType(context, projectRoot)) &&
			registry.Register(CreateSpriteObjectType(context, projectRoot)) &&
			registry.Register(CreateCloudObjectType(context));
	}
}
