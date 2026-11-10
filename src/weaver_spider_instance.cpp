#include "weaver_spider_instance.h"
#include "rendering_weaver.h"

#include "core/object/callable_mp.h"
#include "scene/3d/camera_3d.h"
#include "scene/resources/compositor.h"
#include "servers/rendering/rendering_server.h"


WeaverSpiderInstance::WeaverSpiderInstance(Camera3D *p_camera, const Ref<WeaverSpider> &p_spider)
{
	camera = p_camera->get_instance_id();
	camera_rid = p_camera->get_camera();
	spider = p_spider;
	_build();
}

WeaverSpiderInstance::~WeaverSpiderInstance()
{
	_teardown();
}

void WeaverSpiderInstance::_build()
{
	RenderingServer *rs = RenderingServer::get_singleton();
	ERR_FAIL_NULL(rs);

	TypedArray<RID> effect_rids;
	_make_resource_instances();
	const TypedArray<Resource> nodes = spider->get_weaver_nodes();
	for (int i = 0; i < nodes.size(); i++)
	{
		const Ref<Resource> node = nodes[i];
		if (node.is_null()) { continue; }

		if (const Ref<CompositorEffect> effect = node; effect.is_valid())
		{
			entries.push_back({ Ref<WeaverWebNode>(), effect->get_rid() });
			effect_rids.push_back(effect->get_rid());
			continue;
		}

		// The initial versions of WeaverWebNodes are treated as a description/template that we use for creating the active runtime WeaverWebNode copies
		const Ref<WeaverWebNode> description = node;
		if (description.is_null()) { continue; }

		// Per-camera copy: keeps the user's script, state set in setup() is never shared between cameras.
		Entry entry;
		entry.instance = description->duplicate();
		_inject(description.ptr(), entry.instance);
		entry.effect = rs->compositor_effect_create();
		rs->call_on_render_thread(callable_mp(entry.instance.ptr(), &WeaverWebNode::setup));

		rs->compositor_effect_set_enabled(entry.effect, entry.instance->get_enabled());
		rs->compositor_effect_set_flag(entry.effect, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_COLOR, entry.instance->get_access_resolved_color());
		rs->compositor_effect_set_flag(entry.effect, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_DEPTH, entry.instance->get_access_resolved_depth());
		rs->compositor_effect_set_flag(entry.effect, RSE::COMPOSITOR_EFFECT_FLAG_NEEDS_MOTION_VECTORS, entry.instance->get_needs_motion_vectors());
		rs->compositor_effect_set_flag(entry.effect, RSE::COMPOSITOR_EFFECT_FLAG_NEEDS_ROUGHNESS, entry.instance->get_needs_normal_roughness());
		rs->compositor_effect_set_flag(entry.effect, RSE::COMPOSITOR_EFFECT_FLAG_NEEDS_SEPARATE_SPECULAR, entry.instance->get_needs_separate_specular());
		rs->compositor_effect_set_callback(entry.effect, RSE::CompositorEffectCallbackType(entry.instance->get_stage()), callable_mp(entry.instance.ptr(), &WeaverWebNode::render));

		effect_rids.push_back(entry.effect);
		entries.push_back(entry);
	}

	compositor = rs->compositor_create();
	rs->compositor_set_compositor_effects(compositor, effect_rids);
	rs->camera_set_compositor(camera_rid, compositor);
}

//
// Resource Management: one WeaverResourceInstance per lane resource. The handles are injected into the WeaverWebNodes copies before their setup.
//
void WeaverSpiderInstance::_make_resource_instances()
{
	for (const Ref<WeaverResource> &resource : spider->get_resource_list())
	{
		if (resource.is_null()) continue;

		Ref<WeaverResourceInstance> resource_instance;
		resource_instance.instantiate();
		resource_instance->name = resource->get_name();
		resource_instance->type = resource->get_kind();
		resource_instance->shape = resource->get_shape();
		resource_instances.insert(resource.ptr(), resource_instance);
	}

	// A resource has dependents when a slot reads or writes it, or when the lane provides it to later views.
	for (const Ref<WeaverResourceBinding> &binding : spider->get_binding_list())
	{
		if (binding.is_null() || binding->get_node().is_null()) continue;

		LocalVector<WeaverSlotInfo> slots;
		binding->get_node()->collect_resource_slots(slots);
		for (const WeaverSlotInfo &slot : slots)
		{
			if (slot.name == binding->get_slot() && slot.access != WeaverResourceHandle::ACCESS_CREATE)
			{
				used_resources.insert(binding->get_resource().ptr());
			}
		}
	}
	for (const Ref<WeaverSharedOutput> &output : spider->get_shared_output_list())
	{
		if (output.is_valid()) used_resources.insert(output->get_resource().ptr());
	}
}

