#include "weaver_web.h"

#include "core/object/object.h"
#include "core/object/class_db.h"
#include "core/object/callable_mp.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/sort_array.h"


//
// Resource checks of validate() and get_resource_versions() (T-025): slots, bindings, creators and shared resources, then
// the versions seen by every slot, walking views in web order, then stages, then node order. The resources of a lane are
// walked once per lane (they only depend on that lane), shared resources once per frame path (one lane per view).
//
static constexpr int MAX_FRAME_PATHS = 1024;

namespace {

struct NodeEntry
{
	const WeaverWebNode *node = nullptr;
	int index = -1; // In the lane's weaver_nodes.
	int stage = 0;
	LocalVector<WeaverSlotInfo> slots;
};

struct LaneData
{
	int view = -1;
	int lane = -1;
	Ref<WeaverSpider> spider;
	LocalVector<NodeEntry> order; // Execution order: stage, then index.
	HashSet<const WeaverResource *> resources;
};

struct NodeOrder
{
	bool operator()(const NodeEntry &p_a, const NodeEntry &p_b) const
	{
		return p_a.stage != p_b.stage ? p_a.stage < p_b.stage : p_a.index < p_b.index;
	}
};

struct State
{
	int version = 0;
	const WeaverWebNode *producer = nullptr; // null: as created (lane) or as provided (shared).
	bool exists = false;
};

struct Context
{
	const WeaverWeb *web = nullptr;
	LocalVector<LocalVector<LaneData>> views; // [view][lane]
	HashSet<const WeaverSharedResource *> shared;
	Array *issues = nullptr; // Null: collect versions only.
	HashSet<String> seen; // Severity + message, so an issue found on several frame paths is listed once.
	Array *records = nullptr;
};

} // namespace


static String _resource_name(const Resource *p_resource)
{
	if (p_resource == nullptr) return "<none>";
	return p_resource->get_name().is_empty() ? String("<unnamed>") : p_resource->get_name();
}

// "a buffer", "an image list"...
static String _kind_phrase(WeaverResourceHandle::Type p_type, WeaverResourceHandle::Shape p_shape)
{
	return (p_type == WeaverResourceHandle::TYPE_BUFFER ? "a " : "an ") + WeaverResourceHandle::type_name(p_type, p_shape);
}

static String _lane_label(const LaneData &p_lane)
{
	const Ref<WeaverCameraSlot> slot = p_lane.spider->get_slot();
	const String name = slot.is_valid() && !slot->get_name().is_empty() ? slot->get_name() : String("no slot");
	return vformat("View %d, lane %d (%s)", p_lane.view, p_lane.lane, name);
}

static String _producer_name(const WeaverWebNode *p_producer, bool p_shared)
{
	if (p_producer == nullptr) return p_shared ? "its source view" : "its creator";
	return p_producer->get_display_name();
}

// Describes the newest version, for stale binding messages.
static String _newest(const State &p_state, bool p_shared)
{
	if (p_state.producer == nullptr)
	{
		return vformat("the newest version is the one %s (v%d)", p_shared ? "its source view provided" : "its creator made", p_state.version);
	}

	return vformat("%s wrote over it (v%d), so that version is gone", p_state.producer->get_display_name(), p_state.version);
}

// Adds an issue into the Context. These are used by UI and runtime error messages
static void _issue(Context &p_ctx, const String &p_severity, const String &p_message, int p_view, int p_lane, int p_node = -1, const StringName &p_slot = StringName(), const PackedInt32Array &p_path = PackedInt32Array())
{
	if (p_ctx.issues == nullptr) return;

	const String key = p_severity + p_message;
	if (p_ctx.seen.has(key)) return;

	p_ctx.seen.insert(key);

	Dictionary issue;
	issue["severity"] = p_severity;
	issue["message"] = p_message;
	issue["view"] = p_view;
	issue["lane"] = p_lane;
	issue["node"] = p_node;
	issue["slot"] = p_slot;
	issue["path"] = p_path;
	p_ctx.issues->push_back(issue);
}

