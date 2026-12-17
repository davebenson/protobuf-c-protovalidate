/*
 * Predefined rules: extensions of the rule messages, whose CEL is that of the extension's option, with the value
 * that the field gave the extension as `rule`.
 */
#include "t/test-assert.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "predefined.protovalidate.pb-c.h"

static ProtobufCValidation *V;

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

#define EXPECT(p, want) do { \
		char *got_; \
		protobuf_c_validation_clear(V); \
		(void) validatetest__predefined__p__validate(&(p), V); \
		got_ = summary(V); \
		if (strcmp(got_, (want)) != 0) { \
			fprintf(stderr, "%s:%d: wanted [%s], got [%s]\n", __FILE__, __LINE__, (want), got_); \
			test_assert(0); \
		} \
		free(got_); \
	} while (0)

int
main(void)
{
	Validatetest__Predefined__P p;
	int32_t list[2] = { 1, 2 }, items[3] = { 2, 4, 5 };

	V = protobuf_c_validation_new(0);
	validatetest__predefined__p__init(&p);
	p.abs = 3;
	p.ranged = 15;
	p.text = "abc";
	p.n_list = 2;
	p.list = list;
	EXPECT(p, "");

	/* `this` is the field's value, `rule` what the field gave the extension (a bool, a list, a message...) */
	p.even = 3;
	EXPECT(p, "even:int32.even");
	test_assert(strcmp(protobuf_c_validation_violation(V, 0)->message, "must be even") == 0);
	/* the rule's path names the extension, in brackets */
	test_assert(strcmp(protobuf_c_validation_violation(V, 0)->rule_path,
			   "int32.[validatetest.predefined.is_even]") == 0);
	p.even = 4;
	p.abs = -5;
	EXPECT(p, "");
	p.abs = 4;
	EXPECT(p, "abs:int32.abs_in");
	test_assert(strcmp(protobuf_c_validation_violation(V, 0)->rule_path,
			   "int32.[validatetest.predefined.abs_in]") == 0);
	p.abs = 3;
	p.ranged = 9;
	EXPECT(p, "ranged:int32.in_range");
	p.ranged = 20;
	EXPECT(p, "");
	p.ranged = 21;
	EXPECT(p, "ranged:int32.in_range");
	p.ranged = 15;

	/* a rule that gives a string says what is wrong */
	p.text = "xyz";
	EXPECT(p, "text:string.must_start");
	test_assert(strcmp(protobuf_c_validation_violation(V, 0)->message, "must start with ab") == 0);
	p.text = "abz";

	/* a list: the rule is of the list */
	p.n_list = 1;
	EXPECT(p, "list:repeated.at_least");
	test_assert(strcmp(protobuf_c_validation_violation(V, 0)->rule_path,
			   "repeated.[validatetest.predefined.at_least]") == 0);
	p.n_list = 2;

	/* and of each item, with the path of the item */
	p.n_items = 3;
	p.items = items;
	EXPECT(p, "items[2]:int32.even");
	test_assert(strcmp(protobuf_c_validation_violation(V, 0)->rule_path,
			   "repeated.items.int32.[validatetest.predefined.is_even]") == 0);

	protobuf_c_validation_free(V);
	puts("predefined: ok");
	return 0;
}