void WeaverSpiderInstance::_inject(const WeaverWebNode *p_description, const Ref<WeaverWebNode> &p_copy)
{
	RenderingWeaver *weaver = RenderingWeaver::get_singleton();

	LocalVector<WeaverSlotInfo> slots;
	p_copy->collect_resource_slots(slots); // On the copy: native slots point at its own members.
	for (const WeaverSlotInfo &slot : slots)
	{
		const Ref<WeaverResourceBinding> binding = spider->find_binding(p_description, slot.name);
		Ref<WeaverResourceInstance> resource_instance;
		WeaverResourceHandle::Type type;
		WeaverResourceHandle::Shape shape;
		if (binding.is_valid() && binding->get_resource_type(type, shape) && type == slot.type && shape == slot.shape)
		{
			if (const WeaverResource *local = Object::cast_to<WeaverResource>(binding->get_resource().ptr()))
			{
				if (const Ref<WeaverResourceInstance>* found = resource_instances.getptr(local))
				{
					resource_instance = *found;
				}
			}
			else if (slot.access != WeaverResourceHandle::ACCESS_CREATE && weaver != nullptr)
			{
				resource_instance = weaver->get_shared_instance(binding->get_resource());
			}
		}

		if (resource_instance.is_null() && slot.access == WeaverResourceHandle::ACCESS_CREATE)
		{
			// Unbound create slot: the node can still publish but nothing reads it.
			resource_instance.instantiate();
			resource_instance->name = slot.name;
			resource_instance->type = slot.type;
			resource_instance->shape = slot.shape;
		}
		if (resource_instance.is_null())
		{
			p_copy->_mark_slot_unbound(slot);
			continue;
		}

		// The handle class of the slot (collect_resource_slots() only lists instantiable handle classes). Whatever ClassDB
		// returns is owned right away and freed if it isn't a handle. This should avoid any leaking...
		Object *object = ClassDB::instantiate(slot.handle_class);
		Ref<WeaverResourceHandle> handle = Object::cast_to<WeaverResourceHandle>(object);
		if (handle.is_null())
		{
			if (object != nullptr) memdelete(object);
			ERR_PRINT(vformat("%s: The slot \"%s\" has the handle class %s, which can't be created. It will be left unbound.", p_copy->get_display_name(), slot.name, slot.handle_class));
			p_copy->_mark_slot_unbound(slot);
			continue;
		}

		handle->_set_resource_instance(resource_instance, slot.name);
		const bool has_dependents = binding.is_valid() && used_resources.has(binding->get_resource().ptr());
		p_copy->_inject_slot(slot, handle, has_dependents);
	}

	// Every copy of the lane points the shared resources it provides at its resource instances while it is active/rendering.
	if (weaver != nullptr)
	{
		for (const Ref<WeaverSharedOutput> &output : spider->get_shared_output_list())
		{
			if (output.is_null() || output->get_shared().is_null()) continue;

			const Ref<WeaverResourceInstance> *local = resource_instances.getptr(output->get_resource().ptr());
			if (local != nullptr) p_copy->_add_shared_alias(weaver->get_shared_instance(output->get_shared()), *local);
		}
	}
}

// Runs on the render thread. The WeaverWebNode copies are released when the bound array is, after their cleanup and the
// freeing of what their WeaverRenderContext owns.
static void _cleanup_nodes(const Array &p_instances) {
	for (int i = 0; i < p_instances.size(); i++) {
		Ref<WeaverWebNode> instance = p_instances[i];
		instance->cleanup();
		instance->free_render_context();
		instance->_clear_slots();
	}
}

void WeaverSpiderInstance::_teardown()
{
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs == nullptr)
	{
		// The rendering server is already gone (shutdown): its RIDs went with it.
		entries.clear();
		return;
	}

	// Give the camera its own compositor back (only if the camera still exists, its RID dies with it).
	if (const Camera3D *cam = Object::cast_to<Camera3D>(ObjectDB::get_instance(camera)))
	{
		const Ref<Compositor> own = cam->get_compositor();
		rs->camera_set_compositor(camera_rid, own.is_valid() ? own->get_rid() : RID());
	}

	if (compositor.is_valid())
	{
		rs->free_rid(compositor);
		compositor = RID();
	}

	Array instances;
	for (const Entry &entry : entries)
	{
		if (entry.instance.is_null()) { continue; } // Plain CompositorEffect: not ours to free.
		rs->free_rid(entry.effect);
		instances.push_back(entry.instance);
	}
	entries.clear();

	// Queued after the frees, so no callback can run on a node after its cleanup.
	if (!instances.is_empty())
	{
		rs->call_on_render_thread(callable_mp_static(&_cleanup_nodes).bind(instances));
	}
}
