#pragma once

#include "core/object/object_id.h"
#include "core/object/ref_counted.h"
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


// Internal class for representing the actual runtime graphics resources.
class WeaverResourceInstance : public RefCounted
{
public:
	String name;
	RID rid;
	int type = 0; // WeaverResourceHandle::Type
	bool published = false;

	// Buffers: 
	uint64_t size = 0; 
	int64_t length = -1; // number of elements (-1 when not given)

	// Images:
	Vector3i extent;
	RD::DataFormat format = RD::DATA_FORMAT_MAX;
	uint32_t layers = 0;
	uint32_t mipmaps = 0;

	// Shared resources represent a resource that was shared from another view. They point to an alias holding the actual resource
	bool shared = false;
	Ref<WeaverResourceInstance> alias;

	// true when the order has been validated
	std::atomic<bool> validated{ true };

	const WeaverResourceInstance *resolve() const { return alias.is_valid() ? alias.ptr() : this; }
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

	// The access and kind of a handle class used as a slot type. False for the base classes, which can't be slots.
	static bool slot_type_of(const StringName &p_class, Access &r_access, Type &r_kind);
	static String access_name(Access p_access);
	static String type_name(Type p_kind);

	RID get_rid() const;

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

	Ref<WeaverResourceInstance> resource_instance;
	StringName slot_name;
};


class WeaverBufferHandle : public WeaverResourceHandle
{
	GDCLASS(WeaverBufferHandle, WeaverResourceHandle);

public:
	uint64_t get_size() const;
	int64_t get_length() const;

protected:
	static void _bind_methods();
};


class WeaverImageHandle : public WeaverResourceHandle
{
	GDCLASS(WeaverImageHandle, WeaverResourceHandle);

public:
	Vector3i get_size() const;
	RD::DataFormat get_format() const;
	int get_layers() const;
	int get_mipmaps() const;

protected:
	static void _bind_methods();
};


#define WEAVER_SLOT_TYPE(m_class, m_base, m_access, m_kind)                   \
	class m_class : public m_base                                              \
	{                                                                          \
		GDCLASS(m_class, m_base);                                              \
                                                                               \
	public:                                                                    \
		static constexpr Access SLOT_ACCESS = m_access;                        \
		static constexpr Type SLOT_TYPE = m_kind;                              \
                                                                               \
	protected:                                                                 \
		static void _bind_methods() {}                                         \
	};

WEAVER_SLOT_TYPE(WeaverBufferRead, WeaverBufferHandle, ACCESS_READ, TYPE_BUFFER)
WEAVER_SLOT_TYPE(WeaverBufferWrite, WeaverBufferHandle, ACCESS_WRITE, TYPE_BUFFER)
WEAVER_SLOT_TYPE(WeaverImageRead, WeaverImageHandle, ACCESS_READ, TYPE_IMAGE)
WEAVER_SLOT_TYPE(WeaverImageWrite, WeaverImageHandle, ACCESS_WRITE, TYPE_IMAGE)

// Keep all slot types defs only here
#undef WEAVER_SLOT_TYPE



class WeaverBufferCreate : public WeaverBufferHandle
{
	GDCLASS(WeaverBufferCreate, WeaverBufferHandle);

public:
	static constexpr Access SLOT_ACCESS = ACCESS_CREATE;
	static constexpr Type SLOT_TYPE = TYPE_BUFFER;

	// Publishes a created buffer to be used by other nodes in the web.
	// p_size is its size in bytes (RenderingDevice can't tell it, so the creator gives it). p_length is a user defined
	// length (how many elements the buffer has), -1 when not given.
	Error publish(const RID &p_rid, uint64_t p_size, int64_t p_length = -1);
	bool is_published() const;

protected:
	static void _bind_methods();
};


class WeaverImageCreate : public WeaverImageHandle
{
	GDCLASS(WeaverImageCreate, WeaverImageHandle);

public:
	static constexpr Access SLOT_ACCESS = ACCESS_CREATE;
	static constexpr Type SLOT_TYPE = TYPE_IMAGE;

	// Publishes a created image to be used by other nodes in the web
	Error publish(const RID &p_rid);
	bool is_published() const;

protected:
	static void _bind_methods();
};

VARIANT_ENUM_CAST(WeaverResourceHandle::Access);
VARIANT_ENUM_CAST(WeaverResourceHandle::Type);
