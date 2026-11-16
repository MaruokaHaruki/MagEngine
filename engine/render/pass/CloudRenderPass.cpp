#include "CloudRenderPass.h"

#include "Cloud.h"
#include "CloudSetup.h"
#include "RenderWorld.h"

#include <cassert>

namespace MagEngine {
	CloudRenderPass::CloudRenderPass(CloudSetup &cloudSetup)
		: cloudSetup_(cloudSetup) {
	}

	void CloudRenderPass::Execute(RenderContext &, const RenderWorld &renderWorld) {
		if (renderWorld.GetClouds().empty()) { return; }
		cloudSetup_.CommonDrawSetup();
		for (const auto &item : renderWorld.GetClouds()) {
			assert(item.cloud);
			if (item.visible && item.cloud) { item.cloud->Draw(); }
		}
	}
}
