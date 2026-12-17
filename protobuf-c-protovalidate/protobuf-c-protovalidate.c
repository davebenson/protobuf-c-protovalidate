/*
 * The report of a validation, the path of the field being checked, and the
 * small functions that the code of protoc-gen-c-protovalidate calls.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "protobuf-c-protovalidate.h"

struct ProtobufCValidation {
	unsigned flags;
	ProtobufCViolation *violations;
	size_t n, cap;
	ProtobufCValidationFrame *top;	/* the innermost frame: they are on the stack of the validators */
	int for_key;
	int oom;
	char *error;			/* the first runtime error */
};

ProtobufCValidation *
protobuf_c_validation_new(unsigned flags)
{
	ProtobufCValidation *v = calloc(1, sizeof(*v));

	if (v != NULL)
		v->flags = flags;
	return v;
}

static void
free_violation(ProtobufCViolation *x)
{
	size_t k;

	for (k = 0; k < x->n_path; k++)
		if (x->path[k].kind == PROTOBUF_C_PATH_NAME || x->path[k].kind == PROTOBUF_C_PATH_KEY_STRING)
			free((char *) x->path[k].name);
	free(x->path);
	free(x->field_path);
	free(x->rule_id);
	free(x->rule_path);
	free(x->message);
}

void
protobuf_c_validation_clear(ProtobufCValidation *v)
{
	size_t i;

	for (i = 0; i < v->n; i++) {
		free_violation(&v->violations[i]);
	}
	v->n = 0;
	v->top = NULL;
	v->for_key = 0;
	v->oom = 0;
	free(v->error);
	v->error = NULL;
}

void
protobuf_c_validation_free(ProtobufCValidation *v)
{
	if (v == NULL)
		return;
	protobuf_c_validation_clear(v);
	free(v->violations);
	free(v);
}

size_t
protobuf_c_validation_n_violations(const ProtobufCValidation *v)
{
	return v->n;
}

const ProtobufCViolation *
protobuf_c_validation_violation(const ProtobufCValidation *v, size_t i)
{
	return i < v->n ? &v->violations[i] : NULL;
}

int
protobuf_c_validation_out_of_memory(const ProtobufCValidation *v)
{
	return v->oom;
}

int
protobuf_c_validation_stopped(const ProtobufCValidation *v)
{
	/* an error of the check ends it, however many violations are wanted */
	return v->error != NULL || ((v->flags & PROTOBUF_C_VALIDATION_FAIL_FAST) != 0 && v->n > 0);
}

void
protobuf_c_validation_set_error(ProtobufCValidation *v, const char *message)
{
	if (v->error != NULL)
		return;			/* the first one */
	v->error = strdup(message);
	if (v->error == NULL)
		v->oom = 1;
}

const char *
protobuf_c_validation_error(const ProtobufCValidation *v)
{
	return v->error;
}

ProtobufCValidateFn
protobuf_c_validator_find(const ProtobufCValidatorEntry *table, size_t n,
			  const ProtobufCMessageDescriptor *descriptor)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (table[i].descriptor == descriptor)
			return table[i].validate;
	return NULL;
}

/* ---- the path: frames on the stack of the validators ---- */

void
protobuf_c_validation_enter(ProtobufCValidation *v, ProtobufCValidationFrame *f)
{
	f->up = v->top;
	f->kind = PROTOBUF_C_FRAME_NAME;
	f->u.name = NULL;
	v->top = f;
}

void
protobuf_c_validation_leave(ProtobufCValidation *v, const ProtobufCValidationFrame *f)
{
	v->top = f->up;			/* also drops the frames of the validator that returned early */
}

void
protobuf_c_validation_set_for_key(ProtobufCValidation *v, int for_key)
{
	v->for_key = for_key;
}

/* ---- violations ---- */

/* The elements of the path of the frames, root first, with copies of the strings (the keys are
 * gone when validation is over). Only for a violation: nothing is allocated before one. */
