#include "weaver_resource_handle.h"

#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"


bool WeaverResourceHandle::slot_type_of(const StringName &p_class, Access &r_access, Type &r_type, Shape &r_shape)
{
	struct SlotType
	{
		StringName name;
		Access access;
		Type type;
		Shape shape;
	};
#define WEAVER_SLOT_TYPE_ENTRY(m_class, m_base, m_access, m_type, m_shape) { #m_class, m_access, m_type, m_shape },
	static const SlotType types[] = { WEAVER_SLOT_TYPES(WEAVER_SLOT_TYPE_ENTRY) };
#undef WEAVER_SLOT_TYPE_ENTRY

	for (const SlotType &type : types)
	{
		if (p_class == type.name)
		{
			r_access = type.access;
			r_type = type.type;
			r_shape = type.shape;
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

String WeaverResourceHandle::type_name(Type p_type, Shape p_shape)
{
	const String name = p_type == TYPE_BUFFER ? "buffer" : "image";
	return p_shape == SHAPE_LIST ? name + " list" : name;
}

void WeaverResourceHandle::register_handle_classes()
{
	ClassDB::register_abstract_class<WeaverResourceHandle>();
	ClassDB::register_abstract_class<WeaverBufferHandle>();
	ClassDB::register_abstract_class<WeaverImageHandle>();
	ClassDB::register_abstract_class<WeaverBufferListHandle>();
	ClassDB::register_abstract_class<WeaverImageListHandle>();
	ClassDB::register_abstract_class<WeaverBufferPublisher>();
	ClassDB::register_abstract_class<WeaverImagePublisher>();
	ClassDB::register_abstract_class<WeaverBufferListPublisher>();
	ClassDB::register_abstract_class<WeaverImageListPublisher>();

	// The XMacro is reused here to register all generated classes
#define WEAVER_REGISTER_SLOT_TYPE(m_class, m_base, m_access, m_type, m_shape) ClassDB::register_class<m_class>();
	WEAVER_SLOT_TYPES(WEAVER_REGISTER_SLOT_TYPE)
#undef WEAVER_REGISTER_SLOT_TYPE
}

const WeaverResourceInstance *WeaverResourceHandle::_resolved() const
{
	return resource_instance.is_valid() ? resource_instance->resolve() : nullptr;
}

const WeaverResourceElement *WeaverResourceHandle::_element(int64_t p_index) const
{
	const WeaverResourceInstance *resolved = _resolved();
	if (resolved == nullptr || !resolved->published || p_index < 0 || p_index >= int64_t(resolved->elements.size())) return nullptr;
	return &resolved->elements[p_index];
}

int64_t WeaverResourceHandle::_count() const
{
	const WeaverResourceInstance *resolved = _resolved();
	return resolved != nullptr && resolved->published ? int64_t(resolved->elements.size()) : 0;
}

TypedArray<RID> WeaverResourceHandle::_rids() const
{
	TypedArray<RID> rids;
	const WeaverResourceInstance *resolved = _resolved();
	if (resolved == nullptr || !resolved->published) return rids;

	for (const WeaverResourceElement &element : resolved->elements)
	{
		rids.push_back(element.rid);
	}
	return rids;
}

bool WeaverResourceHandle::is_valid() const
{
	const WeaverResourceInstance *resolved = _resolved();
	if (resolved == nullptr || !resolved->published || resolved->elements.is_empty()) return false;

	for (const WeaverResourceElement &element : resolved->elements)
	{
		if (!element.rid.is_valid()) return false;
	}
	return true;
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
	ClassDB::bind_method(D_METHOD("is_valid"), &WeaverResourceHandle::is_valid);
	ClassDB::bind_method(D_METHOD("get_slot_name"), &WeaverResourceHandle::get_slot_name);
	ClassDB::bind_method(D_METHOD("get_resource_name"), &WeaverResourceHandle::get_resource_name);

	BIND_ENUM_CONSTANT(ACCESS_READ);
	BIND_ENUM_CONSTANT(ACCESS_WRITE);
	BIND_ENUM_CONSTANT(ACCESS_CREATE);
	BIND_ENUM_CONSTANT(TYPE_BUFFER);
	BIND_ENUM_CONSTANT(TYPE_IMAGE);
	BIND_ENUM_CONSTANT(SHAPE_SINGLE);
	BIND_ENUM_CONSTANT(SHAPE_LIST);
}


//
// Single resources
//
RID WeaverBufferHandle::get_rid() const
{
	const WeaverResourceElement *element = _element(0);
	return element != nullptr ? element->rid : RID();
}

uint64_t WeaverBufferHandle::get_size() const
{
	const WeaverResourceElement *element = _element(0);
	return element != nullptr ? element->size : 0;
}

int64_t WeaverBufferHandle::get_length() const
{
	const WeaverResourceElement *element = _element(0);
	return element != nullptr ? element->length : -1;
}

void WeaverBufferHandle::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("get_rid"), &WeaverBufferHandle::get_rid);
	ClassDB::bind_method(D_METHOD("get_size"), &WeaverBufferHandle::get_size);
	ClassDB::bind_method(D_METHOD("get_length"), &WeaverBufferHandle::get_length);
	ADD_PROPERTY(PropertyInfo(Variant::RID, "rid"), "", "get_rid");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "size"), "", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "length"), "", "get_length");
}

