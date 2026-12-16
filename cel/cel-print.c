/* CEL: a syntax tree written out again, fully parenthesized (for tests and error messages). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cel-internal.h"

typedef struct {
	char *p;
	size_t n, cap;
} Buf;

static void
put(Buf *b, const char *s, size_t n)
{
	if (b->n + n + 1 > b->cap) {
		b->cap = (b->n + n + 1) * 2;
		b->p = realloc(b->p, b->cap);
		if (b->p == NULL)
			abort();
	}
	memcpy(b->p + b->n, s, n);
	b->n += n;
	b->p[b->n] = 0;
}

static void
puts_(Buf *b, const char *s)
{
	put(b, s, strlen(s));
}

static void
quoted(Buf *b, const char *s, size_t n, int bytes)
{
	size_t i;

	if (bytes)
		puts_(b, "b");
	puts_(b, "\"");
	for (i = 0; i < n; i++) {
		unsigned char c = (unsigned char) s[i];
		char tmp[8];

		if (c == '"' || c == '\\') {
			tmp[0] = '\\';
			tmp[1] = (char) c;
			put(b, tmp, 2);
		} else if (c == '\n') {
			puts_(b, "\\n");
		} else if (c == '\t') {
			puts_(b, "\\t");
		} else if (c == '\r') {
			puts_(b, "\\r");
		} else if (c < 0x20 || c == 0x7f || (bytes && c >= 0x80)) {
			snprintf(tmp, sizeof tmp, "\\x%02x", c);
			puts_(b, tmp);
		} else {
			put(b, (const char *) &c, 1);
		}
	}
	puts_(b, "\"");
}

static const char *
op_text(Op op)
{
	switch (op) {
	case OP_ADD: return "+";
	case OP_SUB: return "-";
	case OP_MUL: return "*";
	case OP_DIV: return "/";
	case OP_MOD: return "%";
	case OP_LT: return "<";
	case OP_LE: return "<=";
	case OP_GT: return ">";
	case OP_GE: return ">=";
	case OP_EQ: return "==";
	case OP_NE: return "!=";
	case OP_IN: return "in";
	case OP_AND: return "&&";
	case OP_OR: return "||";
	case OP_NOT: return "!";
	default: return "-";
	}
}

static void
print_node(Buf *b, const Node *n)
{
	char tmp[64];
	size_t i;

	switch (n->kind) {
	case N_CONST:
		switch (n->value.k) {
		case V_NULL: puts_(b, "null"); break;
		case V_BOOL: puts_(b, n->value.v.b ? "true" : "false"); break;
		case V_INT: snprintf(tmp, sizeof tmp, "%lld", (long long) n->value.v.i); puts_(b, tmp); break;
		case V_UINT: snprintf(tmp, sizeof tmp, "%llu", (unsigned long long) n->value.v.u); puts_(b, tmp); puts_(b, "u"); break;
		case V_DOUBLE: {
			int prec;

			/* the shortest text that reads back as the same double */
			for (prec = 15; prec <= 17; prec++) {
				snprintf(tmp, sizeof tmp, "%.*g", prec, n->value.v.d);
				if (strtod(tmp, NULL) == n->value.v.d)
					break;
			}
			puts_(b, tmp);
			if (strpbrk(tmp, ".eEn") == NULL)
				puts_(b, ".0");
			break;
		}
		case V_STRING: quoted(b, n->value.v.s.p, n->value.v.s.n, 0); break;
		case V_BYTES: quoted(b, n->value.v.s.p, n->value.v.s.n, 1); break;
		default: puts_(b, "?"); break;
		}
		break;
	case N_IDENT:
		puts_(b, n->name);
		break;
	case N_SELECT:
		if (n->test_only)
			puts_(b, "has(");
		print_node(b, n->target);
		puts_(b, ".");
		puts_(b, n->name);
		if (n->test_only)
			puts_(b, ")");
		break;
	case N_INDEX:
		print_node(b, n->target);
		puts_(b, "[");
		print_node(b, n->args[0]);
		puts_(b, "]");
		break;
	case N_CALL:
		if (n->target != NULL) {
			print_node(b, n->target);
			puts_(b, ".");
		}
		puts_(b, n->name);
		puts_(b, "(");
		for (i = 0; i < n->n_args; i++) {
			if (i > 0)
				puts_(b, ", ");
			print_node(b, n->args[i]);
		}
		puts_(b, ")");
		break;
	case N_UNARY:
		puts_(b, "(");
		puts_(b, op_text(n->op));
		print_node(b, n->args[0]);
		puts_(b, ")");
		break;
	case N_BINARY:
		puts_(b, "(");
		print_node(b, n->args[0]);
		puts_(b, " ");
		puts_(b, op_text(n->op));
		puts_(b, " ");
		print_node(b, n->args[1]);
		puts_(b, ")");
		break;
	case N_TERNARY:
		puts_(b, "(");
		print_node(b, n->args[0]);
		puts_(b, " ? ");
		print_node(b, n->args[1]);
		puts_(b, " : ");
		print_node(b, n->args[2]);
		puts_(b, ")");
		break;
	case N_LIST:
		puts_(b, "[");
		for (i = 0; i < n->n_args; i++) {
			if (i > 0)
				puts_(b, ", ");
			print_node(b, n->args[i]);
		}
		puts_(b, "]");
		break;
	case N_MAP:
		puts_(b, "{");
		for (i = 0; i < n->n_args; i += 2) {
			if (i > 0)
				puts_(b, ", ");
			print_node(b, n->args[i]);
			puts_(b, ": ");
			print_node(b, n->args[i + 1]);
		}
		puts_(b, "}");
		break;
	case N_MACRO: {
		static const char *const names[] = { "all", "exists", "exists_one", "map", "filter" };

		print_node(b, n->target);
		puts_(b, ".");
		puts_(b, names[n->macro]);
		puts_(b, "(");
		puts_(b, n->name);
		for (i = 0; i < n->n_args; i++) {
			puts_(b, ", ");
			print_node(b, n->args[i]);
		}
		puts_(b, ")");
		break;
	}
	}
}

char *
protobuf_c_cel_program_to_string(const ProtobufCCelProgram *program)
{
	Buf b = { 0 };

	print_node(&b, program->root);
	if (b.p == NULL)
		b.p = strdup("");
	return b.p;
}
