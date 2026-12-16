/*
 * CEL: messages. The fields of a message of protobuf-c are read through its descriptor, into the values
 * of CEL: the number kinds, strings, bytes, enums (as ints), lists and maps (copied into the arena), and
 * the well-known types as CEL has them (Duration and Timestamp as such, the wrappers as what they wrap).
 */
#include <stdlib.h>
#include <string.h>

#include "cel-internal.h"

static Value
vnull(void)
{
	Value v;

	memset(&v, 0, sizeof v);
	v.k = V_NULL;
	return v;
}

static int
named(const ProtobufCMessageDescriptor *d, const char *full_name)
{
	return strcmp(d->name, full_name) == 0;
}

static const ProtobufCFieldDescriptor *
find_field(const ProtobufCMessageDescriptor *d, const char *name)
{
	unsigned i;

	for (i = 0; i < d->n_fields; i++)
		if (strcmp(d->fields[i].name, name) == 0)
			return &d->fields[i];
	return NULL;
}

static const void *
field_ptr(const ProtobufCMessage *m, const ProtobufCFieldDescriptor *fd)
{
	return (const char *) m + fd->offset;
}

static size_t
list_count(const ProtobufCMessage *m, const ProtobufCFieldDescriptor *fd)
{
	return *(const size_t *) ((const char *) m + fd->quantifier_offset);
}

/* ---- one scalar ---- */

static size_t
scalar_size(ProtobufCType t)
{
	switch (t) {
	case PROTOBUF_C_TYPE_INT32: case PROTOBUF_C_TYPE_SINT32: case PROTOBUF_C_TYPE_SFIXED32:
	case PROTOBUF_C_TYPE_UINT32: case PROTOBUF_C_TYPE_FIXED32: case PROTOBUF_C_TYPE_FLOAT:
	case PROTOBUF_C_TYPE_ENUM:
		return 4;
	case PROTOBUF_C_TYPE_INT64: case PROTOBUF_C_TYPE_SINT64: case PROTOBUF_C_TYPE_SFIXED64:
	case PROTOBUF_C_TYPE_UINT64: case PROTOBUF_C_TYPE_FIXED64: case PROTOBUF_C_TYPE_DOUBLE:
		return 8;
	case PROTOBUF_C_TYPE_BOOL:
		return sizeof(protobuf_c_boolean);
	case PROTOBUF_C_TYPE_STRING:
		return sizeof(char *);
	case PROTOBUF_C_TYPE_BYTES:
		return sizeof(ProtobufCBinaryData);
	default:
		return sizeof(void *);
	}
}

static Value message_value(CelCtx *c, const ProtobufCMessage *m);