RID WeaverImageHandle::get_rid() const
{
	const WeaverResourceElement *element = _element(0);
	return element != nullptr ? element->rid : RID();
}

Vector3i WeaverImageHandle::get_size() const
{
	const WeaverResourceElement *element = _element(0);
	return element != nullptr ? element->extent : Vector3i();
}

RD::DataFormat WeaverImageHandle::get_format() const
{
	const WeaverResourceElement *element = _element(0);
	return element != nullptr ? element->format : RD::DATA_FORMAT_MAX;
}

int WeaverImageHandle::get_layers() const
{
	const WeaverResourceElement *element = _element(0);
	return element != nullptr ? element->layers : 0;
}

int WeaverImageHandle::get_mipmaps() const
{
	const WeaverResourceElement *element = _element(0);
	return element != nullptr ? element->mipmaps : 0;
}

void WeaverImageHandle::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("get_rid"), &WeaverImageHandle::get_rid);
	ClassDB::bind_method(D_METHOD("get_size"), &WeaverImageHandle::get_size);
	ClassDB::bind_method(D_METHOD("get_format"), &WeaverImageHandle::get_format);
	ClassDB::bind_method(D_METHOD("get_layers"), &WeaverImageHandle::get_layers);
	ClassDB::bind_method(D_METHOD("get_mipmaps"), &WeaverImageHandle::get_mipmaps);

	ADD_PROPERTY(PropertyInfo(Variant::RID, "rid"), "", "get_rid");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3I, "size"), "", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "format"), "", "get_format");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "layers"), "", "get_layers");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mipmaps"), "", "get_mipmaps");
}


//
// List resources
//
RID WeaverBufferListHandle::get_rid(int64_t p_index) const
{
	const WeaverResourceElement *element = _element(p_index);
	return element != nullptr ? element->rid : RID();
}

uint64_t WeaverBufferListHandle::get_size(int64_t p_index) const
{
	const WeaverResourceElement *element = _element(p_index);
	return element != nullptr ? element->size : 0;
}

int64_t WeaverBufferListHandle::get_length(int64_t p_index) const
{
	const WeaverResourceElement *element = _element(p_index);
	return element != nullptr ? element->length : -1;
}

void WeaverBufferListHandle::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("get_count"), &WeaverBufferListHandle::get_count);
	ClassDB::bind_method(D_METHOD("get_rids"), &WeaverBufferListHandle::get_rids);
	ClassDB::bind_method(D_METHOD("get_rid", "index"), &WeaverBufferListHandle::get_rid);
	ClassDB::bind_method(D_METHOD("get_size", "index"), &WeaverBufferListHandle::get_size);
	ClassDB::bind_method(D_METHOD("get_length", "index"), &WeaverBufferListHandle::get_length);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "count"), "", "get_count");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "rids", PROPERTY_HINT_ARRAY_TYPE, "RID"), "", "get_rids");
}

RID WeaverImageListHandle::get_rid(int64_t p_index) const
{
	const WeaverResourceElement *element = _element(p_index);
	return element != nullptr ? element->rid : RID();
}

Vector3i WeaverImageListHandle::get_size(int64_t p_index) const
{
	const WeaverResourceElement *element = _element(p_index);
	return element != nullptr ? element->extent : Vector3i();
}

