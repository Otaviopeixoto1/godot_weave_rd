#pragma once

#include "scene/resources/compositor.h"
#include "weaver_web_node.h"
#include "weaver_slot.h"
#include "weaver_resource.h"

#include "core/variant/typed_array.h"
#include "core/object/object.h"
#include "core/object/class_db.h"



class WeaverSpider : public Resource
{
	GDCLASS(WeaverSpider, Resource);

protected:
	static void _bind_methods();
	Ref<WeaverResourceBinding> _find_binding_bind(const Ref<WeaverWebNode> &p_node, const StringName &p_slot) const;
public:
	WeaverSpider() = default;
	virtual ~WeaverSpider() = default;

	void set_slot(const Ref<WeaverCameraSlot> &p_slot);
	Ref<WeaverCameraSlot> get_slot() const;

	// Entries are WeaverWebNodes or plain CompositorEffects. Null entries are kept so the inspector can add rows.
	void set_weaver_nodes(const TypedArray<Resource> &p_weaver_nodes);
	TypedArray<Resource> get_weaver_nodes() const;

	//
	// WeaverResources
	//
	void set_resources(const TypedArray<WeaverResource> &p_resources);
	TypedArray<WeaverResource> get_resources() const;

	void set_bindings(const TypedArray<WeaverResourceBinding> &p_bindings);
	TypedArray<WeaverResourceBinding> get_bindings() const;

	void set_shared_outputs(const TypedArray<WeaverSharedOutput> &p_shared_outputs);
	TypedArray<WeaverSharedOutput> get_shared_outputs() const;

	const LocalVector<Ref<WeaverResource>> &get_resource_list() const { return resources; }
	const LocalVector<Ref<WeaverResourceBinding>> &get_binding_list() const { return bindings; }
	const LocalVector<Ref<WeaverSharedOutput>> &get_shared_output_list() const { return shared_outputs; }

	// Returns the binding of a node slot or null.
	Ref<WeaverResourceBinding> find_binding(const WeaverWebNode *p_node, const StringName &p_slot) const;

private:
	Ref<WeaverCameraSlot> slot;
	LocalVector<Ref<Resource>> weaver_nodes;
	LocalVector<Ref<WeaverResource>> resources;
	LocalVector<Ref<WeaverResourceBinding>> bindings;
	LocalVector<Ref<WeaverSharedOutput>> shared_outputs;
};
