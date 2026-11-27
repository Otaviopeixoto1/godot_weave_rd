#pragma once

#include "scene/resources/compositor.h"
#include "core/io/resource.h"
#include "core/object/gdvirtual.gen.h"
#include "servers/rendering/storage/render_data.h"

#include "rendering/weaver_render_context.h"
#include "rendering/weaver_resource_handle.h"

#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"



// A type-erased resource slot of a WeaverWebNode. Script slots are members typed with a handle class; 
struct WeaverSlotInfo
{
	StringName name;
	WeaverResourceHandle::Access access = WeaverResourceHandle::ACCESS_READ;
	WeaverResourceHandle::Type type = WeaverResourceHandle::TYPE_BUFFER;
	WeaverResourceHandle::Shape shape = WeaverResourceHandle::SHAPE_SINGLE;
	StringName handle_class; // WeaverBufferRead, WeaverImageListCreate...

	//
	// Native slots:
	// 
	// native slots come from _declare_slots_native() and point at a Ref<> member of the node.
	void *member = nullptr;
	//assigns the injected handle to the member.
	void (*assign)(void *p_member, const Ref<WeaverResourceHandle> &p_handle) = nullptr;
};

// API Passed to WeaverWebNode::_declare_slots_native().
//
// EXAMAPLE NATIVE USAGE:
//		// Members
//		Ref<WeaverImageRead> depth;
//		Ref<WeaverBufferCreate> table;
//
//		void _declare_slots_native(WeaverSlotRegistry &d) override {
//			d.add_slot("depth", &depth);
//			d.add_slot("table", &table);
//		}
class WeaverSlotRegistry
{
public:
	template <typename T>
	void add_slot(const StringName &p_name, Ref<T> *p_member)
	{
		static_assert(std::is_base_of_v<WeaverResourceHandle, T>, "A slot member must be a Ref of a Weaver handle class.");
		WeaverSlotInfo info;
		info.name = p_name;
		info.access = T::SLOT_ACCESS;
		info.type = T::SLOT_TYPE;
		info.shape = T::SLOT_SHAPE;
		info.handle_class = T::get_class_static();
		info.member = p_member;
		info.assign = [](void *p_target, const Ref<WeaverResourceHandle> &p_handle) { *static_cast<Ref<T> *>(p_target) = p_handle; };
		slots.push_back(info);
	}

	LocalVector<WeaverSlotInfo> slots;
};


//
// WeaverWebNode: A pass inside a Stage in a WeaverSpider. This is only a description the actual CompositorEffect
// is created directly through the RenderingServer.
//
// Per-camera state lives in a duplicate() of the node made by the runtime. This is so that members set inside setup() are never
// shared, each scene has its own copy.
//
// IMPORTANT: render(), setup() and cleanup() all still run on the RENDER THREAD. Don't touch the scene tree !
// (The inspector properties are written on the main thread)
//
// Overriding, from the most derived implementation down:
// -GDScript: override _render, _setup, _cleanup
// -C++: override the protected _render_native, _setup_native, _cleanup_native.
// When a script or extension overrides a hook, the native implementation is NOT CALLED for that hook.
//
// Resource Slots: every script member typed with a Weaver{Buffer,Image}[List]{Read,Write,Create} handle is a slot
// named after a member (only in GDScript. In c++ these have to be manually declared with _declare_slots_native).
// The runtime injects a handle into each slot. read handle.rid during _render() (never cache RIDs !!!)
//
class WeaverWebNode : public Resource
{
	GDCLASS(WeaverWebNode, Resource);

protected:

	static void _bind_methods();

	//
	// Native override hooks
	//
	virtual void _render_native(int p_stage, const RenderData *p_render_data) {}
	virtual void _setup_native() {}
	virtual void _cleanup_native() {}
	virtual void _declare_slots_native(WeaverSlotRegistry &p_registry) {}