static int
build_path(const ProtobufCValidation *v, ProtobufCViolation *x)
{
	const ProtobufCValidationFrame *f;
	size_t n = 0, i;

	for (f = v->top; f != NULL; f = f->up)
		if (f->kind != PROTOBUF_C_FRAME_NAME || f->u.name != NULL)
			n++;
	x->path = calloc(n ? n : 1, sizeof(*x->path));
	if (x->path == NULL)
		return 0;
	x->n_path = n;
	i = n;
	for (f = v->top; f != NULL; f = f->up) {
		ProtobufCPathElement *e;

		if (f->kind == PROTOBUF_C_FRAME_NAME && f->u.name == NULL)
			continue;
		e = &x->path[--i];
		switch (f->kind) {
		case PROTOBUF_C_FRAME_NAME:
			e->kind = PROTOBUF_C_PATH_NAME;
			e->name = strdup(f->u.name);
			if (e->name == NULL)
				return 0;
			break;
		case PROTOBUF_C_FRAME_KEY_STRING:
			e->kind = PROTOBUF_C_PATH_KEY_STRING;
			e->name = strdup(f->u.key_string != NULL ? f->u.key_string : "");
			if (e->name == NULL)
				return 0;
			break;
		case PROTOBUF_C_FRAME_INDEX:
			e->kind = PROTOBUF_C_PATH_INDEX;
			e->index = f->u.index;
			break;
		case PROTOBUF_C_FRAME_KEY_INT:
			e->kind = PROTOBUF_C_PATH_KEY_INT;
			e->key_int = f->u.key_int;
			break;
		case PROTOBUF_C_FRAME_KEY_UINT:
			e->kind = PROTOBUF_C_PATH_KEY_UINT;
			e->index = f->u.key_uint;
			break;
		case PROTOBUF_C_FRAME_KEY_BOOL:
			e->kind = PROTOBUF_C_PATH_KEY_BOOL;
			e->key_int = f->u.key_int != 0;
			break;
		}
	}
	return 1;
}

/* the path as text: `name`, `a.b[2].c`, `labels["env"]` (a "\" or "\"" in a key has a "\" before it) */
static char *
path_text(const ProtobufCViolation *x)
{
	size_t i, cap = 1, n = 0;
	char *out;

	for (i = 0; i < x->n_path; i++) {
		const ProtobufCPathElement *e = &x->path[i];

		cap += e->kind == PROTOBUF_C_PATH_NAME ? strlen(e->name) + 1
			: e->kind == PROTOBUF_C_PATH_KEY_STRING ? 2 * strlen(e->name) + 4 : 40;
	}
	out = malloc(cap);
	if (out == NULL)
		return NULL;
	for (i = 0; i < x->n_path; i++) {
		const ProtobufCPathElement *e = &x->path[i];

		switch (e->kind) {
		case PROTOBUF_C_PATH_NAME:
			n += (size_t) snprintf(out + n, cap - n, "%s%s", n > 0 ? "." : "", e->name);
			break;
		case PROTOBUF_C_PATH_INDEX:
			n += (size_t) snprintf(out + n, cap - n, "[%llu]", (unsigned long long) e->index);
			break;
		case PROTOBUF_C_PATH_KEY_INT:
			n += (size_t) snprintf(out + n, cap - n, "[%lld]", (long long) e->key_int);
			break;
		case PROTOBUF_C_PATH_KEY_UINT:
			n += (size_t) snprintf(out + n, cap - n, "[%llu]", (unsigned long long) e->index);
			break;
		case PROTOBUF_C_PATH_KEY_BOOL:
			n += (size_t) snprintf(out + n, cap - n, "%s", e->key_int ? "[true]" : "[false]");
			break;
		case PROTOBUF_C_PATH_KEY_STRING: {
			const char *c;

			out[n++] = '[';
			out[n++] = '"';
			for (c = e->name; *c != 0; c++) {
				if (*c == '"' || *c == '\\')
					out[n++] = '\\';
				out[n++] = *c;
			}
			out[n++] = '"';
			out[n++] = ']';
			break;
		}
		}
	}
	out[n] = 0;
	return out;
}

void
protobuf_c_validation_add(ProtobufCValidation *v, const char *rule_id, const char *rule_path,
			  const char *message)
{
	ProtobufCViolation *x;

	if (v->n == v->cap) {
		size_t cap = v->cap ? v->cap * 2 : 8;
		ProtobufCViolation *p = realloc(v->violations, cap * sizeof(*p));

		if (p == NULL) {
			v->oom = 1;
			return;
		}
		v->violations = p;
		v->cap = cap;
	}
	x = &v->violations[v->n];
	memset(x, 0, sizeof(*x));
	x->rule_id = strdup(rule_id);
	x->rule_path = strdup(rule_path);
	x->message = strdup(message);
	x->for_key = v->for_key;
	if (!build_path(v, x) || (x->field_path = path_text(x)) == NULL || x->rule_id == NULL ||
	    x->rule_path == NULL || x->message == NULL) {
		free_violation(x);
		v->oom = 1;
		return;
	}
	v->n++;
}

