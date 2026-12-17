/*
 * Validation of messages by the rules of protovalidate (buf.validate): what
 * the code made by protoc-gen-c-protovalidate (validate/README.md) uses to report,
 * and what a program uses to read the report.
 *
 *     // person.proto: string name = 1 [(buf.validate.field).string.min_len = 1];
 *     ProtobufCValidation *v = protobuf_c_validation_new(0);
 *     if (example__person__validate(person, v) != 0) {
 *         char *text = protobuf_c_validation_to_string(v);
 *         fputs(text, stderr);               // "name: must be at least 1 characters (string.min_len)"
 *         free(text);
 *     }
 *     protobuf_c_validation_free(v);
 */
#ifndef PROTOBUF_C_VALIDATE_H
#define PROTOBUF_C_VALIDATE_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <protobuf-c/protobuf-c.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One element of the path of a field: a name, or the subscript of the name before it. */
typedef enum {
	PROTOBUF_C_PATH_NAME,		/**< a field: `name` */
	PROTOBUF_C_PATH_INDEX,		/**< an item of a repeated field: `index` */
	PROTOBUF_C_PATH_KEY_STRING,	/**< an entry of a map with string keys: `key_string` */
	PROTOBUF_C_PATH_KEY_INT,	/**< ... with signed integer keys: `key_int` */
	PROTOBUF_C_PATH_KEY_UINT,	/**< ... with unsigned integer keys: `key_uint` */
	PROTOBUF_C_PATH_KEY_BOOL	/**< ... with bool keys: `key_int` is 0 or 1 */
} ProtobufCPathKind;

typedef struct ProtobufCPathElement {
	ProtobufCPathKind kind;
	const char *name;		/**< PATH_NAME and PATH_KEY_STRING (the key) */
	uint64_t index;			/**< PATH_INDEX, PATH_KEY_UINT */
	int64_t key_int;		/**< PATH_KEY_INT, PATH_KEY_BOOL */
} ProtobufCPathElement;

/** One rule that a message breaks. */
typedef struct ProtobufCViolation {
	/** The field, as a path: `name`, `address.street`, `phones[2].number`,
	 *  `labels["env"]` (a map's key), `ids[1]`; empty for the message itself. */
	char *field_path;
	/** The rule, as protovalidate names it: `string.min_len`, `int32.gt_lt`,
	 *  `required`, `repeated.unique`... */
	char *rule_id;
	/** The rule that is broken, as a path into the rules of the field, as
	 *  protovalidate's `Violation.rule` has it: `int32.gt` (for rule_id `int32.gt_lt`),
	 *  `map.keys.string.min_len`, `repeated.items.string.min_len`, `required`. */
	char *rule_path;
	/** A sentence for a person: `must be at least 3 characters`. */
	char *message;
	/** The path of the field in parts (the names and subscripts of field_path),
	 *  for a program that wants field numbers or its own format. */
	ProtobufCPathElement *path;
	size_t n_path;
	/** The rule is of the key of a map entry, not of its value. */
	int for_key;
} ProtobufCViolation;

/** What a validation found; made by protobuf_c_validation_new(). */
typedef struct ProtobufCValidation ProtobufCValidation;

/** Flags of protobuf_c_validation_new(). */
#define PROTOBUF_C_VALIDATION_FAIL_FAST 1	/**< stop at the first violation */

/** A report for one or more validations (NULL if memory is short). */
ProtobufCValidation *protobuf_c_validation_new(unsigned flags);
/** Forget the violations, to use the report again. */
void protobuf_c_validation_clear(ProtobufCValidation *v);
void protobuf_c_validation_free(ProtobufCValidation *v);

size_t protobuf_c_validation_n_violations(const ProtobufCValidation *v);
/** The `i`th violation, in the order found; valid until the report is cleared or freed. */
const ProtobufCViolation *protobuf_c_validation_violation(const ProtobufCValidation *v, size_t i);
/**
 * A rule that could not be checked at all (`bytes.pattern` of bytes that are not UTF-8; a regular
 * expression that went on too long): not a violation of the message, but an error of the check. The
 * validator returns -1 for it, and this says why; NULL if there was none. Only the first is kept.
 */