RD::DataFormat WeaverImageListHandle::get_format(int64_t p_index) const
{
	const WeaverResourceElement *element = _element(p_index);
	return element != nullptr ? element->format : RD::DATA_FORMAT_MAX;
}

int WeaverImageListHandle::get_layers(int64_t p_index) const
{
	const WeaverResourceElement *element = _element(p_index);
	return element != nullptr ? element->layers : 0;
}

int WeaverImageListHandle::get_mipmaps(int64_t p_index) const
{
	const WeaverResourceElement *element = _element(p_index);
	return element != nullptr ? element->mipmaps : 0;
}

void WeaverImageListHandle::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("get_count"), &WeaverImageListHandle::get_count);
	ClassDB::bind_method(D_METHOD("get_rids"), &WeaverImageListHandle::get_rids);
	ClassDB::bind_method(D_METHOD("get_rid", "index"), &WeaverImageListHandle::get_rid);
	ClassDB::bind_method(D_METHOD("get_size", "index"), &WeaverImageListHandle::get_size);
	ClassDB::bind_method(D_METHOD("get_format", "index"), &WeaverImageListHandle::get_format);
	ClassDB::bind_method(D_METHOD("get_layers", "index"), &WeaverImageListHandle::get_layers);
	ClassDB::bind_method(D_METHOD("get_mipmaps", "index"), &WeaverImageListHandle::get_mipmaps);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "count"), "", "get_count");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "rids", PROPERTY_HINT_ARRAY_TYPE, "RID"), "", "get_rids");
}


//
// Publishing
//
Error WeaverResourceHandle::_publish(LocalVector<WeaverResourceElement> &p_elements)
{
	ERR_FAIL_COND_V_MSG(resource_instance.is_null(), ERR_UNCONFIGURED, vformat("%s: the slot was not injected (it is only bound in node copies made by the runtime).", slot_name));
	ERR_FAIL_COND_V_MSG(p_elements.is_empty(), ERR_INVALID_PARAMETER, vformat("%s: publish() needs at least one resource.", slot_name));

	resource_instance->elements = p_elements;
	resource_instance->published = true;
	return OK;
}

void WeaverResourceHandle::_unpublish()
{
	if (resource_instance.is_valid())
	{
		resource_instance->clear();
	}
}

bool WeaverResourceHandle::_is_published() const
{
	return resource_instance.is_valid() && resource_instance->published;
}

Error WeaverResourceHandle::_buffer_element(const RID &p_rid, uint64_t p_size, int64_t p_length, WeaverResourceElement &r_element)
{
	ERR_FAIL_COND_V_MSG(!p_rid.is_valid(), ERR_INVALID_PARAMETER, "publish() needs valid buffer RIDs.");
	ERR_FAIL_COND_V_MSG(p_size == 0, ERR_INVALID_PARAMETER, "publish() needs the size in bytes of every buffer.");

	r_element.rid = p_rid;
	r_element.size = p_size;
	r_element.length = p_length;
	return OK;
}

Error WeaverResourceHandle::_image_element(const RID &p_rid, RD::DataFormat p_format, WeaverResourceElement &r_element)
{
	ERR_FAIL_COND_V_MSG(int(p_format) < 0 || p_format > RD::DATA_FORMAT_MAX, ERR_INVALID_PARAMETER, vformat("publish(): %d is not a RenderingDevice.DataFormat (use DATA_FORMAT_MAX for the texture's own format).", int(p_format)));
	RenderingDevice *rd = RenderingServer::get_singleton()->get_rendering_device();
	ERR_FAIL_NULL_V(rd, ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(!rd->texture_is_valid(p_rid), ERR_INVALID_PARAMETER, "publish() needs valid texture RIDs.");

	const RD::TextureFormat format = rd->texture_get_format(p_rid);
	r_element.rid = p_rid;
	r_element.extent = Vector3i(format.width, format.height, format.depth);
	r_element.format = p_format != RD::DATA_FORMAT_MAX ? p_format : format.format;
	r_element.layers = format.array_layers;
	r_element.mipmaps = format.mipmaps;
	return OK;
}

Error WeaverBufferPublisher::publish(const RID &p_rid, uint64_t p_size, int64_t p_length)
{
	LocalVector<WeaverResourceElement> elements;
	elements.resize(1);
	const Error err = _buffer_element(p_rid, p_size, p_length, elements[0]);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("%s: the buffer was not published.", slot_name));
	return _publish(elements);
}