void
protobuf_c_validation_addf(ProtobufCValidation *v, const char *rule_id, const char *rule_path,
			   const char *fmt, ...)
{
	char small[256], *big = NULL;
	va_list ap, ap2;
	int n;

	va_start(ap, fmt);
	va_copy(ap2, ap);
	n = vsnprintf(small, sizeof small, fmt, ap);
	va_end(ap);
	if (n >= 0 && (size_t) n < sizeof small) {
		protobuf_c_validation_add(v, rule_id, rule_path, small);
	} else if (n >= 0 && (big = malloc((size_t) n + 1)) != NULL) {
		vsnprintf(big, (size_t) n + 1, fmt, ap2);
		protobuf_c_validation_add(v, rule_id, rule_path, big);
		free(big);
	} else {
		v->oom = 1;
	}
	va_end(ap2);
}

char *
protobuf_c_validation_to_string(const ProtobufCValidation *v)
{
	size_t i, cap = 1, n = 0;
	char *out;

	for (i = 0; i < v->n; i++)
		cap += strlen(v->violations[i].field_path) + strlen(v->violations[i].message) +
		       strlen(v->violations[i].rule_id) + 16;
	out = malloc(cap);
	if (out == NULL)
		return NULL;
	for (i = 0; i < v->n; i++) {
		const ProtobufCViolation *x = &v->violations[i];

		n += (size_t) snprintf(out + n, cap - n, "%s%s%s%s (%s)\n", x->field_path,
				       x->field_path[0] ? ": " : "", x->for_key ? "key " : "",
				       x->message, x->rule_id);
	}
	out[n] = 0;
	return out;
}

/* ---- values ---- */

size_t
protobuf_c_validate_utf8_length(const char *s)
{
	size_t n = 0;

	for (; *s != 0; s++)
		if (((unsigned char) *s & 0xc0) != 0x80)
			n++;
	return n;
}

int
protobuf_c_validate_bytes_has_prefix(const ProtobufCBinaryData *d, const void *prefix, size_t n)
{
	return d->len >= n && (n == 0 || memcmp(d->data, prefix, n) == 0);
}

int
protobuf_c_validate_bytes_has_suffix(const ProtobufCBinaryData *d, const void *suffix, size_t n)
{
	return d->len >= n && (n == 0 || memcmp(d->data + d->len - n, suffix, n) == 0);
}

int
protobuf_c_validate_bytes_contains(const ProtobufCBinaryData *d, const void *needle, size_t n)
{
	size_t i;

	if (n == 0)
		return 1;
	for (i = 0; i + n <= d->len; i++)
		if (d->data[i] == ((const uint8_t *) needle)[0] && memcmp(d->data + i, needle, n) == 0)
			return 1;
	return 0;
}

int
protobuf_c_validate_bytes_equal(const ProtobufCBinaryData *d, const void *p, size_t n)
{
	return d->len == n && (n == 0 || memcmp(d->data, p, n) == 0);
}