const char *protobuf_c_validation_error(const ProtobufCValidation *v);
/** True if memory was short at some point: the violations may be fewer than there were. */
int protobuf_c_validation_out_of_memory(const ProtobufCValidation *v);
/** One line for each violation (`field: message (rule_id)`); to give to free(). */
char *protobuf_c_validation_to_string(const ProtobufCValidation *v);

/**
 * The function that protoc-gen-c-protovalidate makes for a message type: adds the
 * violations of `message` (and of the messages in it) to `v`, and returns 0 if
 * there are none (of this call's: `v` may have more from before), else -1.
 */
typedef int (*ProtobufCValidateFn)(const ProtobufCMessage *message, ProtobufCValidation *v);

/** An entry of the table that each generated file has (`<file>__validators`). */
typedef struct ProtobufCValidatorEntry {
	const ProtobufCMessageDescriptor *descriptor;
	ProtobufCValidateFn validate;
} ProtobufCValidatorEntry;

/** The validator of a message's type in `table`, or NULL. */
ProtobufCValidateFn protobuf_c_validator_find(const ProtobufCValidatorEntry *table, size_t n,
					      const ProtobufCMessageDescriptor *descriptor);

/* ---- for the generated code ---- */

/**
 * The path of the field that is being checked is a list of frames on the stack of the validators
 * (nothing is allocated until a violation is recorded: then the path is made from them). A validator
 * has a frame of its own, `enter`ed on the way in and `leave`d on the way out, whose name it sets to the
 * field it is at; a list or a map has another for the subscript, set for each item.
 */
typedef enum {
	PROTOBUF_C_FRAME_NAME,		/**< a field: `u.name` (NULL: none: a rule of the message itself) */
	PROTOBUF_C_FRAME_INDEX,		/**< an item of a list */
	PROTOBUF_C_FRAME_KEY_STRING,	/**< an entry of a map, by its key */
	PROTOBUF_C_FRAME_KEY_INT,
	PROTOBUF_C_FRAME_KEY_UINT,
	PROTOBUF_C_FRAME_KEY_BOOL
} ProtobufCValidationFrameKind;

typedef struct ProtobufCValidationFrame ProtobufCValidationFrame;
struct ProtobufCValidationFrame {
	ProtobufCValidationFrame *up;	/**< private */
	ProtobufCValidationFrameKind kind;
	union {
		const char *name;
		const char *key_string;
		uint64_t index;
		int64_t key_int;
		uint64_t key_uint;
	} u;
};

/** Put `f` at the top of the stack of frames (as a name, with none set). */
void protobuf_c_validation_enter(ProtobufCValidation *v, ProtobufCValidationFrame *f);
/** Take `f` off, and whatever is above it (a validator that returns early does not pop its own). */
void protobuf_c_validation_leave(ProtobufCValidation *v, const ProtobufCValidationFrame *f);

static inline void
protobuf_c_validation_frame_name(ProtobufCValidationFrame *f, const char *name)
{
	f->kind = PROTOBUF_C_FRAME_NAME;
	f->u.name = name;
}
static inline void
protobuf_c_validation_frame_index(ProtobufCValidationFrame *f, uint64_t index)
{
	f->kind = PROTOBUF_C_FRAME_INDEX;
	f->u.index = index;
}
static inline void
protobuf_c_validation_frame_key_string(ProtobufCValidationFrame *f, const char *key)
{
	f->kind = PROTOBUF_C_FRAME_KEY_STRING;
	f->u.key_string = key;
}
static inline void
protobuf_c_validation_frame_key_int(ProtobufCValidationFrame *f, int64_t key)
{
	f->kind = PROTOBUF_C_FRAME_KEY_INT;
	f->u.key_int = key;
}
static inline void
protobuf_c_validation_frame_key_uint(ProtobufCValidationFrame *f, uint64_t key)
{
	f->kind = PROTOBUF_C_FRAME_KEY_UINT;
	f->u.key_uint = key;
}
static inline void
protobuf_c_validation_frame_key_bool(ProtobufCValidationFrame *f, int key)
{
	f->kind = PROTOBUF_C_FRAME_KEY_BOOL;
	f->u.key_int = key != 0;
}

