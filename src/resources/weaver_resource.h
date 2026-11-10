#pragma once

#include "core/io/resource.h"

#include "rendering/weaver_resource_handle.h"

class WeaverWebNode;

//
// The serialized side of the WeaverResources. The actual GPU objects are made by the nodes that create them and
// reach other nodes through injected handles (see rendering/weaver_resource_handle.h).
//
// - WeaverResource: the user-side Resource object. Represents a local resource of one lane (stored at WeaverSpider.resources).
//   Its kind (buffer or image) and shape (single or list) must match the slots it is bound to.
// - WeaverSharedResource: a resource shared between views (stored at WeaverWeb.shared_resources). The lanes of one view provide
//   it (see WeaverSharedOutput) and any later view can read or write it. It has no state of its own.
// - WeaverResourceBinding: binds a slot of a node to a resource. `after` is the node whose write the slot expects to see
//   (null: as created, or as provided by the source view).
//

class WeaverResource : public Resource
{
	GDCLASS(WeaverResource, Resource);

public:
	void set_kind(WeaverResourceHandle::Type p_kind);
	WeaverResourceHandle::Type get_kind() const { return kind; }

	// Single (one buffer or image) or list (any number of them).
	void set_shape(WeaverResourceHandle::Shape p_shape);
	WeaverResourceHandle::Shape get_shape() const { return shape; }

protected:
	static void _bind_methods();

private:
	WeaverResourceHandle::Type kind = WeaverResourceHandle::TYPE_BUFFER;
	WeaverResourceHandle::Shape shape = WeaverResourceHandle::SHAPE_SINGLE;
};


class WeaverSharedResource : public Resource
{
	GDCLASS(WeaverSharedResource, Resource);

public:
	void set_kind(WeaverResourceHandle::Type p_kind);
	WeaverResourceHandle::Type get_kind() const { return kind; }

	// Single (one buffer or image) or list (any number of them).
	void set_shape(WeaverResourceHandle::Shape p_shape);
	WeaverResourceHandle::Shape get_shape() const { return shape; }

protected:
	static void _bind_methods();

private:
	WeaverResourceHandle::Type kind = WeaverResourceHandle::TYPE_BUFFER;
	WeaverResourceHandle::Shape shape = WeaverResourceHandle::SHAPE_SINGLE;
};


class WeaverResourceBinding : public Resource
{
	GDCLASS(WeaverResourceBinding, Resource);

public:
	void set_node(const Ref<WeaverWebNode> &p_node);
	Ref<WeaverWebNode> get_node() const;

	void set_slot(const StringName &p_slot);
	StringName get_slot() const { return slot; }

	// A WeaverResource of the lane or a WeaverSharedResource of the web.
	void set_resource(const Ref<Resource> &p_resource);
	Ref<Resource> get_resource() const { return resource; }

	void set_after(const Ref<WeaverWebNode> &p_after);
	Ref<WeaverWebNode> get_after() const;

	// Assigns the type and shape of the bound resource, false when it is neither a WeaverResource nor a WeaverSharedResource.
	bool get_resource_type(WeaverResourceHandle::Type &r_type, WeaverResourceHandle::Shape &r_shape) const;

protected:
	static void _bind_methods();

private:
	Ref<Resource> node; // WeaverWebNode (kept as Resource so this header doesn't need weaver_web_node.h)
	StringName slot;
	Ref<Resource> resource;
	Ref<Resource> after;
};


class WeaverSharedOutput : public Resource
{
	GDCLASS(WeaverSharedOutput, Resource);

public:
	void set_shared(const Ref<WeaverSharedResource> &p_shared);
	Ref<WeaverSharedResource> get_shared() const { return shared; }

	void set_resource(const Ref<WeaverResource> &p_resource);
	Ref<WeaverResource> get_resource() const { return resource; }

protected:
	static void _bind_methods();

private:
	Ref<WeaverSharedResource> shared;
	Ref<WeaverResource> resource;
};
