/* CEL: the rules of generated code: `cel` rules of a message or a field. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cel-internal.h"

enum { UNTRIED = 0, COMPILING = 1, COMPILED = 2, BAD = 3 };

/* the program of the rule, compiled by the first thread to want it; NULL if it does not compile */
static const ProtobufCCelProgram *
rule_program(ProtobufCCelRule *rule)
{
	int state = __atomic_load_n(&rule->state, __ATOMIC_ACQUIRE);

	if (state == UNTRIED || state == COMPILING) {
		int expected = UNTRIED;

		if (__atomic_compare_exchange_n(&rule->state, &expected, COMPILING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
			char err[200];

			rule->program = protobuf_c_cel_compile(rule->expression, err, sizeof err);
			if (rule->program != NULL && rule->rule_value != NULL) {
				rule->value_program = protobuf_c_cel_compile(rule->rule_value, err, sizeof err);
				if (rule->value_program == NULL) {
					protobuf_c_cel_program_free(rule->program);
					rule->program = NULL;
				}
			}
			__atomic_store_n(&rule->state, rule->program != NULL ? COMPILED : BAD, __ATOMIC_RELEASE);
		} else {
			while (__atomic_load_n(&rule->state, __ATOMIC_ACQUIRE) == COMPILING)
				;
		}
		state = __atomic_load_n(&rule->state, __ATOMIC_ACQUIRE);
	}
	return state == COMPILED ? rule->program : NULL;
}

/* evaluate with `this`; the violation or the error of the check */
static int
run_rule(ProtobufCValidation *v, ProtobufCCelRule *rule, const ProtobufCMessage *message, const ProtobufCFieldDescriptor *fd,
	 int has_part, size_t index, ProtobufCCelPart part)
{
	const ProtobufCCelProgram *program = rule_program(rule);
	CelArena a = { 0 };
	CelCtx c;
	CelVar globals[4];
	Value r;
	int rv = 0;
	char text[300];
	int64_t sec;
	int32_t nsec;

	if (program == NULL) {
		snprintf(text, sizeof text, "%s: the expression does not compile", rule->id);
		protobuf_c_validation_set_error(v, text);
		return -1;
	}
	memset(&c, 0, sizeof c);
	memset(globals, 0, sizeof globals);
	c.a = &a;
	c.globals = globals;
	protobuf_c_validate_now(&sec, &nsec);
	globals[0].name = "now";
	globals[0].v.k = V_TIMESTAMP;
	globals[0].v.v.t.sec = sec;
	globals[0].v.v.t.nsec = nsec;
	globals[1].name = "this";
	globals[1].v = fd != NULL ? cel_field_value(&c, message, fd) : cel_message_to_value(&c, message);
	if (has_part) {
		/* `this` is one element of the list or the map */
		Value whole = globals[1].v;

		if (whole.k == V_LIST && part == PROTOBUF_C_CEL_ITEM && index < whole.v.list->n)
			globals[1].v = whole.v.list->items[index];
		else if (whole.k == V_MAP && part == PROTOBUF_C_CEL_KEY && index < whole.v.map->n)
			globals[1].v = whole.v.map->keys[index];
		else if (whole.k == V_MAP && part == PROTOBUF_C_CEL_VALUE && index < whole.v.map->n)
			globals[1].v = whole.v.map->values[index];
		else
			globals[1].v = cel_error(&c, "no such element");
	}
	if (rule->value_program != NULL) {
		/* a predefined rule: `rule` is the value that the field's rules gave to the extension */
		globals[2].name = "rule";
		globals[2].v = cel_eval(&c, rule->value_program->root);
	}
	r = cel_eval(&c, program->root);
	if (r.k == V_ERROR && globals[1].v.k == V_ERROR)
		r = globals[1].v;
	if (r.k == V_BOOL) {
		if (!r.v.b) {
			const char *words = rule->message != NULL && rule->message[0] != 0 ? rule->message : NULL;

			if (words == NULL) {
				snprintf(text, sizeof text, "\"%s\" returned false", rule->expression);
				words = text;
			}
			protobuf_c_validation_add(v, rule->id, rule->rule_path, words);
			rv = -1;
		}
	} else if (r.k == V_STRING) {
		if (r.v.s.n > 0) {
			char *words = cel_strndup(&a, r.v.s.p, r.v.s.n);

			protobuf_c_validation_add(v, rule->id, rule->rule_path, words != NULL ? words : "failed");
			rv = -1;
		}
	} else {
		if (r.k == V_ERROR)
			snprintf(text, sizeof text, "%s: %s", rule->id, r.v.err);
		else
			snprintf(text, sizeof text, "%s: the expression should give a bool or a string, not a %s", rule->id,
				 r.k == V_INT ? "int" : r.k == V_UINT ? "uint" : r.k == V_DOUBLE ? "double" : "value");
		protobuf_c_validation_set_error(v, text);
		rv = -1;
	}
	cel_arena_free(&a);
	return rv;
}

int
protobuf_c_validate_cel_message(ProtobufCValidation *v, ProtobufCCelRule *rule, const ProtobufCMessage *message)
{
	return run_rule(v, rule, message, NULL, 0, 0, PROTOBUF_C_CEL_ITEM);
}

int
protobuf_c_validate_cel_field(ProtobufCValidation *v, ProtobufCCelRule *rule, const ProtobufCMessage *message,
			      unsigned field_number)
{
	const ProtobufCMessageDescriptor *d = message->descriptor;
	unsigned i;

	for (i = 0; i < d->n_fields; i++)
		if (d->fields[i].id == field_number)
			return run_rule(v, rule, message, &d->fields[i], 0, 0, PROTOBUF_C_CEL_ITEM);
	protobuf_c_validation_set_error(v, "a CEL rule is for a field that the message does not have");
	return -1;
}

int
protobuf_c_validate_cel_item(ProtobufCValidation *v, ProtobufCCelRule *rule, const ProtobufCMessage *message,
			     unsigned field_number, size_t index, ProtobufCCelPart part)
{
	const ProtobufCMessageDescriptor *d = message->descriptor;
	unsigned i;

	for (i = 0; i < d->n_fields; i++)
		if (d->fields[i].id == field_number)
			return run_rule(v, rule, message, &d->fields[i], 1, index, part);
	protobuf_c_validation_set_error(v, "a CEL rule is for a field that the message does not have");
	return -1;
}