/* the value of one element, at `p`, of the type of the field */
static Value
element_value(CelCtx *c, const ProtobufCFieldDescriptor *fd, const void *p)
{
	Value v = vnull();

	switch (fd->type) {
	case PROTOBUF_C_TYPE_INT32: case PROTOBUF_C_TYPE_SINT32: case PROTOBUF_C_TYPE_SFIXED32:
	case PROTOBUF_C_TYPE_ENUM:
		v.k = V_INT;
		v.v.i = *(const int32_t *) p;
		break;
	case PROTOBUF_C_TYPE_INT64: case PROTOBUF_C_TYPE_SINT64: case PROTOBUF_C_TYPE_SFIXED64:
		v.k = V_INT;
		v.v.i = *(const int64_t *) p;
		break;
	case PROTOBUF_C_TYPE_UINT32: case PROTOBUF_C_TYPE_FIXED32:
		v.k = V_UINT;
		v.v.u = *(const uint32_t *) p;
		break;
	case PROTOBUF_C_TYPE_UINT64: case PROTOBUF_C_TYPE_FIXED64:
		v.k = V_UINT;
		v.v.u = *(const uint64_t *) p;
		break;
	case PROTOBUF_C_TYPE_FLOAT:
		v.k = V_DOUBLE;
		v.v.d = (double) *(const float *) p;
		break;
	case PROTOBUF_C_TYPE_DOUBLE:
		v.k = V_DOUBLE;
		v.v.d = *(const double *) p;
		break;
	case PROTOBUF_C_TYPE_BOOL:
		v.k = V_BOOL;
		v.v.b = *(const protobuf_c_boolean *) p != 0;
		break;
	case PROTOBUF_C_TYPE_STRING: {
		const char *s = *(const char *const *) p;

		v.k = V_STRING;
		v.v.s.p = s != NULL ? s : "";
		v.v.s.n = s != NULL ? strlen(s) : 0;
		break;
	}
	case PROTOBUF_C_TYPE_BYTES: {
		const ProtobufCBinaryData *b = p;

		v.k = V_BYTES;
		v.v.s.p = b->len > 0 ? (const char *) b->data : "";
		v.v.s.n = b->len;
		break;
	}
	default: {		/* a message (a pointer to one) */
		const ProtobufCMessage *sub = *(const ProtobufCMessage *const *) p;

		if (sub == NULL) {
			/* an unset field of a message type reads as the message with nothing set */
			const ProtobufCMessageDescriptor *d = fd->descriptor;
			ProtobufCMessage *blank = cel_alloc(c->a, d->sizeof_message);

			if (blank == NULL)
				return cel_error(c, "out of memory");
			d->message_init(blank);
			sub = blank;
		}
		return message_value(c, sub);
	}
	}
	return v;
}

/* a message as a value: Duration, Timestamp and the wrappers are what they stand for */
static Value
message_value(CelCtx *c, const ProtobufCMessage *m)
{
	const ProtobufCMessageDescriptor *d = m->descriptor;
	Value v = vnull();

	if (named(d, "google.protobuf.Duration") || named(d, "google.protobuf.Timestamp")) {
		const ProtobufCFieldDescriptor *s = find_field(d, "seconds"), *n = find_field(d, "nanos");

		v.k = named(d, "google.protobuf.Duration") ? V_DURATION : V_TIMESTAMP;
		if (s != NULL && n != NULL) {
			v.v.t.sec = *(const int64_t *) field_ptr(m, s);
			v.v.t.nsec = *(const int32_t *) field_ptr(m, n);
		}
		return v;
	}
	if (strncmp(d->name, "google.protobuf.", 16) == 0 && strlen(d->name) > 21 &&
	    strcmp(d->name + strlen(d->name) - 5, "Value") == 0 && strcmp(d->name, "google.protobuf.Value") != 0) {
		const ProtobufCFieldDescriptor *f = find_field(d, "value");

		if (f != NULL && d->n_fields == 1)
			return element_value(c, f, field_ptr(m, f));
	}
	v.k = V_MESSAGE;
	v.v.msg = m;
	return v;
}

Value
cel_message_to_value(CelCtx *c, const ProtobufCMessage *m)
{
	return message_value(c, m);
}

/* ---- is a field set? ---- */

static int
field_set(const ProtobufCMessage *m, const ProtobufCFieldDescriptor *fd)
{
	const char *base = (const char *) m;
	const void *p = base + fd->offset;

	if (fd->label == PROTOBUF_C_LABEL_REPEATED)
		return list_count(m, fd) > 0;
	if (fd->flags & PROTOBUF_C_FIELD_FLAG_ONEOF)
		return *(const uint32_t *) (base + fd->quantifier_offset) == fd->id;
	if (fd->type == PROTOBUF_C_TYPE_MESSAGE)
		return *(const void *const *) p != NULL;
	if (fd->label == PROTOBUF_C_LABEL_REQUIRED)
		return 1;
	if (fd->label == PROTOBUF_C_LABEL_OPTIONAL) {
		/* explicit presence: a pointer, or a has_ flag */
		if (fd->type == PROTOBUF_C_TYPE_STRING) {
			const char *s = *(const char *const *) p;

			return s != NULL && s != fd->default_value;
		}
		return *(const protobuf_c_boolean *) (base + fd->quantifier_offset) != 0;
	}
	/* implicit presence: set unless it is the zero of its type */
	switch (fd->type) {
	case PROTOBUF_C_TYPE_STRING: {
		const char *s = *(const char *const *) p;

		return s != NULL && s[0] != 0;
	}
	case PROTOBUF_C_TYPE_BYTES:
		return ((const ProtobufCBinaryData *) p)->len > 0;
	case PROTOBUF_C_TYPE_BOOL:
		return *(const protobuf_c_boolean *) p != 0;
	case PROTOBUF_C_TYPE_FLOAT:
		return *(const float *) p != 0;
	case PROTOBUF_C_TYPE_DOUBLE:
		return *(const double *) p != 0;
	default: {
		size_t n = scalar_size(fd->type), i;

		for (i = 0; i < n; i++)
			if (((const unsigned char *) p)[i] != 0)
				return 1;
		return 0;
	}
	}
}

