#include "weaver_web_node.h"
#include "weaver_profiler.h"

#include "core/object/class_db.h"
#include "core/object/script_language.h"



void WeaverWebNode::set_enabled(bool p_enabled) {
	enabled = p_enabled;
	emit_changed();
}

bool WeaverWebNode::get_enabled() const {
	return enabled;
}

void WeaverWebNode::set_stage(Stage p_stage) {
	ERR_FAIL_INDEX(p_stage, MAX);
	stage = p_stage;
	emit_changed();
}

WeaverWebNode::Stage WeaverWebNode::get_stage() const {
	return stage;
}

void WeaverWebNode::set_access_resolved_color(bool p_enabled) {
	access_resolved_color = p_enabled;
	emit_changed();
}

bool WeaverWebNode::get_access_resolved_color() const {
	return access_resolved_color;
}

void WeaverWebNode::set_access_resolved_depth(bool p_enabled) {
	access_resolved_depth = p_enabled;
	emit_changed();
}

bool WeaverWebNode::get_access_resolved_depth() const {
	return access_resolved_depth;
}

void WeaverWebNode::set_needs_motion_vectors(bool p_enabled) {
	needs_motion_vectors = p_enabled;
	emit_changed();
}

bool WeaverWebNode::get_needs_motion_vectors() const {
	return needs_motion_vectors;
}

void WeaverWebNode::set_needs_normal_roughness(bool p_enabled) {
	needs_normal_roughness = p_enabled;
	emit_changed();
}

bool WeaverWebNode::get_needs_normal_roughness() const {
	return needs_normal_roughness;
}

void WeaverWebNode::set_needs_separate_specular(bool p_enabled) {
	needs_separate_specular = p_enabled;
	emit_changed();
}

bool WeaverWebNode::get_needs_separate_specular() const {
	return needs_separate_specular;
}


// GDVIRTUAL_CALL returns false when no script or extension implements the method, then the native hook runs.
void WeaverWebNode::render(int p_stage, const RenderData *p_render_data) {
	// This lane renders this frame: the shared resources it provides point at its resource instances, for the views after it.
	for (const SharedAlias &alias : shared_aliases) {
		alias.shared->alias = alias.local;
	}

	if (!_check_slots()) return;

	if (!GDVIRTUAL_CALL(_render, p_stage, p_render_data)) {
		_render_native(p_stage, p_render_data);
	}

	// Creators may publish in their setup or render methods. Here we report what was never published after the first render.
	if (first_render) {
		first_render = false;
		_report_unpublished_creates();
	}
}

void WeaverWebNode::setup() {
	if (!GDVIRTUAL_CALL(_setup)) {
		_setup_native();
	}
}

void WeaverWebNode::cleanup() {
	if (!GDVIRTUAL_CALL(_cleanup)) {
		_cleanup_native();
	}
}

void WeaverWebNode::begin_capture(const String &p_name) {
	WeaverProfiler::begin_capture(p_name);
}

void WeaverWebNode::end_capture() {
	WeaverProfiler::end_capture();
}

Ref<WeaverRenderContext> WeaverWebNode::get_render_context() {
	if (render_context.is_null()) {
		render_context.instantiate();
	}
	return render_context;
}

void WeaverWebNode::free_render_context() {
	if (render_context.is_valid()) {
		render_context->free_resources();
		render_context.unref();
	}
}


//
// Resource slots
//
String WeaverWebNode::get_display_name() const {
	if (!get_name().is_empty()) {
		return get_name();
	}

	const Ref<Script> script = get_script();
	if (script.is_valid() && !script->get_global_name().is_empty()) {
		return script->get_global_name();
	}

	return get_class();
}

void WeaverWebNode::collect_resource_slots(LocalVector<WeaverSlotInfo> &r_slots, PackedStringArray *r_errors) const {
	WeaverSlotRegistry registry;
	// The registry only takes member addresses, it doesn't modify the node.
	const_cast<WeaverWebNode *>(this)->_declare_slots_native(registry);

	HashSet<StringName> names;
	for (const WeaverSlotInfo &slot : registry.slots) {
		if (names.has(slot.name)) {
			if (r_errors) r_errors->push_back(vformat("%s declares the native slot \"%s\" twice.", get_display_name(), slot.name));
			continue;
		}
		// The runtime creates handles by class name: an unregistered or abstract handle class can't be a slot.
		if (!ClassDB::can_instantiate(slot.handle_class)) {
			if (r_errors) r_errors->push_back(vformat("%s: the native slot \"%s\" uses %s, which is not a registered, instantiable handle class.", get_display_name(), slot.name, slot.handle_class));
			continue;
		}
		names.insert(slot.name);
		r_slots.push_back(slot);
	}

	const Ref<Script> script = get_script();
	if (script.is_null()) {
		return;
	}

	List<PropertyInfo> properties;
	script->get_script_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (!(property.usage & PROPERTY_USAGE_SCRIPT_VARIABLE) || property.type != Variant::OBJECT || property.class_name == StringName()) {
			continue;
		}

		WeaverSlotInfo slot;
		if (!WeaverResourceHandle::slot_type_of(property.class_name, slot.access, slot.type, slot.shape)) {
			if (ClassDB::is_parent_class(property.class_name, "WeaverResourceHandle") && r_errors) {
				r_errors->push_back(vformat("%s: the member \"%s\" is typed %s, which can't be a slot. Use Weaver{Buffer,Image}[List]{Read,Write,Create}.", get_display_name(), property.name, property.class_name));
			}
			continue;
		}
		if (names.has(property.name)) {
			if (r_errors) r_errors->push_back(vformat("%s: the slot \"%s\" is declared twice (natively and in the script).", get_display_name(), property.name));
			continue;
		}

		names.insert(property.name);
		slot.name = property.name;
		slot.handle_class = property.class_name;
		r_slots.push_back(slot);
	}
}

