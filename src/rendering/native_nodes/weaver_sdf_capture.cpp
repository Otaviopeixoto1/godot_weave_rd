#include "weaver_sdf_capture.h"

#include "rendering/weaver_render_context.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/renderer_rd/environment/gi.h" 

void WeaverSDFCapture::_bind_methods() {

}


void WeaverSDFCapture::_setup_native() {
	Ref<WeaverRenderContext> ctx = get_render_context();
	sdfgi_data_buffer = ctx->uniform_buffer(sizeof(SDFGIDataUBO)); // Published with the cascades, in _render_native().
}

// Nothing to provide this frame: the readers are skipped instead of binding SDFGI RIDs that may be gone (T-031).
void WeaverSDFCapture::_unpublish_all() {
	sdf_cascades->unpublish();
	light_cascades->unpublish();
	light_aniso_0_cascades->unpublish();
	light_aniso_1_cascades->unpublish();
	sdf_cascades_ubo->unpublish();
	sdfgi_data_ubo->unpublish();
}

void WeaverSDFCapture::_render_native(int p_stage, const RenderData *p_render_data) {
	if (p_stage != POST_TRANSPARENT) {
		_unpublish_all();
		ERR_FAIL_MSG("WeaverSDFCapture was scheduled for the wrong stage. It must be set to: POST_TRANSPARENT");
	}

	Ref<RenderSceneBuffersRD> rb = p_render_data->get_render_scene_buffers();
	if (rb.is_null() || !rb->has_custom_data(RB_SCOPE_SDFGI)) {
		_unpublish_all();
		ERR_FAIL_MSG("WeaverSDFCapture: No SDFGI enabled on this viewport (either this is not an RD renderer or SDFGI off in the Environment ?)");
	}

	Ref<RendererRD::GI::SDFGI> sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
	if (sdfgi.is_null()) {
		_unpublish_all();
		ERR_FAIL_MSG("No SDFGI buffers setup. This error message should not normally be appearing !");
	}

	RenderingDevice *rd = get_render_context()->get_device();

	TypedArray<RID> sdf_textures;
	TypedArray<RID> light_textures;
	TypedArray<RID> light_aniso_0_textures;
	TypedArray<RID> light_aniso_1_textures;
	const uint32_t count = sdfgi->cascades.size();
	for (uint32_t i = 0; i < count; i++) {
		const RendererRD::GI::SDFGI::Cascade &c = sdfgi->cascades[i];
		//float cell_size = c.cell_size;
		//Vector3i position = c.position;

		// Put them in arrays and publish
		sdf_textures.push_back(c.sdf_tex);
		light_textures.push_back(c.light_tex);
		light_aniso_0_textures.push_back(c.light_aniso_0_tex);
		light_aniso_1_textures.push_back(c.light_aniso_1_tex);
	}

	SDFGIDataUBO sdfgiData{ sdfgi->y_mult, count, sdfgi->cascade_size, 0u };
	rd->buffer_update(sdfgi_data_buffer, 0, sizeof(SDFGIDataUBO), &sdfgiData);

	sdfgi_data_ubo->publish(sdfgi_data_buffer, sizeof(SDFGIDataUBO), 1);
	sdf_cascades->publish(sdf_textures);

	light_cascades->publish(light_textures, PackedInt32Array({ RD::DATA_FORMAT_E5B9G9R9_UFLOAT_PACK32 }));
	light_aniso_0_cascades->publish(light_aniso_0_textures);
	light_aniso_1_cascades->publish(light_aniso_1_textures);

	sdf_cascades_ubo->publish(sdfgi->cascades_ubo, sizeof(RendererRD::GI::SDFGI::Cascade::UBO) * RendererRD::GI::SDFGI::MAX_CASCADES, count);
}

void WeaverSDFCapture::_cleanup_native() {

}

void WeaverSDFCapture::_declare_slots_native(WeaverSlotRegistry &p_registry) {
	p_registry.add_slot("sdf_cascades", &sdf_cascades);
	p_registry.add_slot("light_cascades", &light_cascades);
	p_registry.add_slot("light_aniso_0_cascades", &light_aniso_0_cascades);
	p_registry.add_slot("light_aniso_1_cascades", &light_aniso_1_cascades);
	p_registry.add_slot("sdf_cascades_ubo", &sdf_cascades_ubo);
	p_registry.add_slot("sdfgi_data_ubo", &sdfgi_data_ubo);
}