/** Violations from now are of a map's key (`for_key`), until set to 0 again. */
void protobuf_c_validation_set_for_key(ProtobufCValidation *v, int for_key);
void protobuf_c_validation_set_error(ProtobufCValidation *v, const char *message);
void protobuf_c_validation_add(ProtobufCValidation *v, const char *rule_id, const char *rule_path,
			       const char *message);
void protobuf_c_validation_addf(ProtobufCValidation *v, const char *rule_id, const char *rule_path,
				const char *fmt, ...) __attribute__((format(printf, 4, 5)));
/** Is it over: fail-fast, and a violation has been found. */
int protobuf_c_validation_stopped(const ProtobufCValidation *v);

/** Is `value` the default that protobuf-c puts in the field `id` of a message that does not set it? */
int protobuf_c_validate_is_default(const ProtobufCMessageDescriptor *d, unsigned id, const void *value);
/** The number of characters (code points) in a UTF-8 string. */
size_t protobuf_c_validate_utf8_length(const char *s);
int protobuf_c_validate_bytes_has_prefix(const ProtobufCBinaryData *d, const void *prefix, size_t n);
int protobuf_c_validate_bytes_has_suffix(const ProtobufCBinaryData *d, const void *suffix, size_t n);
int protobuf_c_validate_bytes_contains(const ProtobufCBinaryData *d, const void *needle, size_t n);
int protobuf_c_validate_bytes_equal(const ProtobufCBinaryData *d, const void *p, size_t n);
/** 1 if no two of the `n` values are equal (the values are not changed; O(n log n)). */
int protobuf_c_validate_unique_i32(const int32_t *a, size_t n);
int protobuf_c_validate_unique_u32(const uint32_t *a, size_t n);
int protobuf_c_validate_unique_i64(const int64_t *a, size_t n);
int protobuf_c_validate_unique_u64(const uint64_t *a, size_t n);
int protobuf_c_validate_unique_f32(const float *a, size_t n);
int protobuf_c_validate_unique_f64(const double *a, size_t n);
int protobuf_c_validate_unique_bool(const protobuf_c_boolean *a, size_t n);
int protobuf_c_validate_unique_string(char *const *a, size_t n);
int protobuf_c_validate_unique_bytes(const ProtobufCBinaryData *a, size_t n);

/* ---- regular expressions (`pattern`): RE2's syntax, by PCRE2 if the library was built with it ---- */

/** A pattern, compiled when first used (by any thread) and kept. The generated code has one for each rule. */
typedef struct ProtobufCValidatePattern {
	const char *pattern;
	void *code;			/* private */
	int state;			/* private */
} ProtobufCValidatePattern;
#define PROTOBUF_C_VALIDATE_PATTERN_INIT(p) { (p), NULL, 0 }

/**
 * Does the pattern match somewhere in the `len` bytes at `s` (not anchored; `^` and `$` are those of the
 * text, as in RE2)? 1 if it does, 0 if it does not; -1 if that cannot be said (the library was built
 * without PCRE2, the pattern does not compile, the text is not UTF-8, or the match took too long): the
 * message is then `*error` (static).
 */
int protobuf_c_validate_pattern_matches(ProtobufCValidatePattern *p, const char *s, size_t len,
					const char **error);
/** Free what a pattern compiled (for one that is not kept for ever: the patterns of generated code are). */
void protobuf_c_validate_pattern_free(ProtobufCValidatePattern *p);
/** Is `s` (`len` bytes) well-formed UTF-8? */
int protobuf_c_validate_is_utf8(const char *s, size_t len);

