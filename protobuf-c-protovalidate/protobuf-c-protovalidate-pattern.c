/*
 * `pattern`: a regular expression of RE2's syntax, matched by PCRE2 (what the two share is nearly
 * all that people write). The library is built with PCRE2 if it was found (PROTOBUF_C_VALIDATE_HAVE_PCRE2);
 * without it, a pattern cannot be checked, which is an error of the check.
 */
#include <stdint.h>
#include <string.h>

#include "protobuf-c-protovalidate.h"

/* the same as the one in protobuf-c-protovalidate-formats.c, for the callers outside it */
int
protobuf_c_validate_is_utf8(const char *s, size_t len)
{
	const unsigned char *p = (const unsigned char *) s;
	size_t i = 0;

	while (i < len) {
		unsigned char c = p[i];

		if (c < 0x80) {
			i++;
		} else if (c >= 0xc2 && c <= 0xdf) {
			if (i + 1 >= len || (p[i + 1] & 0xc0) != 0x80)
				return 0;
			i += 2;
		} else if (c >= 0xe0 && c <= 0xef) {
			if (i + 2 >= len || (p[i + 1] & 0xc0) != 0x80 || (p[i + 2] & 0xc0) != 0x80)
				return 0;
			if ((c == 0xe0 && p[i + 1] < 0xa0) || (c == 0xed && p[i + 1] >= 0xa0))
				return 0;
			i += 3;
		} else if (c >= 0xf0 && c <= 0xf4) {
			if (i + 3 >= len || (p[i + 1] & 0xc0) != 0x80 || (p[i + 2] & 0xc0) != 0x80 ||
			    (p[i + 3] & 0xc0) != 0x80)
				return 0;
			if ((c == 0xf0 && p[i + 1] < 0x90) || (c == 0xf4 && p[i + 1] >= 0x90))
				return 0;
			i += 4;
		} else {
			return 0;
		}
	}
	return 1;
}

#ifdef PROTOBUF_C_VALIDATE_HAVE_PCRE2

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
#include <stdlib.h>

/* a pattern that goes on this long (backtracking steps) is given up on: not a way to stall a server */
#define MATCH_LIMIT 2000000

enum { UNTRIED = 0, COMPILING = 1, COMPILED = 2, BAD = 3 };

typedef struct {
	pcre2_code *re;
	pcre2_match_context *mctx;
} Compiled;

static Compiled *
compile_pattern(const char *pattern)
{
	int err;
	PCRE2_SIZE off;
	Compiled *c = calloc(1, sizeof *c);

	if (c == NULL)
		return NULL;
	/* RE2 is UTF-8, with `$` at the very end of the text only, and \d \w \s of ASCII */
	c->re = pcre2_compile((PCRE2_SPTR) pattern, PCRE2_ZERO_TERMINATED, PCRE2_UTF | PCRE2_DOLLAR_ENDONLY,
			      &err, &off, NULL);
	if (c->re == NULL) {
		free(c);
		return NULL;
	}
	c->mctx = pcre2_match_context_create(NULL);
	if (c->mctx != NULL)
		pcre2_set_match_limit(c->mctx, MATCH_LIMIT);
	return c;
}

void
protobuf_c_validate_pattern_free(ProtobufCValidatePattern *p)
{
	Compiled *c = p->code;

	if (c != NULL) {
		pcre2_code_free(c->re);
		if (c->mctx != NULL)
			pcre2_match_context_free(c->mctx);
		free(c);
	}
	p->code = NULL;
	p->state = UNTRIED;
}

int
protobuf_c_validate_pattern_matches(ProtobufCValidatePattern *p, const char *s, size_t len, const char **error)
{
	int state = __atomic_load_n(&p->state, __ATOMIC_ACQUIRE);
	Compiled *c;
	pcre2_match_data *md;
	int rc;

	if (state == UNTRIED || state == COMPILING) {
		int expected = UNTRIED;

		if (__atomic_compare_exchange_n(&p->state, &expected, COMPILING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
			c = compile_pattern(p->pattern);
			p->code = c;
			__atomic_store_n(&p->state, c != NULL ? COMPILED : BAD, __ATOMIC_RELEASE);
		} else {
			while (__atomic_load_n(&p->state, __ATOMIC_ACQUIRE) == COMPILING)
				;		/* another thread is at it: a moment */
		}
		state = __atomic_load_n(&p->state, __ATOMIC_ACQUIRE);
	}
	if (state != COMPILED) {
		*error = "the regular expression does not compile";
		return -1;
	}
	c = p->code;
	md = pcre2_match_data_create(1, NULL);
	if (md == NULL) {
		*error = "out of memory";
		return -1;
	}
	rc = pcre2_match(c->re, (PCRE2_SPTR) s, len, 0, 0, md, c->mctx);
	pcre2_match_data_free(md);
	if (rc >= 0)
		return 1;
	if (rc == PCRE2_ERROR_NOMATCH)
		return 0;
	*error = rc == PCRE2_ERROR_MATCHLIMIT ? "the regular expression took too long on this value"
					       : "the value cannot be matched (not UTF-8?)";
	return -1;
}

#else /* no PCRE2 */

void
protobuf_c_validate_pattern_free(ProtobufCValidatePattern *p)
{
	(void) p;
}

int
protobuf_c_validate_pattern_matches(ProtobufCValidatePattern *p, const char *s, size_t len, const char **error)
{
	(void) p; (void) s; (void) len;
	*error = "built without PCRE2: a pattern cannot be checked";
	return -1;
}

#endif