static void _record(Context &p_ctx, const LaneData &p_lane, const NodeEntry &p_entry, const WeaverSlotInfo &p_slot, const Ref<Resource> &p_resource, bool p_shared, int p_in, int p_out)
{
	if (p_ctx.records == nullptr) return;
	Dictionary record;
	record["view"] = p_lane.view;
	record["lane"] = p_lane.lane;
	record["node"] = p_entry.index;
	record["slot"] = p_slot.name;
	record["resource"] = p_resource;
	record["shared"] = p_shared;
	record["access"] = p_slot.access;
	record["version_in"] = p_in;
	record["version_out"] = p_out;
	p_ctx.records->push_back(record);
}


static void _gather(Context &p_ctx)
{
	for (const Ref<WeaverSharedResource> &shared : p_ctx.web->get_shared_resource_list())
	{
		if (shared.is_valid()) p_ctx.shared.insert(shared.ptr());
	}

	const LocalVector<Ref<WeaverView>> &views = p_ctx.web->get_view_list();
	p_ctx.views.resize(views.size());
	for (uint32_t v = 0; v < views.size(); v++)
	{
		if (views[v].is_null()) continue;

		const TypedArray<WeaverSpider> spiders = views[v]->get_weaver_spiders();
		for (int l = 0; l < spiders.size(); l++)
		{
			LaneData lane;
			lane.view = v;
			lane.lane = l;
			lane.spider = spiders[l];
			if (lane.spider.is_valid())
			{
				const TypedArray<Resource> nodes = lane.spider->get_weaver_nodes();
				for (int n = 0; n < nodes.size(); n++)
				{
					const Ref<Resource> resource = nodes[n]; // The spider keeps it alive.
					const WeaverWebNode *node = Object::cast_to<WeaverWebNode>(resource.ptr());
					if (node == nullptr) continue;

					NodeEntry entry;
					entry.node = node;
					entry.index = n;
					entry.stage = node->get_stage();
					PackedStringArray errors;
					node->collect_resource_slots(entry.slots, &errors);
					for (const String &error : errors)
					{
						_issue(p_ctx, "error", vformat("%s: %s", _lane_label(lane), error), v, l, n);
					}
					lane.order.push_back(entry);
				}
				lane.order.sort_custom<NodeOrder>();
				for (const Ref<WeaverResource> &resource : lane.spider->get_resource_list())
				{
					if (resource.is_valid()) lane.resources.insert(resource.ptr());
				}
			}
			p_ctx.views[v].push_back(lane);
		}
	}
}

static const NodeEntry *_find_entry(const LaneData &p_lane, const WeaverWebNode *p_node)
{
	for (const NodeEntry &entry : p_lane.order)
	{
		if (entry.node == p_node) return &entry;
	}
	return nullptr;
}

static const WeaverSlotInfo *_find_slot(const NodeEntry &p_entry, const StringName &p_name)
{
	for (const WeaverSlotInfo &slot : p_entry.slots)
	{
		if (slot.name == p_name) return &slot;
	}
	return nullptr;
}

// A binding that passed the static checks (bound resource of the right type and shape, in this lane or in the web).
static bool _usable(const LaneData &p_lane, const Context &p_ctx, const Ref<WeaverResourceBinding> &p_binding, const WeaverSlotInfo &p_slot)
{
	WeaverResourceHandle::Type type;
	WeaverResourceHandle::Shape shape;
	if (p_binding.is_null() || !p_binding->get_resource_type(type, shape) || type != p_slot.type || shape != p_slot.shape) return false;

	const Resource *resource = p_binding->get_resource().ptr();
	if (const WeaverResource *local = Object::cast_to<WeaverResource>(resource))
	{
		return p_lane.resources.has(local);
	}

	const WeaverSharedResource *shared = Object::cast_to<WeaverSharedResource>(resource);
	return shared != nullptr && p_ctx.shared.has(shared) && p_slot.access != WeaverResourceHandle::ACCESS_CREATE;
}