/* ---- the well-known types: Duration and Timestamp (seconds and nanos), FieldMask ---- */

/** -1, 0 or 1 as the time (seconds, nanos) of the first is before, the same as, or after the second's. */
int protobuf_c_validate_cmp_time(int64_t s1, int32_t n1, int64_t s2, int32_t n2);
/** The same for the time now (the system clock, or what protobuf_c_validate_set_now() says). */
int protobuf_c_validate_cmp_now(int64_t seconds, int32_t nanos);
/** Is the timestamp within `within` (seconds, nanos) of now, either way? */
int protobuf_c_validate_time_within(int64_t seconds, int32_t nanos, int64_t within_s, int32_t within_n);
/** The time now, by the clock that the rules read. */
void protobuf_c_validate_now(int64_t *seconds, int32_t *nanos);
/** Replace the clock that `lt_now`, `gt_now` and `within` read, for tests (NULL: the system's). */
void protobuf_c_validate_set_now(void (*now)(int64_t *seconds, int32_t *nanos));
/** Are the two lists of strings the same? */
int protobuf_c_validate_strings_equal(char *const *a, size_t n, const char *const *b, size_t m);
/** Is every path of the mask `paths` one of `allowed` or below one (`a.b` is below `a`)? */
int protobuf_c_validate_paths_in(char *const *paths, size_t n, const char *const *allowed, size_t m);
/** Is no path of the mask one of `blocked` or below one? */
int protobuf_c_validate_paths_not_in(char *const *paths, size_t n, const char *const *blocked, size_t m);
/** Is `s` one of the `n` strings? */
int protobuf_c_validate_string_in(const char *s, const char *const *list, size_t n);

/* ---- the string formats of protovalidate: 1 if `s` has the format, else 0 ---- */

/** isEmail(): the "valid" email address of the HTML standard (atext, `@`, a domain of labels). */
int protobuf_c_validate_is_email(const char *s);
/** isHostname(): RFC 1034 labels, at most 253 characters, the last not all digits (a final dot is allowed). */
int protobuf_c_validate_is_hostname(const char *s);
/** isIp(): IPv4 (dotted decimal, no leading zeros) or IPv6 (with an optional `%zone`); `version` 0, 4 or 6. */
int protobuf_c_validate_is_ip(const char *s, int version);
/** isIpPrefix(): an address, `/` and a prefix length; `strict` also wants the bits after the prefix to be 0. */
int protobuf_c_validate_is_ip_prefix(const char *s, int version, int strict);
/** isUri(): a URI as RFC 3986 has it (a scheme is needed); isUriRef(): a URI or a relative reference. */
int protobuf_c_validate_is_uri(const char *s);
int protobuf_c_validate_is_uri_ref(const char *s);
/** isHostAndPort(): a hostname or IPv4 address, or an IPv6 address in `[]`, and `:port`; the port may be left
 *  out unless `port_required`. */
int protobuf_c_validate_is_host_and_port(const char *s, int port_required);
int protobuf_c_validate_is_uuid(const char *s);		/**< 8-4-4-4-12 hex digits */
int protobuf_c_validate_is_tuuid(const char *s);	/**< 32 hex digits */
int protobuf_c_validate_is_ulid(const char *s);
/** A protobuf name, `a.b.C` (`leading_dot`: `.a.b.C`). */
int protobuf_c_validate_is_protobuf_fqn(const char *s, int leading_dot);
/** An HTTP header name or value as the `well_known_regex` rule says; `strict` is the rule's. */
int protobuf_c_validate_is_http_header_name(const char *s, int strict);
int protobuf_c_validate_is_http_header_value(const char *s, int strict);
/** `bytes.ip`, `ipv4`, `ipv6`: the bytes are an address (`version` 0, 4 or 6); `uuid` is 16 bytes. */
int protobuf_c_validate_bytes_is_ip(const ProtobufCBinaryData *d, int version);

#ifdef __cplusplus
}
#endif

#endif /* PROTOBUF_C_VALIDATE_H */
