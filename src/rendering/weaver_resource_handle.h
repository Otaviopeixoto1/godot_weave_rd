#pragma once

#include "core/object/object_id.h"
#include "core/object/ref_counted.h"
#include "core/variant/typed_array.h"
#include "servers/rendering/rendering_device.h"

#include <atomic>

//
// Runtime of the WeaverResources. Slot on a WeaverWebNode are members typed with one of the handle classes
// below, and the runtime injects a handle into each node copy after the web is built.
//
// Each handle points to a WeaverResourceInstance: the actual resource of one lane (per camera) or of one shared resource (per web).
// Read handle.rid when it is needed and never cache it. The RID behind a handle can change between frames by re-publishing, which directly
// changes the internal RID of the resource (RIDs must not be stored !)
//
// A resource has a type (buffer or image) and a shape: a single resource holds exactly one element, a list resource holds any number of them.
// List resources are published together and versioned as a single resource
//
// Create slots publish() what their node made and can unpublish() it. Freed resources should be unpublished before
// thre resource becomes invalid or on any frame they can't be provided.
//


// One buffer or image belonging to a WeaverResourceInstance.
struct WeaverResourceElement
{
	RID rid;

	// Buffers:
	uint64_t size = 0;
	int64_t length = -1; // number of elements (-1 when not given)

	// Images:
	Vector3i extent;
	RD::DataFormat format = RD::DATA_FORMAT_MAX;
	uint32_t layers = 0;
	uint32_t mipmaps = 0;
};


// Internal class for representing the actual runtime graphics resources.
class WeaverResourceInstance : public RefCounted
{
public:
	String name;
	int type = 0; // WeaverResourceHandle::Type
	int shape = 0; // WeaverResourceHandle::Shape
	bool published = false;
	LocalVector<WeaverResourceElement> elements; // Exactly one for single resources once published.

	// Shared resources represent a resource that was shared from another view. They point to an alias holding the actual resource
	bool shared = false;
	Ref<WeaverResourceInstance> alias;

	// true when the order has been validated
	std::atomic<bool> validated{ true };

	const WeaverResourceInstance *resolve() const { return alias.is_valid() ? alias.ptr() : this; }

	// Unpublishes the resource (their RIDs still ramain and the will still belong to the WeaverWebNode that created them).
	void clear()
	{
		published = false;
		elements.clear();
	}
};


class WeaverResourceHandle : public RefCounted
{
	GDCLASS(WeaverResourceHandle, RefCounted);

public:
	enum Access {
		ACCESS_READ,
		ACCESS_WRITE, // Read-modify-write: marks the creation of a new version of the resource.
		ACCESS_CREATE,
	};

	enum Type {
		TYPE_BUFFER,
		TYPE_IMAGE,
	};

	enum Shape {
		SHAPE_SINGLE,
		SHAPE_LIST,
	};

	// The access, type and shape of a handle class used as a slot type. False for the base classes, which can't be slots.
	static bool slot_type_of(const StringName &p_class, Access &r_access, Type &r_type, Shape &r_shape);
	static String access_name(Access p_access);
	// "buffer", "image", "buffer list", "image list".
	static String type_name(Type p_type, Shape p_shape = SHAPE_SINGLE);

	// Registers the handle classes and every slot type (called by register_types.cpp).
	static void register_handle_classes();

	// Returns true when the handle points at a published resource, false otherwise.
	bool is_valid() const;
	StringName get_slot_name() const { return slot_name; }
	String get_resource_name() const;

	//
	// Runtime (internal).
	//
	void _set_resource_instance(const Ref<WeaverResourceInstance> &p_resource_instance, const StringName &p_slot_name);
	const Ref<WeaverResourceInstance> &_get_resource_instance() const { return resource_instance; }

protected:
	static void _bind_methods();
	const WeaverResourceInstance *_resolved() const;
	// The published element at p_index, null when there is none.
	const WeaverResourceElement *_element(int64_t p_index) const;
	int64_t _count() const;
	TypedArray<RID> _rids() const;