//
// Static checks (no frame path)
//
static void _check_lane(Context &p_ctx, const LaneData &p_lane)
{
	if (p_lane.spider.is_null()) return;

	const String label = _lane_label(p_lane);
	const int v = p_lane.view;
	const int l = p_lane.lane;

	// Resource names.
	HashSet<String> names;
	for (const Ref<WeaverResource> &resource : p_lane.spider->get_resource_list())
	{
		if (resource.is_null()) continue;

		const String name = _resource_name(resource.ptr());
		if (names.has(name)) _issue(p_ctx, "error", vformat("%s: two resources are named %s.", label, name), v, l);
		names.insert(name);
	}

	// Bindings.
	HashMap<const WeaverResource *, LocalVector<const WeaverWebNode *>> creators;
	HashMap<const WeaverResource *, int> uses;
	HashSet<String> bound; // node pointer + slot
	for (const Ref<WeaverResourceBinding> &binding : p_lane.spider->get_binding_list())
	{
		if (binding.is_null()) continue;

		const WeaverWebNode *node = binding->get_node().ptr();
		const NodeEntry *entry = node != nullptr ? _find_entry(p_lane, node) : nullptr;
		if (entry == nullptr)
		{
			_issue(p_ctx, "error", vformat("%s: a binding of the slot \"%s\" is for a node that is not in this lane.", label, binding->get_slot()), v, l, -1, binding->get_slot());
			continue;
		}

		const String where = vformat("%s: %s.%s", label, node->get_display_name(), binding->get_slot());
		const WeaverSlotInfo *slot = _find_slot(*entry, binding->get_slot());
		if (slot == nullptr)
		{
			_issue(p_ctx, "error", vformat("%s is bound, but %s has no such slot.", where, node->get_display_name()), v, l, entry->index, binding->get_slot());
			continue;
		}

		const String key = itos(uint64_t(node)) + String(binding->get_slot());
		if (bound.has(key))
		{
			_issue(p_ctx, "error", vformat("%s is bound twice.", where), v, l, entry->index, slot->name);
			continue;
		}

		bound.insert(key);

		const Resource *resource = binding->get_resource().ptr();
		WeaverResourceHandle::Type type;
		WeaverResourceHandle::Shape shape;
		if (!binding->get_resource_type(type, shape))
		{
			_issue(p_ctx, "error", vformat("%s is bound to no resource.", where), v, l, entry->index, slot->name);
			continue;
		}
		if (type != slot->type || shape != slot->shape)
		{
			_issue(p_ctx, "error", vformat("%s is %s slot, but %s is %s.", where, _kind_phrase(slot->type, slot->shape), _resource_name(resource), _kind_phrase(type, shape)), v, l, entry->index, slot->name);
			continue;
		}

		if (const WeaverResource *local = Object::cast_to<WeaverResource>(resource))
		{
			if (!p_lane.resources.has(local))
			{
				_issue(p_ctx, "error", vformat("%s is bound to %s, which is not a resource of this lane.", where, _resource_name(local)), v, l, entry->index, slot->name);
				continue;
			}

			if (slot->access == WeaverResourceHandle::ACCESS_CREATE)
			{
				creators[local].push_back(node);
			}
			else
			{
				uses[local]++;
			}
		}
		else
		{
			const WeaverSharedResource *shared = Object::cast_to<WeaverSharedResource>(resource);
			if (!p_ctx.shared.has(shared))
			{
				_issue(p_ctx, "error", vformat("%s is bound to the shared resource %s, which is not in the web.", where, _resource_name(shared)), v, l, entry->index, slot->name);
			}
			else if (slot->access == WeaverResourceHandle::ACCESS_CREATE)
			{
				_issue(p_ctx, "error", vformat("%s is a create slot bound to the shared resource %s. Shared resources are provided by lane resources.", where,
						_resource_name(shared)), v, l, entry->index, slot->name);
			}
		}
	}

	// Slots without a binding, and one resource taken through two slots of one node.
	for (const NodeEntry &entry : p_lane.order)
	{
		HashMap<const Resource *, StringName> taken;
		for (const WeaverSlotInfo &slot : entry.slots)
		{
			const Ref<WeaverResourceBinding> binding = p_lane.spider->find_binding(entry.node, slot.name);
			const String where = vformat("%s: %s.%s", _lane_label(p_lane), entry.node->get_display_name(), slot.name);
			if (binding.is_null() || binding->get_resource().is_null())
			{
				if (slot.access == WeaverResourceHandle::ACCESS_CREATE)
				{
					_issue(p_ctx, "warning", vformat("%s (create) is not bound: nothing can use what it creates.", where), v, l, entry.index, slot.name);
				}
				else
				{
					_issue(p_ctx, "error", vformat("%s (%s) is not bound to a resource.", where, WeaverResourceHandle::access_name(slot.access)), v, l, entry.index, slot.name);
				}
				continue;
			}
			const Resource *resource = binding->get_resource().ptr();
			if (const StringName *other = taken.getptr(resource))
			{
				_issue(p_ctx, "error", vformat("%s and the slot \"%s\" both take %s. Use one slot (a write slot reads and writes).", where, *other,
						_resource_name(resource)), v, l, entry.index, slot.name);
			}
			taken[resource] = slot.name;
		}
	}

	// Provided to shared resources.
	HashSet<const WeaverSharedResource *> provided;
	for (const Ref<WeaverSharedOutput> &output : p_lane.spider->get_shared_output_list())
	{
		if (output.is_null()) continue;

		const WeaverSharedResource *shared = output->get_shared().ptr();
		const WeaverResource *local = output->get_resource().ptr();
		if (shared == nullptr || !p_ctx.shared.has(shared))
		{
			_issue(p_ctx, "error", vformat("%s provides %s to a shared resource that is not in the web.", label, _resource_name(local)), v, l);
			continue;
		}
		if (local == nullptr || !p_lane.resources.has(local))
		{
			_issue(p_ctx, "error", vformat("%s provides the shared resource %s from a resource that is not in this lane.", label, _resource_name(shared)), v, l);
			continue;
		}
		if (provided.has(shared))
		{
			_issue(p_ctx, "error", vformat("%s provides the shared resource %s twice.", label, _resource_name(shared)), v, l);
			continue;
		}

		provided.insert(shared);
		if (local->get_kind() != shared->get_kind() || local->get_shape() != shared->get_shape())
		{
			_issue(p_ctx, "error", vformat(
				"%s provides %s (%s) to the shared resource %s (%s).", label, _resource_name(local), _kind_phrase(local->get_kind(), local->get_shape()), _resource_name(shared), _kind_phrase(shared->get_kind(), shared->get_shape())), v, l);
		}
		uses[local]++;
	}

	// Creators.
	for (const Ref<WeaverResource> &resource : p_lane.spider->get_resource_list())
	{
		if (resource.is_null()) continue;

		const WeaverResource *local = resource.ptr();
		const LocalVector<const WeaverWebNode *> *made_by = creators.getptr(local);
		const int used = uses.has(local) ? uses[local] : 0;
		if (made_by == nullptr)
		{
			if (used > 0)
			{
				_issue(p_ctx, "error", vformat("%s: nothing creates %s (bind a create slot to it).", label, _resource_name(local)), v, l);
			}
			else
			{
				_issue(p_ctx, "warning", vformat("%s: the resource %s is not used.", label, _resource_name(local)), v, l);
			}
			continue;
		}
		if (made_by->size() > 1)
		{
			_issue(p_ctx, "error", vformat("%s: %s is created by %s and %s. A resource has one creator.", label, _resource_name(local),
					(*made_by)[0]->get_display_name(), (*made_by)[1]->get_display_name()), v, l);
		}
		else if (used == 0)
		{
			_issue(p_ctx, "warning", vformat("%s: %s creates %s, but nothing uses it.", label, (*made_by)[0]->get_display_name(), _resource_name(local)), v, l);
		}
	}
}

