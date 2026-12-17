/*
 * The rules of Duration, Timestamp, Any and FieldMask (wkt.proto), with a fixed clock.
 */
#include "t/test-assert.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wkt.protovalidate.pb-c.h"

#define NOW 1000000

static void
fixed_now(int64_t *s, int32_t *n)
{
	*s = NOW;
	*n = 0;
}

static ProtobufCValidation *V;

/* what was found: "path:rule path:rule", the rule path of the first with `=` */
static char *
summary(ProtobufCValidation *v)
{
	size_t i, n = protobuf_c_validation_n_violations(v);
	char *out = calloc(1, 2048);

	for (i = 0; i < n; i++) {
		const ProtobufCViolation *x = protobuf_c_validation_violation(v, i);

		snprintf(out + strlen(out), 2048 - strlen(out), "%s%s:%s", i ? " " : "", x->field_path, x->rule_id);
	}
	return out;
}

#define EXPECT(w, want) do { \
		char *got_; \
		protobuf_c_validation_clear(V); \
		(void) validatetest__wkt__w__validate(&(w), V); \
		got_ = summary(V); \
		if (strcmp(got_, (want)) != 0) { \
			fprintf(stderr, "%s:%d: wanted [%s], got [%s]\n", __FILE__, __LINE__, (want), got_); \
			test_assert(0); \
		} \
		free(got_); \
	} while (0)

static Google__Protobuf__Duration
dur(int64_t s, int32_t n)
{
	Google__Protobuf__Duration d = GOOGLE__PROTOBUF__DURATION__INIT;

	d.seconds = s;
	d.nanos = n;
	return d;
}

static Google__Protobuf__Timestamp
ts(int64_t s, int32_t n)
{
	Google__Protobuf__Timestamp t = GOOGLE__PROTOBUF__TIMESTAMP__INIT;

	t.seconds = s;
	t.nanos = n;
	return t;
}