/* ---- the value of a field ---- */

Value
cel_field_value(CelCtx *c, const ProtobufCMessage *m, const ProtobufCFieldDescriptor *fd)
{
	const char *base = (const char *) m;

	if (fd->label != PROTOBUF_C_LABEL_REPEATED) {
		if (fd->flags & PROTOBUF_C_FIELD_FLAG_ONEOF && *(const uint32_t *) (base + fd->quantifier_offset) != fd->id &&
		    fd->type != PROTOBUF_C_TYPE_MESSAGE) {
			/* a member of a oneof that is not the one that is set: the zero of its type */
			static const unsigned char zero[sizeof(ProtobufCBinaryData) + 8];

			return element_value(c, fd, zero);
		}
		return element_value(c, fd, base + fd->offset);
	}
	{
		size_t n = list_count(m, fd), i, es = scalar_size(fd->type);
		const char *arr = *(const char *const *) (base + fd->offset);
		Value r = vnull();

		if (fd->flags & PROTOBUF_C_FIELD_FLAG_MAP) {
			const ProtobufCMessageDescriptor *ed = fd->descriptor;
			const ProtobufCFieldDescriptor *kf = find_field(ed, "key"), *vf = find_field(ed, "value");
			CelMap *map = cel_alloc(c->a, sizeof *map);

			if (map == NULL || kf == NULL || vf == NULL)
				return cel_error(c, "out of memory");
			map->n = n;
			if (n > 0) {
				map->keys = cel_alloc(c->a, n * sizeof(Value));
				map->values = cel_alloc(c->a, n * sizeof(Value));
				if (map->keys == NULL || map->values == NULL)
					return cel_error(c, "out of memory");
			}
			for (i = 0; i < n; i++) {
				const ProtobufCMessage *e = ((const ProtobufCMessage *const *) arr)[i];

				map->keys[i] = element_value(c, kf, field_ptr(e, kf));
				map->values[i] = element_value(c, vf, field_ptr(e, vf));
			}
			r.k = V_MAP;
			r.v.map = map;
			return r;
		}
		{
			CelList *list = cel_alloc(c->a, sizeof *list);

			if (list == NULL)
				return cel_error(c, "out of memory");
			list->n = n;
			if (n > 0 && (list->items = cel_alloc(c->a, n * sizeof(Value))) == NULL)
				return cel_error(c, "out of memory");
			for (i = 0; i < n; i++)
				list->items[i] = element_value(c, fd, arr + i * es);
			r.k = V_LIST;
			r.v.list = list;
			return r;
		}
	}
}

Value
cel_message_select(CelCtx *c, const ProtobufCMessage *m, const char *field, int test_only)
{
	const ProtobufCFieldDescriptor *fd = find_field(m->descriptor, field);
	Value r = vnull();

	if (fd == NULL)
		return cel_error(c, "no such field: %s", field);
	if (test_only) {
		r.k = V_BOOL;
		r.v.b = field_set(m, fd);
		return r;
	}
	return cel_field_value(c, m, fd);
}