#define UNIQUE_SCALAR(name, T, lt) \
static int cmp_##name(const void *a, const void *b) \
{ \
	T x = *(const T *) a, y = *(const T *) b; \
	return lt(x, y) ? -1 : lt(y, x) ? 1 : 0; \
} \
int protobuf_c_validate_unique_##name(const T *a, size_t n) \
{ \
	T *c; \
	size_t i; \
	int unique = 1; \
	if (n < 2) \
		return 1; \
	c = malloc(n * sizeof(T)); \
	if (c == NULL) \
		return 1;	/* cannot tell: not a violation */ \
	memcpy(c, a, n * sizeof(T)); \
	qsort(c, n, sizeof(T), cmp_##name); \
	for (i = 1; i < n; i++) \
		if (c[i] == c[i - 1]) { \
			unique = 0; \
			break; \
		} \
	free(c); \
	return unique; \
}

#define INT_LT(x, y) ((x) < (y))
/* NaN sorts last and is never equal to anything, so a NaN is never a duplicate */
#define FLOAT_LT(x, y) ((x) < (y) || ((y) != (y) && (x) == (x)))

UNIQUE_SCALAR(i32, int32_t, INT_LT)
UNIQUE_SCALAR(u32, uint32_t, INT_LT)
UNIQUE_SCALAR(i64, int64_t, INT_LT)
UNIQUE_SCALAR(u64, uint64_t, INT_LT)
UNIQUE_SCALAR(f32, float, FLOAT_LT)
UNIQUE_SCALAR(f64, double, FLOAT_LT)

int
protobuf_c_validate_unique_bool(const protobuf_c_boolean *a, size_t n)
{
	if (n > 2)
		return 0;
	return n < 2 || (a[0] != 0) != (a[1] != 0);
}

static int
cmp_string(const void *a, const void *b)
{
	return strcmp(*(const char *const *) a, *(const char *const *) b);
}

int
protobuf_c_validate_unique_string(char *const *a, size_t n)
{
	const char **c;
	size_t i;
	int unique = 1;

	if (n < 2)
		return 1;
	c = malloc(n * sizeof(*c));
	if (c == NULL)
		return 1;
	for (i = 0; i < n; i++)
		c[i] = a[i] != NULL ? a[i] : "";
	qsort(c, n, sizeof(*c), cmp_string);
	for (i = 1; i < n; i++)
		if (strcmp(c[i], c[i - 1]) == 0) {
			unique = 0;
			break;
		}
	free(c);
	return unique;
}

static int
cmp_bytes(const void *a, const void *b)
{
	const ProtobufCBinaryData *x = a, *y = b;
	int r;

	if (x->len != y->len)
		return x->len < y->len ? -1 : 1;
	r = x->len == 0 ? 0 : memcmp(x->data, y->data, x->len);
	return r;
}

int
protobuf_c_validate_unique_bytes(const ProtobufCBinaryData *a, size_t n)
{
	ProtobufCBinaryData *c;
	size_t i;
	int unique = 1;

	if (n < 2)
		return 1;
	c = malloc(n * sizeof(*c));
	if (c == NULL)
		return 1;
	memcpy(c, a, n * sizeof(*c));
	qsort(c, n, sizeof(*c), cmp_bytes);
	for (i = 1; i < n; i++)
		if (cmp_bytes(&c[i], &c[i - 1]) == 0) {
			unique = 0;
			break;
		}
	free(c);
	return unique;
}

int
protobuf_c_validate_is_default(const ProtobufCMessageDescriptor *d, unsigned id, const void *value)
{
	unsigned i;

	for (i = 0; i < d->n_fields; i++)
		if (d->fields[i].id == id)
			return d->fields[i].default_value == value;
	return 0;
}

/* ---- time ---- */

#include <time.h>

int
protobuf_c_validate_cmp_time(int64_t s1, int32_t n1, int64_t s2, int32_t n2)
{
	if (s1 != s2)
		return s1 < s2 ? -1 : 1;
	return n1 < n2 ? -1 : n1 > n2;
}

static void (*now_fn)(int64_t *, int32_t *);

void
protobuf_c_validate_set_now(void (*now)(int64_t *seconds, int32_t *nanos))
{
	now_fn = now;
}

void
protobuf_c_validate_now(int64_t *s, int32_t *n)
{
	struct timespec ts;

	if (now_fn != NULL) {
		now_fn(s, n);
		return;
	}
	clock_gettime(CLOCK_REALTIME, &ts);
	*s = (int64_t) ts.tv_sec;
	*n = (int32_t) ts.tv_nsec;
}

int
protobuf_c_validate_cmp_now(int64_t seconds, int32_t nanos)
{
	int64_t s;
	int32_t n;

	protobuf_c_validate_now(&s, &n);
	return protobuf_c_validate_cmp_time(seconds, nanos, s, n);
}

int
protobuf_c_validate_time_within(int64_t seconds, int32_t nanos, int64_t within_s, int32_t within_n)
{
	int64_t s, ds;
	int32_t n, dn;

	protobuf_c_validate_now(&s, &n);
	ds = seconds - s;
	dn = nanos - n;
	if (dn < 0) {
		ds--;
		dn += 1000000000;
	}
	if (ds < 0) {			/* the distance, whichever way */
		ds = -ds - 1;
		dn = dn == 0 ? 0 : 1000000000 - dn;
		if (dn == 0)
			ds++;
	}
	return protobuf_c_validate_cmp_time(ds, dn, within_s, within_n) <= 0;
}

/* ---- strings and field masks ---- */

int
protobuf_c_validate_string_in(const char *s, const char *const *list, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (strcmp(s, list[i]) == 0)
			return 1;
	return 0;
}

int
protobuf_c_validate_strings_equal(char *const *a, size_t n, const char *const *b, size_t m)
{
	size_t i;

	if (n != m)
		return 0;
	for (i = 0; i < n; i++)
		if (strcmp(a[i], b[i]) != 0)
			return 0;
	return 1;
}

/* is `p` one of the `n` paths or below one (`p` starts with it and a dot)? */
static int
path_covered(const char *p, const char *const *list, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++) {
		size_t len = strlen(list[i]);

		if (strcmp(p, list[i]) == 0 || (strncmp(p, list[i], len) == 0 && p[len] == '.'))
			return 1;
	}
	return 0;
}

int
protobuf_c_validate_paths_in(char *const *paths, size_t n, const char *const *allowed, size_t m)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (!path_covered(paths[i], allowed, m))
			return 0;
	return 1;
}

int
protobuf_c_validate_paths_not_in(char *const *paths, size_t n, const char *const *blocked, size_t m)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (path_covered(paths[i], blocked, m))
			return 0;
	return 1;
}