	// For the create handles: replaces the published elements, or drops them (no-op when not injected or not published).
	Error _publish(LocalVector<WeaverResourceElement> &p_elements);
	void _unpublish();
	bool _is_published() const;
	static Error _buffer_element(const RID &p_rid, uint64_t p_size, int64_t p_length, WeaverResourceElement &r_element);

	// when "p_format" is set to RD::DATA_FORMAT_MAX we read the format from the texture. This allows for reporting correct formats for views
	// made with texture_create_shared(), which RenderingDevice reports with the original source texture format.
	static Error _image_element(const RID &p_rid, RD::DataFormat p_format, WeaverResourceElement &r_element);

	Ref<WeaverResourceInstance> resource_instance;
	StringName slot_name;
};


//
// Single resources: one element, read through `rid` and the metadata properties.
//
class WeaverBufferHandle : public WeaverResourceHandle
{
	GDCLASS(WeaverBufferHandle, WeaverResourceHandle);

public:
	RID get_rid() const;
	uint64_t get_size() const;
	int64_t get_length() const;

protected:
	static void _bind_methods();
};


class WeaverImageHandle : public WeaverResourceHandle
{
	GDCLASS(WeaverImageHandle, WeaverResourceHandle);

public:
	RID get_rid() const;
	Vector3i get_size() const;
	RD::DataFormat get_format() const;
	int get_layers() const;
	int get_mipmaps() const;

protected:
	static void _bind_methods();
};


//
// List resources
//
class WeaverBufferListHandle : public WeaverResourceHandle
{
	GDCLASS(WeaverBufferListHandle, WeaverResourceHandle);

public:
	int64_t get_count() const { return _count(); }
	TypedArray<RID> get_rids() const { return _rids(); }
	RID get_rid(int64_t p_index) const;
	uint64_t get_size(int64_t p_index) const;
	int64_t get_length(int64_t p_index) const;

protected:
	static void _bind_methods();
};


class WeaverImageListHandle : public WeaverResourceHandle
{
	GDCLASS(WeaverImageListHandle, WeaverResourceHandle);

public:
	int64_t get_count() const { return _count(); }
	TypedArray<RID> get_rids() const { return _rids(); }
	RID get_rid(int64_t p_index) const;
	Vector3i get_size(int64_t p_index) const;
	RD::DataFormat get_format(int64_t p_index) const;
	int get_layers(int64_t p_index) const;
	int get_mipmaps(int64_t p_index) const;

protected:
	static void _bind_methods();
};


//
// Resource Publishers: the bases of the "Create" slots. 
//
class WeaverBufferPublisher : public WeaverBufferHandle
{
	GDCLASS(WeaverBufferPublisher, WeaverBufferHandle);

public:
	// Publishes a created buffer to be used by other nodes in the web.
	// "p_size" is its size in bytes while "p_length" is a user defined length (how many elements the buffer has)
	// Publishing doesn't transfer ownership, it only shares the resources with other nodes.
	Error publish(const RID &p_rid, uint64_t p_size, int64_t p_length = -1);
	void unpublish() { _unpublish(); }
	bool is_published() const { return _is_published(); }

protected:
	static void _bind_methods();
};


class WeaverImagePublisher : public WeaverImageHandle
{
	GDCLASS(WeaverImagePublisher, WeaverImageHandle);

public:
	// Publishes a created image to be used by other nodes in the web. Its size, format, layers and mipmaps are read from the texture.
	// "p_formats" overrides the formats readers see. Defaults to the format with which the texture was created
	Error publish(const RID &p_rid, RD::DataFormat p_format = RD::DATA_FORMAT_MAX);
	void unpublish() { _unpublish(); }
	bool is_published() const { return _is_published(); }

protected:
	static void _bind_methods();
};


