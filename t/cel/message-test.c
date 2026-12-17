/*
 * CEL on messages of protobuf-c: `this.field` for every kind of field, has(), lists and maps, the
 * well-known types, and presence in proto2 and proto3.
 */
#include "t/test-assert.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "protobuf-c-protovalidate/cel.h"
#include "types.pb-c.h"
#include "types2.pb-c.h"

static int failures;

static void
is(const ProtobufCMessage *m, const char *source, const char *want)
{
	char err[200];
	ProtobufCCelProgram *p = protobuf_c_cel_compile(source, err, sizeof err);
	char *got;

	if (p == NULL) {
		fprintf(stderr, "FAIL: [%s] does not parse: %s\n", source, err);
		failures++;
		return;
	}
	got = protobuf_c_cel_eval_message_to_string(p, m);
	if (strncmp(want, "error:", 6) == 0 ? strncmp(got, want, strlen(want)) != 0 : strcmp(got, want) != 0) {
		fprintf(stderr, "FAIL: [%s]\n   wanted [%s]\n      got [%s]\n", source, want, got);
		failures++;
	}
	free(got);
	protobuf_c_cel_program_free(p);
}

int
main(void)
{
	Celtest__M m, blank;
	Celtest__Inner inner, i0, i1;
	Celtest__Inner *inners[2];
	Celtest__M__CountsEntry c0, c1, *counts[2];
	Celtest__M__ByIdEntry b0, *by_id[1];
	Google__Protobuf__Duration dur = GOOGLE__PROTOBUF__DURATION__INIT;
	Google__Protobuf__Timestamp ts = GOOGLE__PROTOBUF__TIMESTAMP__INIT;
	Google__Protobuf__Int32Value wrapped = GOOGLE__PROTOBUF__INT32_VALUE__INIT;
	int32_t nums[3] = { 10, 20, 30 };
	char *strs[2] = { "x", "y" };
	Celtest__Color colors[2] = { CELTEST__COLOR__GREEN, CELTEST__COLOR__BLUE };
	uint8_t bytes[2] = { 'x', 'y' };

	celtest__m__init(&m);
	celtest__m__init(&blank);
	celtest__inner__init(&inner);
	celtest__inner__init(&i0);
	celtest__inner__init(&i1);
	m.i32 = -5;
	m.i64 = INT64_C(-5000000000);
	m.u32 = 4000000000u;
	m.u64 = UINT64_C(18000000000000000000);
	m.s32 = -7;
	m.f64 = 77;
	m.sf32 = -3;
	m.f = 1.5f;
	m.d = 2.25;
	m.flag = 1;
	m.s = "hello";
	m.b.data = bytes;
	m.b.len = 2;
	m.color = CELTEST__COLOR__GREEN;
	inner.a = 7;
	inner.b = "in";
	m.inner = &inner;
	m.n_nums = 3;
	m.nums = nums;
	m.n_strs = 2;
	m.strs = strs;
	i0.a = 1;
	i0.b = "one";
	i1.a = 2;
	i1.b = "two";
	inners[0] = &i0;
	inners[1] = &i1;
	m.n_inners = 2;
	m.inners = inners;
	celtest__m__counts_entry__init(&c0);
	celtest__m__counts_entry__init(&c1);
	c0.key = "k";
	c0.value = 3;
	c1.key = "z";
	c1.value = 9;
	counts[0] = &c0;
	counts[1] = &c1;
	m.n_counts = 2;
	m.counts = counts;
	celtest__m__by_id_entry__init(&b0);
	b0.key = 1;
	b0.value = &i0;
	by_id[0] = &b0;
	m.n_by_id = 1;
	m.by_id = by_id;
	m.choice_case = CELTEST__M__CHOICE_NAME;
	m.name = "nm";
	m._opt_case = 22;
	m.opt = 0;
	dur.seconds = 90;
	m.dur = &dur;
	ts.seconds = 1672628645;
	m.ts = &ts;
	wrapped.value = 5;
	m.wrapped = &wrapped;
	m.n_colors = 2;
	m.colors = colors;

	/* every scalar kind, as the kind of CEL that it is */
	is(&m.base, "this.i32", "-5");
	is(&m.base, "this.i64", "-5000000000");
	is(&m.base, "this.u32", "4000000000u");
	is(&m.base, "this.u64", "18000000000000000000u");
	is(&m.base, "this.s32", "-7");
	is(&m.base, "this.f64", "77u");
	is(&m.base, "this.sf32", "-3");
	is(&m.base, "this.f", "1.5");
	is(&m.base, "this.d", "2.25");
	is(&m.base, "this.flag", "true");
	is(&m.base, "this.s", "\"hello\"");
	is(&m.base, "this.b", "b\"xy\"");
	is(&m.base, "this.color", "1");
	is(&m.base, "this.color == 1", "true");
	is(&m.base, "this.i32 + 5 == 0", "true");
	is(&m.base, "this.u32 > 3000000000u", "true");
	is(&m.base, "this.i32 < this.u32", "true");
	is(&m.base, "this.s.startsWith('hel') && this.s.size() == 5", "true");
	is(&m.base, "this.b == b'xy'", "true");
	is(&m.base, "dyn(this).i32 == -5", "true");

	/* nested messages */
	is(&m.base, "this.inner.a", "7");
	is(&m.base, "this.inner.b", "\"in\"");
	is(&m.base, "this.inner.a == 7 && this.inner.b == 'in'", "true");
	is(&blank.base, "this.inner.a", "0");			/* an unset message reads as the empty one */
	is(&blank.base, "this.inner.b", "\"\"");
	is(&m.base, "has(this.inner)", "true");
	is(&blank.base, "has(this.inner)", "false");
	is(&m.base, "has(this.inner.a)", "true");
	is(&blank.base, "has(this.inner.a)", "false");	/* an unset message has nothing set */

	/* presence: oneofs, proto3 optional, and implicit fields (set if not the zero) */
	is(&m.base, "has(this.name)", "true");
	is(&m.base, "has(this.number)", "false");
	is(&m.base, "this.number", "0");
	is(&m.base, "has(this.opt)", "true");
	is(&blank.base, "has(this.opt)", "false");
	is(&m.base, "has(this.i32)", "true");
	is(&blank.base, "has(this.i32)", "false");
	is(&m.base, "has(this.s)", "true");
	is(&blank.base, "has(this.s)", "false");
	is(&m.base, "has(this.b)", "true");
	is(&blank.base, "has(this.b)", "false");
	is(&m.base, "has(this.flag)", "true");
	is(&blank.base, "has(this.flag)", "false");
	is(&m.base, "has(this.nums)", "true");
	is(&blank.base, "has(this.nums)", "false");
	is(&m.base, "has(this.counts)", "true");
	is(&blank.base, "has(this.counts)", "false");
	is(&m.base, "has(this.dur)", "true");
	is(&blank.base, "has(this.dur)", "false");

	/* lists */
	is(&m.base, "this.nums", "[10, 20, 30]");
	is(&m.base, "this.nums.size()", "3");
	is(&m.base, "this.nums[1]", "20");
	is(&m.base, "this.nums.all(n, n > 0)", "true");
	is(&m.base, "this.nums.exists(n, n == 30)", "true");
	is(&m.base, "this.nums.map(n, n / 10)", "[1, 2, 3]");
	is(&m.base, "this.nums.filter(n, n > 10)", "[20, 30]");
	is(&m.base, "20 in this.nums", "true");
	is(&m.base, "this.strs", "[\"x\", \"y\"]");
	is(&m.base, "this.strs.join('+')", "\"x+y\"");
	is(&m.base, "this.inners.map(i, i.a)", "[1, 2]");
	is(&m.base, "this.inners.all(i, i.b != '')", "true");
	is(&m.base, "this.inners[1].b", "\"two\"");
	is(&m.base, "this.colors", "[1, 2]");
	is(&blank.base, "this.nums", "[]");
	is(&blank.base, "this.nums.size() == 0", "true");

	/* maps */
	is(&m.base, "this.counts['k']", "3");
	is(&m.base, "this.counts.k", "3");
	is(&m.base, "this.counts.size()", "2");
	is(&m.base, "'k' in this.counts", "true");
	is(&m.base, "'q' in this.counts", "false");
	is(&m.base, "this.counts['q']", "error: no such key");
	is(&m.base, "this.counts.all(k, this.counts[k] > 0)", "true");
	is(&m.base, "this.by_id[1].b", "\"one\"");
	is(&m.base, "this.by_id[1].a == 1", "true");
	is(&m.base, "1 in this.by_id", "true");
	is(&blank.base, "this.counts.size()", "0");

	/* well-known types */
	is(&m.base, "this.dur", "duration(\"90s\")");
	is(&m.base, "this.dur > duration('1m')", "true");
	is(&m.base, "this.dur.getMinutes()", "1");
	is(&m.base, "this.ts", "timestamp(\"2023-01-02T03:04:05Z\")");
	is(&m.base, "this.ts + this.dur", "timestamp(\"2023-01-02T03:05:35Z\")");
	is(&m.base, "this.ts.getFullYear()", "2023");
	is(&m.base, "this.wrapped", "5");
	is(&m.base, "this.wrapped == 5", "true");
	is(&m.base, "this.wstr", "\"\"");

	/* what is not there */
	is(&m.base, "this.nothing", "error: no such field: nothing");
	is(&m.base, "has(this.nothing)", "error: no such field: nothing");
	is(&m.base, "this.i32.foo", "error:");
	is(&m.base, "this", "celtest.M{...}");

	/* proto2: has_ flags, pointers, defaults, required */
	{
		Celtest2__P p;
		Celtest2__Inner2 in2;
		int32_t list[2] = { 1, 2 };

		celtest2__p__init(&p);
		celtest2__inner2__init(&in2);
		p.r = 0;					/* required: always there */
		is(&p.base, "has(this.r)", "true");
		is(&p.base, "has(this.a)", "false");
		is(&p.base, "this.a", "0");
		is(&p.base, "has(this.s)", "false");		/* the default is not a value that was set */
		is(&p.base, "this.s", "\"dflt\"");
		is(&p.base, "has(this.n)", "false");
		is(&p.base, "this.n", "7");
		is(&p.base, "has(this.b)", "false");
		is(&p.base, "has(this.inner)", "false");
		p.has_a = 1;
		p.a = 0;					/* set to zero: still set */
		is(&p.base, "has(this.a)", "true");
		p.s = "given";
		is(&p.base, "has(this.s)", "true");
		is(&p.base, "this.s", "\"given\"");
		p.has_n = 1;
		p.n = 7;
		is(&p.base, "has(this.n)", "true");
		in2.has_a = 0;
		p.inner = &in2;
		is(&p.base, "has(this.inner)", "true");
		is(&p.base, "has(this.inner.a)", "false");
		p.n_list = 2;
		p.list = list;
		is(&p.base, "this.list.size() == 2 && this.list[0] == 1", "true");
	}

	if (failures > 0) {
		fprintf(stderr, "%d failures\n", failures);
		return 1;
	}
	puts("cel message: ok");
	return 0;
}