// Shared resources: one source view whose lanes all provide it, used only by later views.
static void _check_shared(Context &p_ctx)
{
	HashSet<String> names;
	for (const Ref<WeaverSharedResource> &shared : p_ctx.web->get_shared_resource_list())
	{
		if (shared.is_null()) continue;

		const String name = _resource_name(shared.ptr());
		if (names.has(name)) _issue(p_ctx, "error", vformat("Two shared resources are named %s.", name), -1, -1);

		names.insert(name);

		LocalVector<int> source_views;
		int first_use_view = -1;
		for (uint32_t v = 0; v < p_ctx.views.size(); v++)
		{
			LocalVector<int> providing;
			LocalVector<int> not_providing;
			for (const LaneData &lane : p_ctx.views[v])
			{
				if (lane.spider.is_null()) continue;

				bool provides = false;
				for (const Ref<WeaverSharedOutput> &output : lane.spider->get_shared_output_list())
				{
					if (output.is_valid() && output->get_shared() == shared) provides = true;
				}
				(provides ? providing : not_providing).push_back(lane.lane);
			}
			if (!providing.is_empty())
			{
				source_views.push_back(v);
				if (!not_providing.is_empty())
				{
					PackedStringArray lanes;
					for (int lane : not_providing) lanes.push_back(itos(lane));
					_issue(p_ctx, "error", vformat("View %d: lane %d provides the shared resource %s, so every lane of the view must provide one. Lanes %s don't.",
							v, providing[0], name, String(", ").join(lanes)), v, -1);
				}
			}

			for (const LaneData &lane : p_ctx.views[v])
			{
				if (lane.spider.is_null()) continue;

				for (const Ref<WeaverResourceBinding> &binding : lane.spider->get_binding_list())
				{
					if (binding.is_null() || binding->get_resource() != shared) continue;

					if (first_use_view < 0) first_use_view = v;
					if (!source_views.is_empty() && int(v) <= source_views[0])
					{
						_issue(p_ctx, "error", vformat("%s: the shared resource %s is used in the view that provides it. Only later views can use it.",
								_lane_label(lane), name), v, lane.lane, -1, binding->get_slot());
					}
					else if (source_views.is_empty())
					{
						_issue(p_ctx, "error", vformat("%s: the shared resource %s is used before any view provides it.", _lane_label(lane), name),
								v, lane.lane, -1, binding->get_slot());
					}
				}
			}
		}

		if (source_views.size() > 1)
		{
			_issue(p_ctx, "error", vformat("The shared resource %s is provided by views %d and %d. Only one view can provide it.", name, source_views[0], source_views[1]), source_views[1], -1);
		}
		if (source_views.is_empty() && first_use_view < 0)
		{
			_issue(p_ctx, "warning", vformat("The shared resource %s is not used.", name), -1, -1);
		}
		else if (!source_views.is_empty() && first_use_view < 0)
		{
			_issue(p_ctx, "warning", vformat("View %d provides the shared resource %s, but no later view uses it.", source_views[0], name), source_views[0], -1);
		}
	}
}


