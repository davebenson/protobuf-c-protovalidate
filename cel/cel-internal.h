/*
 * The internals of the CEL (Common Expression Language) interpreter: the syntax tree that the parser
 * makes, and the values that the evaluator works on. See cel.h for what a program of the library sees.
 */
#ifndef PROTOBUF_C_CEL_INTERNAL_H
#define PROTOBUF_C_CEL_INTERNAL_H

#include <stdint.h>
#include <stddef.h>

#include <protobuf-c/protobuf-c.h>

#include "../protobuf-c-protovalidate/cel.h"
#include "../protobuf-c-protovalidate/protobuf-c-protovalidate.h"

/* ---- memory: everything of a parse, or of an evaluation, is freed together ---- */

typedef struct CelArenaBlock CelArenaBlock;
typedef struct {
	CelArenaBlock *head;
	int oom;
} CelArena;

void *cel_alloc(CelArena *a, size_t n);
char *cel_strndup(CelArena *a, const char *s, size_t n);
void cel_arena_free(CelArena *a);

/* ---- the syntax tree ---- */

typedef enum {
	N_CONST,	/* a literal: `value` */
	N_IDENT,	/* name */
	N_SELECT,	/* a.name; test_only: has(a.name) */
	N_INDEX,	/* a[b] */
	N_CALL,		/* name(args), or a.name(args) when `target` is set */
	N_UNARY,	/* op a */
	N_BINARY,	/* a op b */
	N_TERNARY,	/* a ? b : c */
	N_LIST,		/* [args] */
	N_MAP,		/* {args[0]: args[1], ...} */
	N_MACRO		/* a.all(x, p), exists, exists_one, map, filter: `macro`, `var`, `target`, args */
} NodeKind;

typedef enum {
	OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
	OP_LT, OP_LE, OP_GT, OP_GE, OP_EQ, OP_NE, OP_IN,
	OP_AND, OP_OR,
	OP_NOT, OP_NEG
} Op;

typedef enum { M_ALL, M_EXISTS, M_EXISTS_ONE, M_MAP, M_FILTER } MacroKind;

typedef struct Node Node;

/* A value of CEL. Strings and bytes point into the program's literals, a message, or the evaluation's arena. */
typedef enum {
	V_NULL, V_BOOL, V_INT, V_UINT, V_DOUBLE, V_STRING, V_BYTES, V_LIST, V_MAP,
	V_DURATION, V_TIMESTAMP, V_MESSAGE, V_ERROR
} VKind;

typedef struct Value Value;
typedef struct CelList CelList;
typedef struct CelMap CelMap;

struct Value {
	VKind k;
	union {
		int b;
		int64_t i;
		uint64_t u;
		double d;
		struct { const char *p; size_t n; } s;
		CelList *list;
		CelMap *map;
		struct { int64_t sec; int32_t nsec; } t;	/* duration, timestamp */
		const ProtobufCMessage *msg;
		const char *err;
	} v;
};

struct CelList {
	size_t n;
	Value *items;
};

struct CelMap {
	size_t n;
	Value *keys, *values;
};

struct Node {
	NodeKind kind;
	ProtobufCValidatePattern re;	/* matches(): the pattern, if it is a literal (compiled when first used) */
	int pos;			/* offset in the source, for errors */
	Op op;
	MacroKind macro;
	int test_only;
	const char *name;		/* identifier, field, function, macro variable */
	Node *target;			/* receiver of a call or macro, operand of a select */
	Node **args;
	size_t n_args;
	Value value;			/* N_CONST */
};

struct ProtobufCCelProgram {
	CelArena arena;
	Node *root;
	char *source;
};

/* parse: NULL, and a message, if it is not CEL */
Node *cel_parse(CelArena *a, const char *source, char *error, size_t error_size);

/* ---- evaluation ---- */

typedef struct CelVar CelVar;
struct CelVar {
	const char *name;
	Value v;
	CelVar *up;
};

typedef struct {
	CelArena *a;
	CelVar *vars;			/* macro variables, innermost first */
	const CelVar *globals;		/* this, rule, rules, now: a list that ends with a NULL name */
	int depth;
} CelCtx;

Value cel_eval(CelCtx *c, const Node *n);
Value cel_error(CelCtx *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
char *cel_value_debug(const Value *v);

/* a message as a value (a Duration is a duration, a wrapper is what it wraps), the value of one of its fields */
Value cel_message_to_value(CelCtx *c, const ProtobufCMessage *m);
Value cel_field_value(CelCtx *c, const ProtobufCMessage *m, const ProtobufCFieldDescriptor *fd);
/* messages: what a field of one is (cel-message.c). With `test_only`, a bool: is it set? */
Value cel_message_select(CelCtx *c, const ProtobufCMessage *m, const char *field, int test_only);

#endif
