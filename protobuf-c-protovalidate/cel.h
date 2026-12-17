/*
 * CEL, the Common Expression Language (https://cel.dev), as far as protovalidate needs it: the rules of
 * `cel` and `cel_expression`, and predefined rules, are programs of it.
 *
 * A program is parsed once and kept. Evaluating it is a walk of its tree, with `this` (the value
 * that the rule is for), `rule`, `rules` and `now` bound; the result is a value of CEL, or an error.
 */
#ifndef PROTOBUF_C_CEL_H
#define PROTOBUF_C_CEL_H

#include <stddef.h>
#include <stdint.h>

#include <protobuf-c/protobuf-c.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ProtobufCCelProgram ProtobufCCelProgram;

/** Parse `expression`: the program, or NULL and (in `error`, of `error_size` bytes) why not. */
ProtobufCCelProgram *protobuf_c_cel_compile(const char *expression, char *error, size_t error_size);
void protobuf_c_cel_program_free(ProtobufCCelProgram *program);

/** For tests: evaluate a program that uses only `now`, and write the value (or error) out. malloc()ed. */
char *protobuf_c_cel_eval_to_string(const ProtobufCCelProgram *program);
/** The same with `this` the message. */
char *protobuf_c_cel_eval_message_to_string(const ProtobufCCelProgram *program, const ProtobufCMessage *message);

/**
 * A rule of CEL in generated code: one static object for each `cel` rule. The program is compiled the
 * first time that the rule is used (by any thread), and kept.
 *
 * The result of a rule is a bool (false is a violation, with `message`) or a string (a non-empty one is
 * a violation, with that for its message); anything else, an error of the evaluation, or an expression
 * that does not compile, is an error of the check (protobuf_c_validation_error()), not a violation.
 */
typedef struct ProtobufCCelRule {
	const char *id;			/**< the rule_id of its violations */
	const char *message;		/**< for a false result (may be empty) */
	const char *expression;
	const char *rule_path;		/**< `cel[0]`: the rule's path, for the violation */
	const char *rule_value;		/**< a predefined rule: the value of the rule's field, as a CEL literal, for `rule` */
	ProtobufCCelProgram *program;	/**< private */
	ProtobufCCelProgram *value_program;	/**< private */
	int state;			/**< private */
} ProtobufCCelRule;
#define PROTOBUF_C_CEL_RULE_INIT(id, message, expression, rule_path) \
	{ id, message, expression, rule_path, NULL, NULL, NULL, 0 }
#define PROTOBUF_C_CEL_PREDEFINED_RULE_INIT(id, message, expression, rule_path, rule_value) \
	{ id, message, expression, rule_path, rule_value, NULL, NULL, 0 }

struct ProtobufCValidation;
/** Evaluate the rule with `this` the message. 0 if it holds, else -1 (a violation, or an error). */
int protobuf_c_validate_cel_message(struct ProtobufCValidation *v, ProtobufCCelRule *rule,
				    const ProtobufCMessage *message);
/** The same with `this` the value of the field `field_number` of the message. */
int protobuf_c_validate_cel_field(struct ProtobufCValidation *v, ProtobufCCelRule *rule,
				  const ProtobufCMessage *message, unsigned field_number);
/** The same with `this` the `index`th item of the list field, or the key (PROTOBUF_C_CEL_KEY) or value
 *  (PROTOBUF_C_CEL_VALUE) of the `index`th entry of the map field. */
typedef enum { PROTOBUF_C_CEL_ITEM, PROTOBUF_C_CEL_KEY, PROTOBUF_C_CEL_VALUE } ProtobufCCelPart;
int protobuf_c_validate_cel_item(struct ProtobufCValidation *v, ProtobufCCelRule *rule,
				 const ProtobufCMessage *message, unsigned field_number, size_t index,
				 ProtobufCCelPart part);

/** The program, written out again in a normal form (for tests, and error messages). malloc()ed. */
char *protobuf_c_cel_program_to_string(const ProtobufCCelProgram *program);

#ifdef __cplusplus
}
#endif

#endif