//
// Versions
//

// Walks the lane resources of one lane. r_end: the state of each lane resource at the end of the lane.
static void _walk_lane(Context &p_ctx, const LaneData &p_lane, HashMap<const WeaverResource *, State> &r_end)
{
	if (p_lane.spider.is_null()) return;

	for (const NodeEntry &entry : p_lane.order)
	{
		for (const WeaverSlotInfo &slot : entry.slots)
		{
			const Ref<WeaverResourceBinding> binding = p_lane.spider->find_binding(entry.node, slot.name);
			if (!_usable(p_lane, p_ctx, binding, slot)) continue;
			const WeaverResource *local = Object::cast_to<WeaverResource>(binding->get_resource().ptr());
			if (local == nullptr) continue; // Shared: walked per frame path.

			State &state = r_end[local];
			const String where = vformat("%s: %s.%s", _lane_label(p_lane), entry.node->get_display_name(), slot.name);
			if (slot.access == WeaverResourceHandle::ACCESS_CREATE)
			{
				if (state.exists) continue; // Second creator, reported by _check_lane.

				state.exists = true;
				state.version = 1;
				state.producer = nullptr;
				_record(p_ctx, p_lane, entry, slot, binding->get_resource(), false, 0, 1);
				continue;
			}
			if (!state.exists)
			{
				_issue(p_ctx, "error", vformat("%s uses %s before its creator runs.", where, _resource_name(local)), p_lane.view, p_lane.lane, entry.index, slot.name);
				continue;
			}
			const WeaverWebNode *after = binding->get_after().ptr();
			if (after != state.producer)
			{
				_issue(p_ctx, "error", vformat("%s expects %s as written by %s, but %s. Rebind it to the newest version.",
						where, _resource_name(local), _producer_name(after, false), _newest(state, false)),
						p_lane.view, p_lane.lane, entry.index, slot.name);
			}
			const int in = state.version;
			if (slot.access == WeaverResourceHandle::ACCESS_WRITE)
			{
				state.version++;
				state.producer = entry.node;
			}
			_record(p_ctx, p_lane, entry, slot, binding->get_resource(), false, in, state.version);
		}
	}
}