void WeaverBufferPublisher::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("publish", "rid", "size", "length"), &WeaverBufferPublisher::publish, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("unpublish"), &WeaverBufferPublisher::unpublish);
	ClassDB::bind_method(D_METHOD("is_published"), &WeaverBufferPublisher::is_published);
}

Error WeaverImagePublisher::publish(const RID &p_rid, RD::DataFormat p_format)
{
	LocalVector<WeaverResourceElement> elements;
	elements.resize(1);
	const Error err = _image_element(p_rid, p_format, elements[0]);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("%s: the image was not published.", slot_name));
	return _publish(elements);
}

void WeaverImagePublisher::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("publish", "rid", "format"), &WeaverImagePublisher::publish, DEFVAL(RD::DATA_FORMAT_MAX));
	ClassDB::bind_method(D_METHOD("unpublish"), &WeaverImagePublisher::unpublish);
	ClassDB::bind_method(D_METHOD("is_published"), &WeaverImagePublisher::is_published);
}

Error WeaverBufferListPublisher::publish(const TypedArray<RID> &p_rids, const PackedInt64Array &p_sizes, const PackedInt64Array &p_lengths)
{
	ERR_FAIL_COND_V_MSG(p_sizes.size() != p_rids.size(), ERR_INVALID_PARAMETER,
			vformat("%s: publish() needs one size per buffer (%d buffers, %d sizes).", slot_name, p_rids.size(), p_sizes.size()));
	ERR_FAIL_COND_V_MSG(!p_lengths.is_empty() && p_lengths.size() != p_rids.size(), ERR_INVALID_PARAMETER,
			vformat("%s: publish() needs no lengths or one per buffer (%d buffers, %d lengths).", slot_name, p_rids.size(), p_lengths.size()));

	LocalVector<WeaverResourceElement> elements;
	elements.resize(p_rids.size());
	for (int i = 0; i < p_rids.size(); i++)
	{
		const Error err = _buffer_element(p_rids[i], uint64_t(p_sizes[i]), p_lengths.is_empty() ? -1 : p_lengths[i], elements[i]);
		ERR_FAIL_COND_V_MSG(err != OK, err, vformat("%s: buffer %d is invalid, the list was not published.", slot_name, i));
	}
	return _publish(elements);
}

void WeaverBufferListPublisher::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("publish", "rids", "sizes", "lengths"), &WeaverBufferListPublisher::publish, DEFVAL(PackedInt64Array()));
	ClassDB::bind_method(D_METHOD("unpublish"), &WeaverBufferListPublisher::unpublish);
	ClassDB::bind_method(D_METHOD("is_published"), &WeaverBufferListPublisher::is_published);
}

Error WeaverImageListPublisher::publish(const TypedArray<RID> &p_rids, const PackedInt32Array &p_formats)
{
	ERR_FAIL_COND_V_MSG(p_formats.size() > 1 && p_formats.size() != p_rids.size(), ERR_INVALID_PARAMETER, vformat("%s: publish() needs no formats, one for every image, or one per image (%d images, %d formats).", slot_name, p_rids.size(), p_formats.size()));

	LocalVector<WeaverResourceElement> elements;
	elements.resize(p_rids.size());
	for (int i = 0; i < p_rids.size(); i++)
	{
		const RD::DataFormat format = p_formats.is_empty() ? RD::DATA_FORMAT_MAX : RD::DataFormat(p_formats[p_formats.size() == 1 ? 0 : i]);
		const Error err = _image_element(p_rids[i], format, elements[i]);
		ERR_FAIL_COND_V_MSG(err != OK, err, vformat("%s: image %d is invalid, the list was not published.", slot_name, i));
	}
	return _publish(elements);
}

void WeaverImageListPublisher::_bind_methods()
{
	ClassDB::bind_method(D_METHOD("publish", "rids", "formats"), &WeaverImageListPublisher::publish, DEFVAL(PackedInt32Array()));
	ClassDB::bind_method(D_METHOD("unpublish"), &WeaverImageListPublisher::unpublish);
	ClassDB::bind_method(D_METHOD("is_published"), &WeaverImageListPublisher::is_published);
}
