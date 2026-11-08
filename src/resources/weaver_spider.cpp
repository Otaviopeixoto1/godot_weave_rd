#include "weaver_spider.h"

#include "core/object/callable_mp.h"


void WeaverSpider::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("set_slot", "slot"), &WeaverSpider::set_slot);
	ClassDB::bind_method(D_METHOD("get_slot"), &WeaverSpider::get_slot);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "slot", PROPERTY_HINT_RESOURCE_TYPE, "WeaverCameraSlot"), "set_slot", "get_slot");

	ClassDB::bind_method(D_METHOD("set_weaver_nodes", "weaver_nodes"), &WeaverSpider::set_weaver_nodes);
	ClassDB::bind_method(D_METHOD("get_weaver_nodes"), &WeaverSpider::get_weaver_nodes);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "weaver_nodes", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("WeaverWebNode,CompositorEffect")), "set_weaver_nodes", "get_weaver_nodes");

	ClassDB::bind_method(D_METHOD("set_resources", "resources"), &WeaverSpider::set_resources);
	ClassDB::bind_method(D_METHOD("get_resources"), &WeaverSpider::get_resources);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "resources", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("WeaverResource")), "set_resources", "get_resources");

	ClassDB::bind_method(D_METHOD("set_bindings", "bindings"), &WeaverSpider::set_bindings);
	ClassDB::bind_method(D_METHOD("get_bindings"), &WeaverSpider::get_bindings);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "bindings", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("WeaverResourceBinding")), "set_bindings", "get_bindings");

	ClassDB::bind_method(D_METHOD("set_shared_outputs", "shared_outputs"), &WeaverSpider::set_shared_outputs);
	ClassDB::bind_method(D_METHOD("get_shared_outputs"), &WeaverSpider::get_shared_outputs);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "shared_outputs", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("WeaverSharedOutput")), "set_shared_outputs", "get_shared_outputs");

	ClassDB::bind_method(D_METHOD("find_binding", "node", "slot"), &WeaverSpider::_find_binding_bind);
}

// Replaces the entries of a resource array, forwarding the changed signal of each entry (reference counted, so an entry
// listed twice stays connected until its last copy is removed).
template <typename T>
static void _set_forwarded(Resource *p_owner, LocalVector<Ref<T>> &r_entries, const TypedArray<T> &p_new)
{
	const Callable forward_changed = callable_mp(p_owner, &Resource::emit_changed);
	for (const Ref<T> &entry : r_entries)
	{
		if (entry.is_valid()) entry->disconnect_changed(forward_changed);
	}
	r_entries.clear();

	for (int i = 0; i < p_new.size(); i++)
	{
		const Ref<T> entry = p_new[i];
		r_entries.push_back(entry);
		if (entry.is_valid()) entry->connect_changed(forward_changed, Object::CONNECT_REFERENCE_COUNTED);
	}

	p_owner->emit_changed();
}

template <typename T>
static TypedArray<T> _to_array(const LocalVector<Ref<T>> &p_entries)
{
	TypedArray<T> arr;
	for (const Ref<T> &entry : p_entries)
	{
		arr.push_back(entry);
	}
	return arr;
}

void WeaverSpider::set_resources(const TypedArray<WeaverResource> &p_resources) { _set_forwarded(this, resources, p_resources); }
TypedArray<WeaverResource> WeaverSpider::get_resources() const { return _to_array(resources); }

void WeaverSpider::set_bindings(const TypedArray<WeaverResourceBinding> &p_bindings) { _set_forwarded(this, bindings, p_bindings); }
TypedArray<WeaverResourceBinding> WeaverSpider::get_bindings() const { return _to_array(bindings); }

void WeaverSpider::set_shared_outputs(const TypedArray<WeaverSharedOutput> &p_shared_outputs) { _set_forwarded(this, shared_outputs, p_shared_outputs); }
TypedArray<WeaverSharedOutput> WeaverSpider::get_shared_outputs() const { return _to_array(shared_outputs); }

Ref<WeaverResourceBinding> WeaverSpider::find_binding(const WeaverWebNode *p_node, const StringName &p_slot) const
{
	// Linear search is fine since its done once when setting up the WeaverWebNode
	for (const Ref<WeaverResourceBinding> &binding : bindings)
	{
		if (binding.is_valid() && binding->get_node().ptr() == p_node && binding->get_slot() == p_slot) return binding;
	}
	return Ref<WeaverResourceBinding>();
}

Ref<WeaverResourceBinding> WeaverSpider::_find_binding_bind(const Ref<WeaverWebNode> &p_node, const StringName &p_slot) const
{
	return find_binding(p_node.ptr(), p_slot);
}

void WeaverSpider::set_slot(const Ref<WeaverCameraSlot> &p_slot) {
	slot = p_slot;
	emit_changed();
}

Ref<WeaverCameraSlot> WeaverSpider::get_slot() const {
	return slot;
}


void WeaverSpider::set_weaver_nodes(const TypedArray<Resource> &p_weaver_nodes)
{
	const Callable forward_changed = callable_mp((Resource *)this, &Resource::emit_changed);

	// Reference counted connections, so a node listed twice stays connected until its last entry is removed.
	for (const Ref<Resource> &weaver_node : weaver_nodes)
	{
		if (weaver_node.is_valid()) weaver_node->disconnect_changed(forward_changed);
	}
	weaver_nodes.clear();

	for (int i = 0; i < p_weaver_nodes.size(); i++)
	{
		Ref<Resource> weaver_node = p_weaver_nodes[i];

		if (weaver_node.is_valid() && !Object::cast_to<WeaverWebNode>(weaver_node.ptr()) && !Object::cast_to<CompositorEffect>(weaver_node.ptr()))
		{
			ERR_PRINT(vformat("WeaverSpider: entry %d is a %s, expected a WeaverWebNode or a CompositorEffect. It was cleared.", i, weaver_node->get_class()));
			weaver_node.unref();
		}

		weaver_nodes.push_back(weaver_node);

		if (weaver_node.is_valid()) weaver_node->connect_changed(forward_changed, CONNECT_REFERENCE_COUNTED);
	}

	emit_changed();
}

TypedArray<Resource> WeaverSpider::get_weaver_nodes() const
{
	TypedArray<Resource> arr;

	for (uint32_t i = 0; i < weaver_nodes.size(); i++) {
		arr.push_back(weaver_nodes[i]);
	}

	return arr;
}