// Walks the shared resources along one frame path (p_path[v]: lane of view v, -1 for none).
static void _walk_shared(Context &p_ctx, const PackedInt32Array &p_path, const LocalVector<HashMap<const WeaverResource *, State>> &p_lane_ends,
		const LocalVector<int> &p_lane_index, bool p_name_path)
{
	HashMap<const WeaverSharedResource *, State> shared_state;
	for (uint32_t v = 0; v < p_ctx.views.size(); v++)
	{
		const int l = v < uint32_t(p_path.size()) ? p_path[v] : -1;
		if (l < 0 || l >= int(p_ctx.views[v].size())) continue;

		const LaneData &lane = p_ctx.views[v][l];
		if (lane.spider.is_null()) continue;

		for (const NodeEntry &entry : lane.order)
		{
			for (const WeaverSlotInfo &slot : entry.slots)
			{
				const Ref<WeaverResourceBinding> binding = lane.spider->find_binding(entry.node, slot.name);
				if (!_usable(lane, p_ctx, binding, slot)) continue;
				const WeaverSharedResource *shared = Object::cast_to<WeaverSharedResource>(binding->get_resource().ptr());
				if (shared == nullptr) continue;
				State *state = shared_state.getptr(shared);
				if (state == nullptr || !state->exists) continue; // Used before it is provided: reported by _check_shared.

				const WeaverWebNode *after = binding->get_after().ptr();
				if (after != state->producer)
				{
					_issue(p_ctx, "error", vformat("%s: %s.%s expects the shared resource %s as written by %s, but %s%s.",
							_lane_label(lane), entry.node->get_display_name(), slot.name, _resource_name(shared), _producer_name(after, true),
							_newest(*state, true), p_name_path ? vformat(" on the frame path %s", String(Variant(p_path))) : String()),
							v, l, entry.index, slot.name, p_name_path ? p_path : PackedInt32Array());
				}
				const int in = state->version;
				if (slot.access == WeaverResourceHandle::ACCESS_WRITE)
				{
					state->version++;
					state->producer = entry.node;
				}
				_record(p_ctx, lane, entry, slot, binding->get_resource(), true, in, state->version);
			}
		}

		// The lane provides its resources at the end of the view: the last version it left.
		const HashMap<const WeaverResource *, State> &end = p_lane_ends[p_lane_index[v] + l];
		for (const Ref<WeaverSharedOutput> &output : lane.spider->get_shared_output_list())
		{
			if (output.is_null() || output->get_shared().is_null() || !p_ctx.shared.has(output->get_shared().ptr())) continue;
			const State *local = end.getptr(output->get_resource().ptr());
			State provided;
			provided.exists = local != nullptr && local->exists;
			provided.version = provided.exists ? local->version : 0;
			shared_state[output->get_shared().ptr()] = provided;
		}
	}
}

static void _lane_ends(Context &p_ctx, LocalVector<HashMap<const WeaverResource *, State>> &r_ends, LocalVector<int> &r_lane_index)
{
	r_lane_index.resize(p_ctx.views.size());
	int count = 0;
	for (uint32_t v = 0; v < p_ctx.views.size(); v++)
	{
		r_lane_index[v] = count;
		count += p_ctx.views[v].size();
	}
	r_ends.resize(count);
	for (uint32_t v = 0; v < p_ctx.views.size(); v++)
	{
		for (const LaneData &lane : p_ctx.views[v])
		{
			_walk_lane(p_ctx, lane, r_ends[r_lane_index[v] + lane.lane]);
		}
	}
}


static void weaver_validate_resources(const WeaverWeb &p_web, Array &r_issues)
{
	Context ctx;
	ctx.web = &p_web;
	ctx.issues = &r_issues;
	_gather(ctx);

	for (const LocalVector<LaneData> &lanes : ctx.views)
	{
		for (const LaneData &lane : lanes) _check_lane(ctx, lane);
	}
	_check_shared(ctx);

	LocalVector<HashMap<const WeaverResource *, State>> ends;
	LocalVector<int> lane_index;
	_lane_ends(ctx, ends, lane_index);

	if (p_web.get_shared_resource_list().is_empty()) return;

	// Every frame path: one lane per view (views without lanes are skipped).
	int path_count = 1;
	for (const LocalVector<LaneData> &lanes : ctx.views)
	{
		path_count *= MAX(1, int(lanes.size()));
		if (path_count > MAX_FRAME_PATHS) break;
	}
	if (path_count > MAX_FRAME_PATHS)
	{
		_issue(ctx, "warning", vformat("The web has more than %d frame paths: only the first %d were checked for shared resources.", MAX_FRAME_PATHS, MAX_FRAME_PATHS), -1, -1);
		path_count = MAX_FRAME_PATHS;
	}

	PackedInt32Array path;
	path.resize(ctx.views.size());
	for (int p = 0; p < path_count; p++)
	{
		int rest = p;
		for (uint32_t v = 0; v < ctx.views.size(); v++)
		{
			const int lanes = ctx.views[v].size();
			path.write[v] = lanes > 0 ? rest % lanes : -1;
			rest = lanes > 0 ? rest / lanes : rest;
		}
		_walk_shared(ctx, path, ends, lane_index, path_count > 1);
	}
}

