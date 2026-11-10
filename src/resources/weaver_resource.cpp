#include "weaver_resource.h"
#include "weaver_web_node.h"

#include "core/object/class_db.h"


static const char *KIND_HINT = "Buffer,Image";
static const char *SHAPE_HINT = "Single,List";


void WeaverResource::set_kind(WeaverResourceHandle::Type p_kind)
{
	kind = p_kind;
	emit_changed();
}

void WeaverResource::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("set_kind", "kind"), &WeaverResource::set_kind);
	ClassDB::bind_method(D_METHOD("get_kind"), &WeaverResource::get_kind);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, KIND_HINT), "set_kind", "get_kind");

	ClassDB::bind_method(D_METHOD("set_shape", "shape"), &WeaverResource::set_shape);
	ClassDB::bind_method(D_METHOD("get_shape"), &WeaverResource::get_shape);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shape", PROPERTY_HINT_ENUM, SHAPE_HINT), "set_shape", "get_shape");
}

void WeaverResource::set_shape(WeaverResourceHandle::Shape p_shape)
{
	shape = p_shape;
	emit_changed();
}


void WeaverSharedResource::set_kind(WeaverResourceHandle::Type p_kind)
{
	kind = p_kind;
	emit_changed();
}

void WeaverSharedResource::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("set_kind", "kind"), &WeaverSharedResource::set_kind);
	ClassDB::bind_method(D_METHOD("get_kind"), &WeaverSharedResource::get_kind);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, KIND_HINT), "set_kind", "get_kind");

	ClassDB::bind_method(D_METHOD("set_shape", "shape"), &WeaverSharedResource::set_shape);
	ClassDB::bind_method(D_METHOD("get_shape"), &WeaverSharedResource::get_shape);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shape", PROPERTY_HINT_ENUM, SHAPE_HINT), "set_shape", "get_shape");
}

void WeaverSharedResource::set_shape(WeaverResourceHandle::Shape p_shape)
{
	shape = p_shape;
	emit_changed();
}


void WeaverResourceBinding::set_node(const Ref<WeaverWebNode> &p_node)
{
	node = p_node;
	emit_changed();
}

Ref<WeaverWebNode> WeaverResourceBinding::get_node() const
{
	return node;
}

void WeaverResourceBinding::set_slot(const StringName &p_slot)
{
	slot = p_slot;
	emit_changed();
}

void WeaverResourceBinding::set_resource(const Ref<Resource> &p_resource)
{
	ERR_FAIL_COND_MSG(p_resource.is_valid() && !Object::cast_to<WeaverResource>(p_resource.ptr()) && !Object::cast_to<WeaverSharedResource>(p_resource.ptr()),
			vformat("WeaverResourceBinding: the resource must be a WeaverResource or a WeaverSharedResource, not a %s.", p_resource->get_class()));
	resource = p_resource;
	emit_changed();
}

void WeaverResourceBinding::set_after(const Ref<WeaverWebNode> &p_after)
{
	after = p_after;
	emit_changed();
}

Ref<WeaverWebNode> WeaverResourceBinding::get_after() const
{
	return after;
}

bool WeaverResourceBinding::get_resource_type(WeaverResourceHandle::Type &r_type, WeaverResourceHandle::Shape &r_shape) const
{
	if (const WeaverResource *local = Object::cast_to<WeaverResource>(resource.ptr()))
	{
		r_type = local->get_kind();
		r_shape = local->get_shape();
		return true;
	}
	if (const WeaverSharedResource *shared = Object::cast_to<WeaverSharedResource>(resource.ptr()))
	{
		r_type = shared->get_kind();
		r_shape = shared->get_shape();
		return true;
	}
	return false;
}

void WeaverResourceBinding::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("set_node", "node"), &WeaverResourceBinding::set_node);
	ClassDB::bind_method(D_METHOD("get_node"), &WeaverResourceBinding::get_node);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "node", PROPERTY_HINT_RESOURCE_TYPE, "WeaverWebNode"), "set_node", "get_node");

	ClassDB::bind_method(D_METHOD("set_slot", "slot"), &WeaverResourceBinding::set_slot);
	ClassDB::bind_method(D_METHOD("get_slot"), &WeaverResourceBinding::get_slot);
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "slot"), "set_slot", "get_slot");

	ClassDB::bind_method(D_METHOD("set_resource", "resource"), &WeaverResourceBinding::set_resource);
	ClassDB::bind_method(D_METHOD("get_resource"), &WeaverResourceBinding::get_resource);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "resource", PROPERTY_HINT_RESOURCE_TYPE, "WeaverResource,WeaverSharedResource"), "set_resource", "get_resource");

	ClassDB::bind_method(D_METHOD("set_after", "after"), &WeaverResourceBinding::set_after);
	ClassDB::bind_method(D_METHOD("get_after"), &WeaverResourceBinding::get_after);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "after", PROPERTY_HINT_RESOURCE_TYPE, "WeaverWebNode"), "set_after", "get_after");
}


void WeaverSharedOutput::set_shared(const Ref<WeaverSharedResource> &p_shared)
{
	shared = p_shared;
	emit_changed();
}

void WeaverSharedOutput::set_resource(const Ref<WeaverResource> &p_resource)
{
	resource = p_resource;
	emit_changed();
}

void WeaverSharedOutput::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("set_shared", "shared"), &WeaverSharedOutput::set_shared);
	ClassDB::bind_method(D_METHOD("get_shared"), &WeaverSharedOutput::get_shared);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "shared", PROPERTY_HINT_RESOURCE_TYPE, "WeaverSharedResource"), "set_shared", "get_shared");

	ClassDB::bind_method(D_METHOD("set_resource", "resource"), &WeaverSharedOutput::set_resource);
	ClassDB::bind_method(D_METHOD("get_resource"), &WeaverSharedOutput::get_resource);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "resource", PROPERTY_HINT_RESOURCE_TYPE, "WeaverResource"), "set_resource", "get_resource");
}
