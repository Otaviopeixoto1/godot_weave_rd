#pragma once
#include "resources/weaver_web_node.h"
#include "servers/rendering/storage/render_data.h"

#include "rendering/weaver_resource_handle.h"


class WeaverSDFCapture : public WeaverWebNode
{
	GDCLASS(WeaverSDFCapture, WeaverWebNode);

protected:
	static void _bind_methods();

public:
	void _setup_native() override;
	void _render_native(int p_stage, const RenderData *p_render_data) override;
	void _cleanup_native() override;
	void _declare_slots_native(WeaverSlotRegistry &p_registry) override;

private:
	void _unpublish_all();

private:
	struct SDFGIDataUBO {
		float y_mult;
		uint32_t cascade_count;
		uint32_t cascade_size;
		uint32_t pad;
	};
	RID sdfgi_data_buffer = RID();

	Ref<WeaverImageListCreate> sdf_cascades;
	Ref<WeaverImageListCreate> light_cascades;
	Ref<WeaverImageListCreate> light_aniso_0_cascades;
	Ref<WeaverImageListCreate> light_aniso_1_cascades;

	Ref<WeaverBufferCreate> sdf_cascades_ubo;
	Ref<WeaverBufferCreate> sdfgi_data_ubo;
};