static Array weaver_resource_versions(const WeaverWeb &p_web, const PackedInt32Array &p_path)
{
	Array records;
	Context ctx;
	ctx.web = &p_web;
	ctx.records = &records;
	_gather(ctx);

	// Only the lanes of the path are recorded.
	LocalVector<HashMap<const WeaverResource *, State>> ends;
	LocalVector<int> lane_index;
	lane_index.resize(ctx.views.size());
	int count = 0;
	for (uint32_t v = 0; v < ctx.views.size(); v++)
	{
		lane_index[v] = count;
		count += ctx.views[v].size();
	}
	ends.resize(count);

	for (uint32_t v = 0; v < ctx.views.size(); v++)
	{
		const int l = v < uint32_t(p_path.size()) ? p_path[v] : -1;
		if (l >= 0 && l < int(ctx.views[v].size())) _walk_lane(ctx, ctx.views[v][l], ends[lane_index[v] + l]);
	}
	
	_walk_shared(ctx, p_path, ends, lane_index, false);
	return records;
}


//
// WeaverWeb
//
void WeaverWeb::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("set_weaver_views", "weaver_views"), &WeaverWeb::set_weaver_views);
	ClassDB::bind_method(D_METHOD("get_weaver_views"), &WeaverWeb::get_weaver_views);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "weaver_views", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("WeaverView")), "set_weaver_views", "get_weaver_views");

	ClassDB::bind_method(D_METHOD("set_shared_resources", "shared_resources"), &WeaverWeb::set_shared_resources);
	ClassDB::bind_method(D_METHOD("get_shared_resources"), &WeaverWeb::get_shared_resources);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "shared_resources", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("WeaverSharedResource")), "set_shared_resources", "get_shared_resources");

	ClassDB::bind_method(D_METHOD("validate"), &WeaverWeb::validate);
	ClassDB::bind_method(D_METHOD("get_resource_versions", "path"), &WeaverWeb::get_resource_versions);
}


void WeaverWeb::set_shared_resources(const TypedArray<WeaverSharedResource> &p_shared_resources)
{
	const Callable forward_changed = callable_mp((Resource *)this, &Resource::emit_changed);
	for (const Ref<WeaverSharedResource> &shared : shared_resources)
	{
		if (shared.is_valid()) shared->disconnect_changed(forward_changed);
	}
	shared_resources.clear();
	for (int i = 0; i < p_shared_resources.size(); i++)
	{
		const Ref<WeaverSharedResource> shared = p_shared_resources[i];
		shared_resources.push_back(shared);
		if (shared.is_valid()) shared->connect_changed(forward_changed, CONNECT_REFERENCE_COUNTED);
	}
	emit_changed();
}

TypedArray<WeaverSharedResource> WeaverWeb::get_shared_resources() const
{
	TypedArray<WeaverSharedResource> arr;
	for (const Ref<WeaverSharedResource> &shared : shared_resources)
	{
		arr.push_back(shared);
	}
	return arr;
}

Array WeaverWeb::get_resource_versions(const PackedInt32Array &p_path) const
{
	return weaver_resource_versions(*this, p_path);
}


void WeaverWeb::set_weaver_views(const TypedArray<WeaverView> &p_weaver_views)
{
	const Callable forward_changed = callable_mp((Resource *)this, &Resource::emit_changed);

	// Reference counted connections, so a view listed twice stays connected until its last entry is removed.
	for (const Ref<WeaverView> &weaver_view : weaver_views)
	{
		if (weaver_view.is_valid()) weaver_view->disconnect_changed(forward_changed);
	}
	weaver_views.clear();

	for (int i = 0; i < p_weaver_views.size(); i++)
	{
		Ref<WeaverView> weaver_view = p_weaver_views[i];
		weaver_views.push_back(weaver_view);

		if (weaver_view.is_valid()) weaver_view->connect_changed(forward_changed, CONNECT_REFERENCE_COUNTED);
	}

	emit_changed();
}

