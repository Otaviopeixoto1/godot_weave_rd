#pragma once

#include "weaver_view.h"
#include "weaver_resource.h"

#include "core/io/resource.h"
#include "core/variant/typed_array.h"
#include "core/object/object.h"
#include "core/object/class_db.h"



class WeaverWeb : public Resource
{
	GDCLASS(WeaverWeb, Resource);

protected:
	static void _bind_methods();
public:
	WeaverWeb() = default;
	virtual ~WeaverWeb() = default;

	void set_weaver_views(const TypedArray<WeaverView> &p_weaver_compositors);
	TypedArray<WeaverView> get_weaver_views() const;

	void set_shared_resources(const TypedArray<WeaverSharedResource> &p_shared_resources);
	TypedArray<WeaverSharedResource> get_shared_resources() const;
	const LocalVector<Ref<WeaverSharedResource>> &get_shared_resource_list() const { return shared_resources; }
	const LocalVector<Ref<WeaverView>> &get_view_list() const { return weaver_views; }

	// Checks the description for problems that would stop it from binding to a scene and the resource bindings of every
	// frame path (see the resource checks at the top of weaver_web.cpp).
	// Returns an Array of Dictionary containing: { "severity": "error"|"warning", "message": String, "view": int, "lane": int } (-1 when not specific).
	// "lane" is the WeaverSpider index in the view.
	// Resource issues also have "node" (index in the lane's weaver_nodes, -1 when not specific), "slot" (StringName) and
	// "path" (a PackedInt32Array: the lane of each view, empty when the issue doesn't depend on the frame path).
	Array validate() const;

	// The version every bound slot sees on one frame path (p_path: one lane index per view, -1 for a view with no lane).
	// Array of Dictionary { view, lane, node, slot, resource, shared: bool, access, version_in, version_out }.
	// version_in is the version the slot reads (0 for a create), version_out the one it leaves.
	Array get_resource_versions(const PackedInt32Array &p_path) const;

private:
	LocalVector<Ref<WeaverView>> weaver_views; // One WeaverView per viewport... The default one is ALWAYS at element 0...
	LocalVector<Ref<WeaverSharedResource>> shared_resources;
};