TypedArray<Dictionary> WeaverWebNode::get_resource_slots() const {
	LocalVector<WeaverSlotInfo> slots;
	collect_resource_slots(slots);

	TypedArray<Dictionary> result;
	for (const WeaverSlotInfo &slot : slots) {
		Dictionary entry;
		entry["name"] = slot.name;
		entry["access"] = slot.access;
		entry["type"] = slot.type;
		entry["shape"] = slot.shape;
		entry["handle_class"] = slot.handle_class;
		result.push_back(entry);
	}
	return result;
}

Ref<WeaverResourceHandle> WeaverWebNode::get_slot_handle(const StringName &p_name) const {
	const Ref<WeaverResourceHandle> *handle = slot_handles.getptr(p_name);
	return handle != nullptr ? *handle : Ref<WeaverResourceHandle>();
}

void WeaverWebNode::_inject_slot(const WeaverSlotInfo &p_slot, const Ref<WeaverResourceHandle> &p_handle, bool p_has_dependents) {
	if (p_slot.assign != nullptr) {
		p_slot.assign(p_slot.member, p_handle);
	} else {
		set(p_slot.name, p_handle);
	}

	slot_handles[p_slot.name] = p_handle;
	if (p_slot.access == WeaverResourceHandle::ACCESS_CREATE) {
		if (p_has_dependents) creates_with_dependents.insert(p_slot.name);
	} else {
		input_slots.push_back(p_slot.name);
	}
}

void WeaverWebNode::_mark_slot_unbound(const WeaverSlotInfo &p_slot) {
	unbound_slots.push_back(p_slot.name);
}

void WeaverWebNode::_add_shared_alias(const Ref<WeaverResourceInstance> &p_shared, const Ref<WeaverResourceInstance> &p_local) {
	shared_aliases.push_back({ p_shared, p_local });
}

void WeaverWebNode::_clear_slots() {
	for (const SharedAlias &alias : shared_aliases) {
		if (alias.shared->alias == alias.local) {
			alias.shared->alias.unref();
		}
	}

	shared_aliases.clear();
	// What this node created is freed with its render context: the handles bound to it must not see the RIDs anymore.
	for (const KeyValue<StringName, Ref<WeaverResourceHandle>> &E : slot_handles) {
		const Ref<WeaverResourceInstance> &resource_instance = E.value->_get_resource_instance();
		if (resource_instance.is_valid() && !input_slots.has(E.key)) {
			// A create slot.
			resource_instance->clear();
		}
	}
	slot_handles.clear();
	input_slots.clear();
	unbound_slots.clear();
	creates_with_dependents.clear();
}

void WeaverWebNode::_report_once(const String &p_message, bool p_error) {
	if (reported.has(p_message)) {
		return;
	}

	reported.insert(p_message);
	if (p_error) {
		ERR_PRINT(p_message);
	} else {
		WARN_PRINT(p_message);
	}
}

// Render thread, after the first render that ran the node's hook: one message per create slot it hasn't published, in
// its setup or in that render. An error when other nodes read the slot (they are skipped), a warning otherwise.
void WeaverWebNode::_report_unpublished_creates() {
	for (const KeyValue<StringName, Ref<WeaverResourceHandle>> &E : slot_handles) {
		const Ref<WeaverResourceInstance> &resource_instance = E.value->_get_resource_instance();
		if (input_slots.has(E.key) || resource_instance->published) continue;

		if (creates_with_dependents.has(E.key)) {
			_report_once(vformat("%s never published its create slot \"%s\" (resource %s): the nodes using it are skipped.", get_display_name(), E.key, resource_instance->name), true);
		} else {
			_report_once(vformat("%s never published its create slot \"%s\".", get_display_name(), E.key), false);
		}
	}
}

