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

/** The program, written out again in a normal form (for tests, and error messages). malloc()ed. */
char *protobuf_c_cel_program_to_string(const ProtobufCCelProgram *program);

#ifdef __cplusplus
}
#endif

#endif