TypedArray<WeaverView> WeaverWeb::get_weaver_views() const
{
	TypedArray<WeaverView> arr;

	for (uint32_t i = 0; i < weaver_views.size(); i++)
	{
		arr.push_back(weaver_views[i]);
	}

	return arr;
}


static void _add_issue(Array &r_issues, const String &p_severity, const String &p_message, int p_view, int p_lane)
{
	Dictionary issue;
	issue["severity"] = p_severity;
	issue["message"] = p_message;
	issue["view"] = p_view;
	issue["lane"] = p_lane;
	r_issues.push_back(issue);
}

static String _lane_name(int p_view, int p_lane)
{
	return vformat("View %d, lane %d", p_view, p_lane);
}

Array WeaverWeb::validate() const
{
	Array issues;

	HashMap<const WeaverSlot *, int> view_slot_owner; // slot -> first view using it
	HashMap<const WeaverSpider *, Vector2i> spider_owner; // spider -> first (view, lane (WeaverSpider)) using it

	for (uint32_t v = 0; v < weaver_views.size(); v++)
	{
		const Ref<WeaverView> &view = weaver_views[v];
		if (view.is_null())
		{
			_add_issue(issues, "warning", vformat("View %d is empty.", v), v, -1);
			continue;
		}

		const Ref<WeaverViewSlot> view_slot = view->get_slot();
		if (view_slot.is_null())
		{
			_add_issue(issues, "error", vformat("View %d has no slot.", v), v, -1);
		}
		else
		{
			if (const int *first = view_slot_owner.getptr(view_slot.ptr()))
			{
				_add_issue(issues, "error", vformat("View %d uses the same slot as view %d.", v, *first), v, -1);
			}
			else
			{
				view_slot_owner.insert(view_slot.ptr(), v);
			}

			if (!view_slot->is_shareable())
			{
				_add_issue(issues, "warning", vformat("View %d's slot is not saved to its own file, so scenes cannot reference it.", v), v, -1);
			}
		}

		HashMap<const WeaverSlot *, int> camera_slot_owner; // slot -> first lane index (WeaverSpider) of this view using it
		const TypedArray<WeaverSpider> spiders = view->get_weaver_spiders();

		for (int l = 0; l < spiders.size(); l++)
		{
			const Ref<WeaverSpider> spider = spiders[l];
			if (spider.is_null())
			{
				_add_issue(issues, "warning", vformat("%s is empty.", _lane_name(v, l)), v, l);
				continue;
			}

			if (const Vector2i *first = spider_owner.getptr(spider.ptr()))
			{
				_add_issue(issues, "error", vformat("%s uses the same WeaverSpider as %s.", _lane_name(v, l), _lane_name(first->x, first->y)), v, l);
			}
			else
			{
				spider_owner.insert(spider.ptr(), Vector2i(v, l));
			}

			const Ref<WeaverCameraSlot> camera_slot = spider->get_slot();
			if (camera_slot.is_null())
			{
				_add_issue(issues, "error", vformat("%s has no slot.", _lane_name(v, l)), v, l);
			}
			else
			{
				if (const int *first = camera_slot_owner.getptr(camera_slot.ptr()))
				{
					_add_issue(issues, "error", vformat("%s uses the same slot as lane %d.", _lane_name(v, l), *first), v, l);
				}
				else
				{
					camera_slot_owner.insert(camera_slot.ptr(), l);
				}

				if (!camera_slot->is_shareable())
				{
					_add_issue(issues, "warning", vformat("%s's slot is not saved to its own file, so scenes cannot reference it.", _lane_name(v, l)), v, l);
				}
			}

			const TypedArray<Resource> nodes = spider->get_weaver_nodes();
			for (int n = 0; n < nodes.size(); n++)
			{
				const Ref<Resource> node = nodes[n];
				if (node.is_null())
				{
					_add_issue(issues, "warning", vformat("%s: node %d is empty.", _lane_name(v, l), n), v, l);
				}
			}
		}
	}

	weaver_validate_resources(*this, issues);
	return issues;
}