// Called on the render thread before the hook. Returns false (with one message per problem) when an input is not available: the node is
// skipped this frame. Create slots are checked after the first render instead.
bool WeaverWebNode::_check_slots() {
	if (slot_handles.is_empty() && unbound_slots.is_empty()) {
		return true;
	}

	bool ready = true;
	for (const StringName &slot_name : unbound_slots) {
		_report_once(vformat("%s is skipped: its slot \"%s\" is not bound to a resource in the web.", get_display_name(), slot_name), true);
		ready = false;
	}
	for (const StringName &slot_name : input_slots) {
		const Ref<WeaverResourceHandle> &handle = slot_handles[slot_name];
		const Ref<WeaverResourceInstance> &resource_instance = handle->_get_resource_instance();
		if (!resource_instance->validated.load()) {
			_report_once(vformat("%s is skipped: the viewport of the view that provides %s renders after this one (see the WeaverViewAnchor warnings).", get_display_name(), resource_instance->name), true);
			ready = false;
		} else if (!handle->is_valid()) {
			_report_once(vformat("%s is skipped: the resource %s of its slot \"%s\" is not available (%s).", get_display_name(), resource_instance->name, slot_name,
					resource_instance->shared ? "no lane of its source view has published it" : "its creator has not published it"), true);
			ready = false;
		}
	}
	return ready;
}


void WeaverWebNode::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &WeaverWebNode::set_enabled);
	ClassDB::bind_method(D_METHOD("get_enabled"), &WeaverWebNode::get_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "get_enabled");

	ClassDB::bind_method(D_METHOD("set_stage", "stage"), &WeaverWebNode::set_stage);
	ClassDB::bind_method(D_METHOD("get_stage"), &WeaverWebNode::get_stage);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "stage", PROPERTY_HINT_ENUM, "Pre Opaque,Post Opaque,Post Sky,Pre Transparent,Post Transparent"), "set_stage", "get_stage");

	ClassDB::bind_method(D_METHOD("set_access_resolved_color", "enable"), &WeaverWebNode::set_access_resolved_color);
	ClassDB::bind_method(D_METHOD("get_access_resolved_color"), &WeaverWebNode::get_access_resolved_color);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "access_resolved_color"), "set_access_resolved_color", "get_access_resolved_color");

	ClassDB::bind_method(D_METHOD("set_access_resolved_depth", "enable"), &WeaverWebNode::set_access_resolved_depth);
	ClassDB::bind_method(D_METHOD("get_access_resolved_depth"), &WeaverWebNode::get_access_resolved_depth);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "access_resolved_depth"), "set_access_resolved_depth", "get_access_resolved_depth");

	ClassDB::bind_method(D_METHOD("set_needs_motion_vectors", "enable"), &WeaverWebNode::set_needs_motion_vectors);
	ClassDB::bind_method(D_METHOD("get_needs_motion_vectors"), &WeaverWebNode::get_needs_motion_vectors);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "needs_motion_vectors"), "set_needs_motion_vectors", "get_needs_motion_vectors");

	ClassDB::bind_method(D_METHOD("set_needs_normal_roughness", "enable"), &WeaverWebNode::set_needs_normal_roughness);
	ClassDB::bind_method(D_METHOD("get_needs_normal_roughness"), &WeaverWebNode::get_needs_normal_roughness);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "needs_normal_roughness"), "set_needs_normal_roughness", "get_needs_normal_roughness");

	ClassDB::bind_method(D_METHOD("set_needs_separate_specular", "enable"), &WeaverWebNode::set_needs_separate_specular);
	ClassDB::bind_method(D_METHOD("get_needs_separate_specular"), &WeaverWebNode::get_needs_separate_specular);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "needs_separate_specular"), "set_needs_separate_specular", "get_needs_separate_specular");

	ClassDB::bind_method(D_METHOD("begin_capture", "name"), &WeaverWebNode::begin_capture);
	ClassDB::bind_method(D_METHOD("end_capture"), &WeaverWebNode::end_capture);

	ClassDB::bind_method(D_METHOD("get_render_context"), &WeaverWebNode::get_render_context);

	ClassDB::bind_method(D_METHOD("get_resource_slots"), &WeaverWebNode::get_resource_slots);
	ClassDB::bind_method(D_METHOD("get_slot_handle", "name"), &WeaverWebNode::get_slot_handle);

	GDVIRTUAL_BIND(_render, "stage", "render_data");
	GDVIRTUAL_BIND(_setup);
	GDVIRTUAL_BIND(_cleanup);

	BIND_ENUM_CONSTANT(PRE_OPAQUE);
	BIND_ENUM_CONSTANT(POST_OPAQUE);
	BIND_ENUM_CONSTANT(POST_SKY);
	BIND_ENUM_CONSTANT(PRE_TRANSPARENT);
	BIND_ENUM_CONSTANT(POST_TRANSPARENT);
	BIND_ENUM_CONSTANT(MAX);
}