	GDVIRTUAL2(_render, int, const RenderData *)
	GDVIRTUAL0(_setup)
	GDVIRTUAL0(_cleanup)

public:
	enum Stage {
		PRE_OPAQUE = CompositorEffect::EFFECT_CALLBACK_TYPE_PRE_OPAQUE,
		POST_OPAQUE = CompositorEffect::EFFECT_CALLBACK_TYPE_POST_OPAQUE,
		POST_SKY = CompositorEffect::EFFECT_CALLBACK_TYPE_POST_SKY,
		PRE_TRANSPARENT = CompositorEffect::EFFECT_CALLBACK_TYPE_PRE_TRANSPARENT,
		POST_TRANSPARENT = CompositorEffect::EFFECT_CALLBACK_TYPE_POST_TRANSPARENT,
		MAX = CompositorEffect::EFFECT_CALLBACK_TYPE_MAX,
	};

	WeaverWebNode() = default;
	virtual ~WeaverWebNode() = default;

	void set_enabled(bool p_enabled);
	bool get_enabled() const;

	void set_stage(Stage p_stage);
	Stage get_stage() const;

	void set_access_resolved_color(bool p_enabled);
	bool get_access_resolved_color() const;

	void set_access_resolved_depth(bool p_enabled);
	bool get_access_resolved_depth() const;

	void set_needs_motion_vectors(bool p_enabled);
	bool get_needs_motion_vectors() const;

	void set_needs_normal_roughness(bool p_enabled);
	bool get_needs_normal_roughness() const;

	void set_needs_separate_specular(bool p_enabled);
	bool get_needs_separate_specular() const;

	// Entry points used by the runtime (render thread). Not virtual: override the hooks above instead.
	void render(int p_stage, const RenderData *p_render_data);
	void setup();
	void cleanup();

	// Marks a section of _render() to measure in the profiler. Sections cant be nested and must stay outside compute and draw lists.
	void begin_capture(const String &p_name);
	void end_capture();

	Ref<WeaverRenderContext> get_render_context();
	void free_render_context();

	// Fills the given list of WeaverSlotInfo. Native slots first then the GDScript slots (works on non-@tool scripts in the editor).
	void collect_resource_slots(LocalVector<WeaverSlotInfo> &r_slots, PackedStringArray *r_errors = nullptr) const;

	// Returns Array of Dictionary containing slot data: { name: StringName, access: WeaverResourceHandle.Access, type: WeaverResourceHandle.Type, handle_class: StringName }.
	TypedArray<Dictionary> get_resource_slots() const;

	// The handle injected into a slot. Returns null when the slot is not bound or on a description that the runtime didn't copy.
	Ref<WeaverResourceHandle> get_slot_handle(const StringName &p_name) const;
	String get_display_name() const;

	// Runtime calls (called from WeaverSpiderInstance).
	void _inject_slot(const WeaverSlotInfo &p_slot, const Ref<WeaverResourceHandle> &p_handle, bool p_has_dependents);
	void _mark_slot_unbound(const WeaverSlotInfo &p_slot);

	// Assigns a local WeaverResourceInstance as the shared resource of a lane.
	// Each View declares shared resources which Must be assigned to by every other lane in the view. Since the active may change at runtime this must be called to set which shared resource
	// is actually being used. Must be called while this node lane (WeaverSpider) renders, "p_shared" then resolves to "p_local" (the lane provides it to later views).
	void _add_shared_alias(const Ref<WeaverResourceInstance> &p_shared, const Ref<WeaverResourceInstance> &p_local);

	// Unbinds the handles and stops shared resources from pointing at this lane.
	void _clear_slots();

private:
	struct SharedAlias
	{
		Ref<WeaverResourceInstance> shared;
		Ref<WeaverResourceInstance> local;
	};

	Ref<WeaverRenderContext> render_context;

	HashMap<StringName, Ref<WeaverResourceHandle>> slot_handles;
	LocalVector<StringName> input_slots; // Read and Write slots, checked before each render.
	LocalVector<StringName> unbound_slots;
	HashSet<StringName> creates_with_dependents;
	LocalVector<SharedAlias> shared_aliases;
	HashSet<String> reported; // Runtime messages that were already printed.
	bool first_render = true; // Until the first render that ran the hook.

	bool _check_slots();
	void _report_unpublished_creates();
	void _report_once(const String &p_message, bool p_error);

	bool enabled = true;
	bool access_resolved_color = false;
	bool access_resolved_depth = false;
	bool needs_motion_vectors = false;
	bool needs_normal_roughness = false;
	bool needs_separate_specular = false;

	Stage stage = POST_TRANSPARENT;
};

VARIANT_ENUM_CAST(WeaverWebNode::Stage);
