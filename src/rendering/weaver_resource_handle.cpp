#include "weaver_resource_handle.h"

#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"


bool WeaverResourceHandle::slot_type_of(const StringName &p_class, Access &r_access, Type &r_kind)
{
	struct SlotType
	{
		StringName name;
		Access access;
		Type kind;
	};
	static const SlotType types[] = {
		{ "WeaverBufferRead", ACCESS_READ, TYPE_BUFFER },
		{ "WeaverBufferWrite", ACCESS_WRITE, TYPE_BUFFER },
		{ "WeaverBufferCreate", ACCESS_CREATE, TYPE_BUFFER },
		{ "WeaverImageRead", ACCESS_READ, TYPE_IMAGE },
		{ "WeaverImageWrite", ACCESS_WRITE, TYPE_IMAGE },
		{ "WeaverImageCreate", ACCESS_CREATE, TYPE_IMAGE },
	};

	for (const SlotType &type : types)
	{
		if (p_class == type.name)
		{
			r_access = type.access;
			r_kind = type.kind;
			return true;
		}
	}
	return false;
}

String WeaverResourceHandle::access_name(Access p_access)
{
	switch (p_access)
	{
		case ACCESS_READ: return "read";
		case ACCESS_WRITE: return "write";
		case ACCESS_CREATE: return "create";
	}
	return "unknown";
}

String WeaverResourceHandle::type_name(Type p_kind)
{
	return p_kind == TYPE_BUFFER ? "buffer" : "image";
}

const WeaverResourceInstance *WeaverResourceHandle::_resolved() const
{
	return resource_instance.is_valid() ? resource_instance->resolve() : nullptr;
}

RID WeaverResourceHandle::get_rid() const
{
	const WeaverResourceInstance *resolved = _resolved();
	return resolved != nullptr ? resolved->rid : RID();
}

bool WeaverResourceHandle::is_valid() const
{
	const WeaverResourceInstance *resolved = _resolved();
	return resolved != nullptr && resolved->published && resolved->rid.is_valid();
}

String WeaverResourceHandle::get_resource_name() const
{
	return resource_instance.is_valid() ? resource_instance->name : String();
}

void WeaverResourceHandle::_set_resource_instance(const Ref<WeaverResourceInstance> &p_resource_instance, const StringName &p_slot_name)
{
	resource_instance = p_resource_instance;
	slot_name = p_slot_name;
}

void WeaverResourceHandle::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("get_rid"), &WeaverResourceHandle::get_rid);
	ClassDB::bind_method(D_METHOD("is_valid"), &WeaverResourceHandle::is_valid);
	ClassDB::bind_method(D_METHOD("get_slot_name"), &WeaverResourceHandle::get_slot_name);
	ClassDB::bind_method(D_METHOD("get_resource_name"), &WeaverResourceHandle::get_resource_name);
	ADD_PROPERTY(PropertyInfo(Variant::RID, "rid"), "", "get_rid");

	BIND_ENUM_CONSTANT(ACCESS_READ);
	BIND_ENUM_CONSTANT(ACCESS_WRITE);
	BIND_ENUM_CONSTANT(ACCESS_CREATE);
	BIND_ENUM_CONSTANT(TYPE_BUFFER);
	BIND_ENUM_CONSTANT(TYPE_IMAGE);
}


//
// Type data
//
uint64_t WeaverBufferHandle::get_size() const
{
	const WeaverResourceInstance *resolved = _resolved();
	return resolved != nullptr ? resolved->size : 0;
}

int64_t WeaverBufferHandle::get_length() const
{
	const WeaverResourceInstance *resolved = _resolved();
	return resolved != nullptr ? resolved->length : -1;
}

void WeaverBufferHandle::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("get_size"), &WeaverBufferHandle::get_size);
	ClassDB::bind_method(D_METHOD("get_length"), &WeaverBufferHandle::get_length);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "size"), "", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "length"), "", "get_length");
}

Vector3i WeaverImageHandle::get_size() const
{
	const WeaverResourceInstance *resolved = _resolved();
	return resolved != nullptr ? resolved->extent : Vector3i();
}

RD::DataFormat WeaverImageHandle::get_format() const
{
	const WeaverResourceInstance *resolved = _resolved();
	return resolved != nullptr ? resolved->format : RD::DATA_FORMAT_MAX;
}

int WeaverImageHandle::get_layers() const
{
	const WeaverResourceInstance *resolved = _resolved();
	return resolved != nullptr ? resolved->layers : 0;
}

int WeaverImageHandle::get_mipmaps() const
{
	const WeaverResourceInstance *resolved = _resolved();
	return resolved != nullptr ? resolved->mipmaps : 0;
}

void WeaverImageHandle::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("get_size"), &WeaverImageHandle::get_size);
	ClassDB::bind_method(D_METHOD("get_format"), &WeaverImageHandle::get_format);
	ClassDB::bind_method(D_METHOD("get_layers"), &WeaverImageHandle::get_layers);
	ClassDB::bind_method(D_METHOD("get_mipmaps"), &WeaverImageHandle::get_mipmaps);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3I, "size"), "", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "format"), "", "get_format");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "layers"), "", "get_layers");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mipmaps"), "", "get_mipmaps");
}


//
// Publishing
//
Error WeaverBufferCreate::publish(const RID &p_rid, uint64_t p_size, int64_t p_length)
{
	ERR_FAIL_COND_V_MSG(resource_instance.is_null(), ERR_UNCONFIGURED, vformat("%s: the slot was not injected (it is only bound in node copies made by the runtime).", slot_name));
	ERR_FAIL_COND_V_MSG(!p_rid.is_valid(), ERR_INVALID_PARAMETER, vformat("%s: publish() needs a valid buffer RID.", slot_name));
	ERR_FAIL_COND_V_MSG(p_size == 0, ERR_INVALID_PARAMETER, vformat("%s: publish() needs the buffer's size in bytes.", slot_name));

	resource_instance->rid = p_rid;
	resource_instance->size = p_size;
	resource_instance->length = p_length;
	resource_instance->published = true;
	return OK;
}

bool WeaverBufferCreate::is_published() const
{
	return resource_instance.is_valid() && resource_instance->published;
}

void WeaverBufferCreate::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("publish", "rid", "size", "length"), &WeaverBufferCreate::publish, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("is_published"), &WeaverBufferCreate::is_published);
}

Error WeaverImageCreate::publish(const RID &p_rid)
{
	ERR_FAIL_COND_V_MSG(resource_instance.is_null(), ERR_UNCONFIGURED, vformat("%s: the slot was not injected (it is only bound in node copies made by the runtime).", slot_name));

	RenderingDevice *rd = RenderingServer::get_singleton()->get_rendering_device();
	ERR_FAIL_NULL_V(rd, ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(!rd->texture_is_valid(p_rid), ERR_INVALID_PARAMETER, vformat("%s: publish() needs a valid texture RID.", slot_name));

	const RD::TextureFormat format = rd->texture_get_format(p_rid);
	resource_instance->rid = p_rid;
	resource_instance->extent = Vector3i(format.width, format.height, format.depth);
	resource_instance->format = format.format;
	resource_instance->layers = format.array_layers;
	resource_instance->mipmaps = format.mipmaps;
	resource_instance->published = true;
	return OK;
}

bool WeaverImageCreate::is_published() const
{
	return resource_instance.is_valid() && resource_instance->published;
}

void WeaverImageCreate::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("publish", "rid"), &WeaverImageCreate::publish);
	ClassDB::bind_method(D_METHOD("is_published"), &WeaverImageCreate::is_published);
}