class WeaverBufferListPublisher : public WeaverBufferListHandle
{
	GDCLASS(WeaverBufferListPublisher, WeaverBufferListHandle);

public:
	// Publishes a list of buffers, replacing the previous list (the count may change).
	// "p_sizes" has one size in bytes per buffer. "p_lengths" muse either be empty or have one length per buffer.
	Error publish(const TypedArray<RID> &p_rids, const PackedInt64Array &p_sizes, const PackedInt64Array &p_lengths = PackedInt64Array());
	void unpublish() { _unpublish(); }
	bool is_published() const { return _is_published(); }

protected:
	static void _bind_methods();
};


class WeaverImageListPublisher : public WeaverImageListHandle
{
	GDCLASS(WeaverImageListPublisher, WeaverImageListHandle);

public:
	// Publishes a list of images, replacing the previous list (the count may change).
	// "p_formats" overrides the formats readers see. An empty array means that the texture keeps its format with which it was created
	Error publish(const TypedArray<RID> &p_rids, const PackedInt32Array &p_formats = PackedInt32Array());
	void unpublish() { _unpublish(); }
	bool is_published() const { return _is_published(); }

protected:
	static void _bind_methods();
};


//
// Slot types: the classes script members (and native Ref<> members) are typed with.
//
// Slot classes are generated through the XMacro (a macro calling another macro):
#define WEAVER_SLOT_TYPES(X)                                                                         \
	X(WeaverBufferRead, WeaverBufferHandle, ACCESS_READ, TYPE_BUFFER, SHAPE_SINGLE)                  \
	X(WeaverBufferWrite, WeaverBufferHandle, ACCESS_WRITE, TYPE_BUFFER, SHAPE_SINGLE)                \
	X(WeaverBufferCreate, WeaverBufferPublisher, ACCESS_CREATE, TYPE_BUFFER, SHAPE_SINGLE)           \
	X(WeaverImageRead, WeaverImageHandle, ACCESS_READ, TYPE_IMAGE, SHAPE_SINGLE)                     \
	X(WeaverImageWrite, WeaverImageHandle, ACCESS_WRITE, TYPE_IMAGE, SHAPE_SINGLE)                   \
	X(WeaverImageCreate, WeaverImagePublisher, ACCESS_CREATE, TYPE_IMAGE, SHAPE_SINGLE)              \
	X(WeaverBufferListRead, WeaverBufferListHandle, ACCESS_READ, TYPE_BUFFER, SHAPE_LIST)            \
	X(WeaverBufferListWrite, WeaverBufferListHandle, ACCESS_WRITE, TYPE_BUFFER, SHAPE_LIST)          \
	X(WeaverBufferListCreate, WeaverBufferListPublisher, ACCESS_CREATE, TYPE_BUFFER, SHAPE_LIST)     \
	X(WeaverImageListRead, WeaverImageListHandle, ACCESS_READ, TYPE_IMAGE, SHAPE_LIST)               \
	X(WeaverImageListWrite, WeaverImageListHandle, ACCESS_WRITE, TYPE_IMAGE, SHAPE_LIST)             \
	X(WeaverImageListCreate, WeaverImageListPublisher, ACCESS_CREATE, TYPE_IMAGE, SHAPE_LIST)

	//... We declare one line per slot type. Everything else (classes, lookup, registration) is generated from this table.

#define WEAVER_DECLARE_SLOT_TYPE(m_class, m_base, m_access, m_type, m_shape) \
	class m_class : public m_base                                            \
	{                                                                        \
		GDCLASS(m_class, m_base);                                            \
                                                                             \
	public:                                                                  \
		static constexpr Access SLOT_ACCESS = m_access;                      \
		static constexpr Type SLOT_TYPE = m_type;                            \
		static constexpr Shape SLOT_SHAPE = m_shape;                         \
                                                                             \
	protected:                                                               \
		static void _bind_methods() {}                                       \
	};

WEAVER_SLOT_TYPES(WEAVER_DECLARE_SLOT_TYPE)

#undef WEAVER_DECLARE_SLOT_TYPE

VARIANT_ENUM_CAST(WeaverResourceHandle::Access);
VARIANT_ENUM_CAST(WeaverResourceHandle::Type);
VARIANT_ENUM_CAST(WeaverResourceHandle::Shape);