int
main(void)
{
	Validatetest__Wkt__W w;
	Google__Protobuf__Duration d;
	Google__Protobuf__Timestamp t;
	Google__Protobuf__Any any = GOOGLE__PROTOBUF__ANY__INIT;
	Google__Protobuf__FieldMask fm = GOOGLE__PROTOBUF__FIELD_MASK__INIT;
	Google__Protobuf__Duration items[2], *item_ptrs[2];
	char *paths[3];

	protobuf_c_validate_set_now(fixed_now);
	V = protobuf_c_validation_new(0);
	validatetest__wkt__w__init(&w);
	EXPECT(w, "");				/* nothing set: nothing to check */

	/* a range with an upper bound that is `lte`, and fractions of a second */
	w.d = &d;
	d = dur(0, 0);
	EXPECT(w, "d:duration.gt_lte");
	d = dur(1, 0);
	EXPECT(w, "");
	d = dur(10, 500000000);
	EXPECT(w, "");
	d = dur(10, 500000001);
	EXPECT(w, "d:duration.gt_lte");
	d = dur(11, 0);
	EXPECT(w, "d:duration.gt_lte");
	d = dur(-1, 0);
	EXPECT(w, "d:duration.gt_lte");
	w.d = NULL;

	/* a lower bound above the upper one: the value must be outside [10s, 20s) */
	w.dx = &d;
	d = dur(5, 0);
	EXPECT(w, "");
	d = dur(10, 0);
	EXPECT(w, "dx:duration.gte_lt_exclusive");
	d = dur(19, 999999999);
	EXPECT(w, "dx:duration.gte_lt_exclusive");
	d = dur(20, 0);
	EXPECT(w, "");
	w.dx = NULL;

	w.dc = &d;
	d = dur(5, 0);
	EXPECT(w, "");
	d = dur(5, 1);
	EXPECT(w, "dc:duration.const");
	w.dc = NULL;

	w.din = &d;
	d = dur(2, 0);
	EXPECT(w, "");
	d = dur(3, 0);
	EXPECT(w, "din:duration.in");
	w.din = NULL;

	/* the clock is fixed at NOW */
	w.past = &t;
	t = ts(NOW - 1, 0);
	EXPECT(w, "");
	t = ts(NOW, 0);
	EXPECT(w, "");
	t = ts(NOW, 1);
	EXPECT(w, "past:timestamp.lt_now");
	w.past = NULL;
	w.future = &t;
	t = ts(NOW + 1, 0);
	EXPECT(w, "");
	t = ts(NOW - 1, 999999999);
	EXPECT(w, "future:timestamp.gt_now");
	w.future = NULL;
	w.near = &t;
	t = ts(NOW + 60, 0);
	EXPECT(w, "");
	t = ts(NOW - 60, 0);
	EXPECT(w, "");
	t = ts(NOW + 60, 1);
	EXPECT(w, "near:timestamp.within");
	t = ts(NOW - 60, 1);			/* 59.999999999 s before now */
	EXPECT(w, "");
	t = ts(NOW - 61, 999999999);		/* 60.000000001 s before */
	EXPECT(w, "near:timestamp.within");
	t = ts(NOW - 61, 0);
	EXPECT(w, "near:timestamp.within");
	w.near = NULL;
	w.tr = &t;
	t = ts(1500, 0);
	EXPECT(w, "");
	t = ts(999, 999999999);
	EXPECT(w, "tr:timestamp.gte_lt");
	t = ts(2000, 0);
	EXPECT(w, "tr:timestamp.gte_lt");
	w.tr = NULL;

	any.type_url = "type.googleapis.com/a.B";
	w.a1 = &any;
	EXPECT(w, "");
	any.type_url = "type.googleapis.com/a.X";
	EXPECT(w, "a1:any.in");
	w.a1 = NULL;
	w.a2 = &any;
	EXPECT(w, "");
	any.type_url = "type.googleapis.com/a.C";
	EXPECT(w, "a2:any.not_in");
	w.a2 = NULL;

	w.fm1 = &fm;
	paths[0] = "a";
	paths[1] = "b.c";
	paths[2] = "a.x";
	fm.paths = paths;
	fm.n_paths = 3;
	EXPECT(w, "");
	paths[0] = "b";			/* b is not allowed, only b.c */
	EXPECT(w, "fm1:field_mask.in");
	paths[0] = "ab";		/* "a" does not allow "ab" */
	EXPECT(w, "fm1:field_mask.in");
	w.fm1 = NULL;
	w.fm2 = &fm;
	paths[0] = "y";
	paths[1] = "z";
	fm.n_paths = 2;
	EXPECT(w, "");
	paths[1] = "x.y";
	EXPECT(w, "fm2:field_mask.not_in");
	w.fm2 = NULL;
	w.fm3 = &fm;
	paths[0] = "a";
	paths[1] = "b";
	EXPECT(w, "");
	paths[0] = "b";
	paths[1] = "a";
	EXPECT(w, "fm3:field_mask.const");
	fm.n_paths = 1;
	EXPECT(w, "fm3:field_mask.const");
	w.fm3 = NULL;

	items[0] = dur(4, 0);
	items[1] = dur(5, 0);
	item_ptrs[0] = &items[0];
	item_ptrs[1] = &items[1];
	w.n_items = 2;
	w.items = item_ptrs;
	EXPECT(w, "items[1]:duration.lt");
	{
		const ProtobufCViolation *x = protobuf_c_validation_violation(V, 0);

		test_assert(strcmp(x->rule_path, "repeated.items.duration.lt") == 0);
	}
	items[1] = dur(4, 999999999);
	EXPECT(w, "");

	/* the words, as CEL's format() would say them */
	w.d = &d;
	d = dur(11, 0);
	protobuf_c_validation_clear(V);
	(void) validatetest__wkt__w__validate(&w, V);
	test_assert(strcmp(protobuf_c_validation_violation(V, 0)->message,
			   "must be greater than 0s and less than or equal to 10.5s") == 0);
	w.d = NULL;

	protobuf_c_validate_set_now(NULL);
	protobuf_c_validation_free(V);
	puts("wkt: ok");
	return 0;
}
