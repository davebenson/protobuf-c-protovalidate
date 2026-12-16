/*
 * CEL: the arena, the lexer and the parser (the grammar of https://github.com/google/cel-spec), and the
 * program that holds a parsed expression.
 */
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cel-internal.h"

/* ------------------------------------------------------------------ */
/* the arena */

struct CelArenaBlock {
	CelArenaBlock *next;
	size_t used, cap;
	/* the memory follows */
};

#define BLOCK_MIN 4096

void *
cel_alloc(CelArena *a, size_t n)
{
	CelArenaBlock *b = a->head;
	void *p;

	n = (n + 15) & ~(size_t) 15;
	if (b == NULL || b->cap - b->used < n) {
		size_t cap = n > BLOCK_MIN ? n : BLOCK_MIN;

		b = malloc(sizeof *b + cap);
		if (b == NULL) {
			a->oom = 1;
			return NULL;
		}
		b->next = a->head;
		b->used = 0;
		b->cap = cap;
		a->head = b;
	}
	p = (char *) (b + 1) + b->used;
	b->used += n;
	memset(p, 0, n);
	return p;
}

char *
cel_strndup(CelArena *a, const char *s, size_t n)
{
	char *p = cel_alloc(a, n + 1);

	if (p != NULL) {
		memcpy(p, s, n);
		p[n] = 0;
	}
	return p;
}

void
cel_arena_free(CelArena *a)
{
	CelArenaBlock *b = a->head, *next;

	for (; b != NULL; b = next) {
		next = b->next;
		free(b);
	}
	a->head = NULL;
}

/* ------------------------------------------------------------------ */
/* the lexer */

typedef enum {
	T_EOF, T_INT, T_UINT, T_DOUBLE, T_STRING, T_BYTES, T_IDENT,
	T_LPAREN, T_RPAREN, T_LBRACKET, T_RBRACKET, T_LBRACE, T_RBRACE,
	T_COMMA, T_DOT, T_COLON, T_QUESTION,
	T_PLUS, T_MINUS, T_STAR, T_SLASH, T_PERCENT, T_NOT,
	T_LT, T_LE, T_GT, T_GE, T_EQ, T_NE, T_AND, T_OR
} Tok;

typedef struct {
	Tok kind;
	int pos;
	const char *text;	/* identifiers */
	size_t len;
	uint64_t u;		/* T_INT, T_UINT (the magnitude) */
	double d;
	const char *str;	/* T_STRING, T_BYTES: the decoded bytes */
	size_t str_len;
} Token;

typedef struct {
	CelArena *a;
	const char *src;
	size_t n, i;
	Token tok;
	jmp_buf jb;
	char *error;
	size_t error_size;
} Parser;

static void
fail(Parser *p, int pos, const char *fmt, ...)
{
	va_list ap;
	char msg[200];
	int line = 1, col = 1, i;

	va_start(ap, fmt);
	vsnprintf(msg, sizeof msg, fmt, ap);
	va_end(ap);
	for (i = 0; i < pos && (size_t) i < p->n; i++) {
		if (p->src[i] == '\n') {
			line++;
			col = 1;
		} else {
			col++;
		}
	}
	if (p->error != NULL)
		snprintf(p->error, p->error_size, "%d:%d: %s", line, col, msg);
	longjmp(p->jb, 1);
}

static int
is_alpha(int c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int
is_digit(int c)
{
	return c >= '0' && c <= '9';
}

static int
is_hex(int c)
{
	return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int
hexv(int c)
{
	return is_digit(c) ? c - '0' : (c | 0x20) - 'a' + 10;
}

/* Append the UTF-8 of a code point to the buffer `out` (at `*n`). */
static int
put_utf8(char *out, size_t *n, uint32_t c)
{
	if (c >= 0xd800 && c <= 0xdfff)
		return 0;
	if (c < 0x80) {
		out[(*n)++] = (char) c;
	} else if (c < 0x800) {
		out[(*n)++] = (char) (0xc0 | (c >> 6));
		out[(*n)++] = (char) (0x80 | (c & 0x3f));
	} else if (c < 0x10000) {
		out[(*n)++] = (char) (0xe0 | (c >> 12));
		out[(*n)++] = (char) (0x80 | ((c >> 6) & 0x3f));
		out[(*n)++] = (char) (0x80 | (c & 0x3f));
	} else if (c <= 0x10ffff) {
		out[(*n)++] = (char) (0xf0 | (c >> 18));
		out[(*n)++] = (char) (0x80 | ((c >> 12) & 0x3f));
		out[(*n)++] = (char) (0x80 | ((c >> 6) & 0x3f));
		out[(*n)++] = (char) (0x80 | (c & 0x3f));
	} else {
		return 0;
	}
	return 1;
}

/* A string or bytes literal, starting at `start` (the prefix, if any, included). */
static void
lex_string(Parser *p, size_t start)
{
	const char *s = p->src;
	size_t i = start;
	int raw = 0, bytes = 0, triple = 0;
	char q;
	char *out;
	size_t n = 0;

	for (;; i++) {
		if (s[i] == 'r' || s[i] == 'R')
			raw = 1;
		else if (s[i] == 'b' || s[i] == 'B')
			bytes = 1;
		else
			break;
	}
	q = s[i];
	if (s[i + 1] == q && s[i + 2] == q) {
		triple = 1;
		i += 3;
	} else {
		i++;
	}
	out = cel_alloc(p->a, p->n - i + 8);
	if (out == NULL)
		fail(p, (int) start, "out of memory");
	for (;;) {
		char c;

		if (i >= p->n)
			fail(p, (int) start, "unterminated string");
		c = s[i];
		if (c == q) {
			if (!triple) {
				i++;
				break;
			}
			if (s[i + 1] == q && s[i + 2] == q) {
				i += 3;
				break;
			}
		} else if ((c == '\n' || c == '\r') && !triple) {
			fail(p, (int) start, "a newline in a string");
		}
		if (c == '\\' && !raw) {
			char e = s[i + 1];
			uint32_t v = 0;
			int k, digits = 0;

			i += 2;
			switch (e) {
			case 'a': out[n++] = '\a'; break;
			case 'b': out[n++] = '\b'; break;
			case 'f': out[n++] = '\f'; break;
			case 'n': out[n++] = '\n'; break;
			case 'r': out[n++] = '\r'; break;
			case 't': out[n++] = '\t'; break;
			case 'v': out[n++] = '\v'; break;
			case '\\': case '?': case '"': case '\'': case '`':
				out[n++] = e;
				break;
			case 'x': case 'X':
				digits = 2;
				goto hex;
			case 'u':
				if (bytes)
					fail(p, (int) i, "\\u in bytes");
				digits = 4;
				goto hex;
			case 'U':
				if (bytes)
					fail(p, (int) i, "\\U in bytes");
				digits = 8;
hex:
				for (k = 0; k < digits; k++) {
					if (!is_hex((unsigned char) s[i + k]))
						fail(p, (int) i, "a bad escape");
					v = v * 16 + (uint32_t) hexv((unsigned char) s[i + k]);
				}
				i += (size_t) digits;
				if (bytes && digits == 2)
					out[n++] = (char) v;
				else if (!put_utf8(out, &n, v))
					fail(p, (int) i, "a bad code point");
				break;
			case '0': case '1': case '2': case '3':
				for (k = 0; k < 3; k++) {
					int d = k == 0 ? e - '0' : s[i + k - 1] - '0';

					if (d < 0 || d > 7 || (k > 0 && !is_digit((unsigned char) s[i + k - 1])))
						fail(p, (int) i, "a bad octal escape");
					v = v * 8 + (uint32_t) d;
				}
				i += 2;
				if (v > 255)
					fail(p, (int) i, "a bad octal escape");
				if (bytes)
					out[n++] = (char) v;
				else if (!put_utf8(out, &n, v))
					fail(p, (int) i, "a bad code point");
				break;
			default:
				fail(p, (int) i - 2, "an unknown escape");
			}
			continue;
		}
		out[n++] = c;
		i++;
	}
	out[n] = 0;
	p->tok.kind = bytes ? T_BYTES : T_STRING;
	p->tok.str = out;
	p->tok.str_len = n;
	p->i = i;
}

static void
next(Parser *p)
{
	const char *s = p->src;
	size_t i = p->i;
	Token *t = &p->tok;

	for (;;) {
		while (i < p->n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r' || s[i] == '\f'))
			i++;
		if (i + 1 < p->n && s[i] == '/' && s[i + 1] == '/') {
			while (i < p->n && s[i] != '\n')
				i++;
			continue;
		}
		break;
	}
	memset(t, 0, sizeof *t);
	t->pos = (int) i;
	if (i >= p->n) {
		t->kind = T_EOF;
		p->i = i;
		return;
	}
	{
		char c = s[i];

		/* a prefix of a string: r, b, rb, br (any case), then a quote */
		if (is_alpha((unsigned char) c)) {
			size_t j = i;

			while (j < i + 2 && (s[j] == 'r' || s[j] == 'R' || s[j] == 'b' || s[j] == 'B'))
				j++;
			if (j > i && (s[j] == '"' || s[j] == '\'')) {
				lex_string(p, i);
				return;
			}
			j = i;
			while (j < p->n && (is_alpha((unsigned char) s[j]) || is_digit((unsigned char) s[j])))
				j++;
			t->kind = T_IDENT;
			t->text = s + i;
			t->len = j - i;
			p->i = j;
			return;
		}
		if (c == '"' || c == '\'') {
			lex_string(p, i);
			return;
		}
		if (is_digit((unsigned char) c) || (c == '.' && i + 1 < p->n && is_digit((unsigned char) s[i + 1]))) {
			size_t j = i;
			int is_double = 0;

			if (c == '0' && i + 1 < p->n && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
				uint64_t v = 0;

				j = i + 2;
				if (j >= p->n || !is_hex((unsigned char) s[j]))
					fail(p, (int) i, "a bad hex number");
				while (j < p->n && is_hex((unsigned char) s[j])) {
					if (v >> 60)
						fail(p, (int) i, "the number is too big");
					v = v * 16 + (uint64_t) hexv((unsigned char) s[j]);
					j++;
				}
				t->u = v;
			} else {
				while (j < p->n && is_digit((unsigned char) s[j]))
					j++;
				if (j < p->n && s[j] == '.' && j + 1 < p->n && is_digit((unsigned char) s[j + 1])) {
					is_double = 1;
					j++;
					while (j < p->n && is_digit((unsigned char) s[j]))
						j++;
				} else if (c == '.') {
					is_double = 1;
				}
				if (j < p->n && (s[j] == 'e' || s[j] == 'E')) {
					size_t k = j + 1;

					if (k < p->n && (s[k] == '+' || s[k] == '-'))
						k++;
					if (k < p->n && is_digit((unsigned char) s[k])) {
						is_double = 1;
						while (k < p->n && is_digit((unsigned char) s[k]))
							k++;
						j = k;
					}
				}
				if (is_double) {
					char buf[64];
					size_t len = j - i;

					if (len >= sizeof buf)
						fail(p, (int) i, "a number that is too long");
					memcpy(buf, s + i, len);
					buf[len] = 0;
					t->d = strtod(buf, NULL);
				} else {
					uint64_t v = 0;
					size_t k;

					for (k = i; k < j; k++) {
						unsigned dgt = (unsigned) (s[k] - '0');

						if (v > (UINT64_MAX - dgt) / 10)
							fail(p, (int) i, "the number is too big");
						v = v * 10 + dgt;
					}
					t->u = v;
				}
			}
			t->kind = is_double ? T_DOUBLE : T_INT;
			if (!is_double && j < p->n && (s[j] == 'u' || s[j] == 'U')) {
				t->kind = T_UINT;
				j++;
			}
			p->i = j;
			return;
		}
		p->i = i + 1;
		switch (c) {
		case '(': t->kind = T_LPAREN; return;
		case ')': t->kind = T_RPAREN; return;
		case '[': t->kind = T_LBRACKET; return;
		case ']': t->kind = T_RBRACKET; return;
		case '{': t->kind = T_LBRACE; return;
		case '}': t->kind = T_RBRACE; return;
		case ',': t->kind = T_COMMA; return;
		case '.': t->kind = T_DOT; return;
		case ':': t->kind = T_COLON; return;
		case '?': t->kind = T_QUESTION; return;
		case '+': t->kind = T_PLUS; return;
		case '-': t->kind = T_MINUS; return;
		case '*': t->kind = T_STAR; return;
		case '/': t->kind = T_SLASH; return;
		case '%': t->kind = T_PERCENT; return;
		case '!':
			if (i + 1 < p->n && s[i + 1] == '=') {
				p->i = i + 2;
				t->kind = T_NE;
			} else {
				t->kind = T_NOT;
			}
			return;
		case '<':
			if (i + 1 < p->n && s[i + 1] == '=') {
				p->i = i + 2;
				t->kind = T_LE;
			} else {
				t->kind = T_LT;
			}
			return;
		case '>':
			if (i + 1 < p->n && s[i + 1] == '=') {
				p->i = i + 2;
				t->kind = T_GE;
			} else {
				t->kind = T_GT;
			}
			return;
		case '=':
			if (i + 1 < p->n && s[i + 1] == '=') {
				p->i = i + 2;
				t->kind = T_EQ;
				return;
			}
			break;
		case '&':
			if (i + 1 < p->n && s[i + 1] == '&') {
				p->i = i + 2;
				t->kind = T_AND;
				return;
			}
			break;
		case '|':
			if (i + 1 < p->n && s[i + 1] == '|') {
				p->i = i + 2;
				t->kind = T_OR;
				return;
			}
			break;
		}
		fail(p, (int) i, "unexpected character '%c'", c);
	}
}

/* ------------------------------------------------------------------ */
/* the parser */

static Node *parse_expr(Parser *p, int depth);

#define MAX_DEPTH 200

static Node *
new_node(Parser *p, NodeKind kind, int pos)
{
	Node *n = cel_alloc(p->a, sizeof *n);

	if (n == NULL)
		fail(p, pos, "out of memory");
	n->kind = kind;
	n->pos = pos;
	return n;
}

static int
tok_is_ident(const Parser *p, const char *word)
{
	return p->tok.kind == T_IDENT && p->tok.len == strlen(word) && memcmp(p->tok.text, word, p->tok.len) == 0;
}

static void
expect(Parser *p, Tok kind, const char *what)
{
	if (p->tok.kind != kind)
		fail(p, p->tok.pos, "expected %s", what);
	next(p);
}

static const char *const reserved[] = {
	"as", "break", "const", "continue", "else", "for", "function", "if", "import", "let", "loop",
	"package", "namespace", "return", "var", "void", "while"
};

static Node **
alloc_args(Parser *p, size_t n)
{
	Node **a = cel_alloc(p->a, (n ? n : 1) * sizeof *a);

	if (a == NULL)
		fail(p, 0, "out of memory");
	return a;
}

/* a comma separated list up to `close`: the expressions, in a growing array */
static Node **
parse_list(Parser *p, Tok close, size_t *count, int depth, int allow_trailing)
{
	size_t n = 0, cap = 4;
	Node **v = alloc_args(p, cap);

	while (p->tok.kind != close) {
		if (n == cap) {
			Node **bigger = alloc_args(p, cap * 2);

			memcpy(bigger, v, n * sizeof *v);
			v = bigger;
			cap *= 2;
		}
		v[n++] = parse_expr(p, depth + 1);
		if (p->tok.kind == T_COMMA) {
			next(p);
			if (!allow_trailing && p->tok.kind == close)
				fail(p, p->tok.pos, "an expression is expected after the comma");
		} else if (p->tok.kind != close) {
			fail(p, p->tok.pos, "expected a comma or the end of the list");
		}
	}
	*count = n;
	return v;
}

static Node *
make_const(Parser *p, int pos, VKind k)
{
	Node *n = new_node(p, N_CONST, pos);

	n->value.k = k;
	return n;
}

static Node *
parse_primary(Parser *p, int depth)
{
	Token t = p->tok;
	Node *n;

	if (depth > MAX_DEPTH)
		fail(p, t.pos, "the expression is nested too deeply");
	switch (t.kind) {
	case T_INT:
		if (t.u > (uint64_t) INT64_MAX)
			fail(p, t.pos, "the number is too big for an int");
		n = make_const(p, t.pos, V_INT);
		n->value.v.i = (int64_t) t.u;
		next(p);
		return n;
	case T_UINT:
		n = make_const(p, t.pos, V_UINT);
		n->value.v.u = t.u;
		next(p);
		return n;
	case T_DOUBLE:
		n = make_const(p, t.pos, V_DOUBLE);
		n->value.v.d = t.d;
		next(p);
		return n;
	case T_STRING:
	case T_BYTES:
		n = make_const(p, t.pos, t.kind == T_STRING ? V_STRING : V_BYTES);
		n->value.v.s.p = t.str;
		n->value.v.s.n = t.str_len;
		next(p);
		return n;
	case T_LPAREN:
		next(p);
		n = parse_expr(p, depth + 1);
		expect(p, T_RPAREN, "`)`");
		return n;
	case T_LBRACKET:
		next(p);
		n = new_node(p, N_LIST, t.pos);
		n->args = parse_list(p, T_RBRACKET, &n->n_args, depth, 1);
		next(p);
		return n;
	case T_LBRACE: {
		size_t cap = 4, k = 0;
		Node **v = alloc_args(p, cap * 2);

		next(p);
		n = new_node(p, N_MAP, t.pos);
		while (p->tok.kind != T_RBRACE) {
			if (k == cap) {
				Node **bigger = alloc_args(p, cap * 4);

				memcpy(bigger, v, k * 2 * sizeof *v);
				v = bigger;
				cap *= 2;
			}
			v[2 * k] = parse_expr(p, depth + 1);
			expect(p, T_COLON, "`:`");
			v[2 * k + 1] = parse_expr(p, depth + 1);
			k++;
			if (p->tok.kind == T_COMMA)
				next(p);
			else if (p->tok.kind != T_RBRACE)
				fail(p, p->tok.pos, "expected a comma or `}`");
		}
		next(p);
		n->args = v;
		n->n_args = 2 * k;
		return n;
	}
	case T_DOT:			/* .name: a name from the root; the same here */
		next(p);
		if (p->tok.kind != T_IDENT)
			fail(p, p->tok.pos, "a name is expected after `.`");
		return parse_primary(p, depth + 1);
	case T_IDENT: {
		size_t i;

		if (tok_is_ident(p, "true") || tok_is_ident(p, "false")) {
			n = make_const(p, t.pos, V_BOOL);
			n->value.v.b = tok_is_ident(p, "true");
			next(p);
			return n;
		}
		if (tok_is_ident(p, "null")) {
			n = make_const(p, t.pos, V_NULL);
			next(p);
			return n;
		}
		if (tok_is_ident(p, "in"))
			fail(p, t.pos, "`in` is not a name");
		for (i = 0; i < sizeof reserved / sizeof reserved[0]; i++)
			if (t.len == strlen(reserved[i]) && memcmp(t.text, reserved[i], t.len) == 0)
				fail(p, t.pos, "`%s` is a reserved word", reserved[i]);
		next(p);
		if (p->tok.kind == T_LPAREN) {		/* a function: f(args) */
			next(p);
			n = new_node(p, N_CALL, t.pos);
			n->name = cel_strndup(p->a, t.text, t.len);
			n->args = parse_list(p, T_RPAREN, &n->n_args, depth, 0);
			next(p);
			if (strcmp(n->name, "matches") == 0 && n->n_args == 2 && n->args[1]->kind == N_CONST &&
			    n->args[1]->value.k == V_STRING)
				n->re.pattern = n->args[1]->value.v.s.p;
			/* has(a.b) asks if a field is set */
			if (strcmp(n->name, "has") == 0) {
				Node *arg;

				if (n->n_args != 1 || n->args[0]->kind != N_SELECT)
					fail(p, t.pos, "has() takes a field selection, as in has(a.b)");
				arg = n->args[0];
				arg->test_only = 1;
				return arg;
			}
			return n;
		}
		n = new_node(p, N_IDENT, t.pos);
		n->name = cel_strndup(p->a, t.text, t.len);
		return n;
	}
	default:
		fail(p, t.pos, "an expression is expected");
	}
	return NULL;
}

static Node *
make_macro(Parser *p, Node *target, const char *name, Node **args, size_t n_args, int pos)
{
	Node *m;
	MacroKind kind;

	if (strcmp(name, "all") == 0)
		kind = M_ALL;
	else if (strcmp(name, "exists") == 0)
		kind = M_EXISTS;
	else if (strcmp(name, "exists_one") == 0 || strcmp(name, "existsOne") == 0)
		kind = M_EXISTS_ONE;
	else if (strcmp(name, "map") == 0)
		kind = M_MAP;
	else if (strcmp(name, "filter") == 0)
		kind = M_FILTER;
	else
		return NULL;
	if (n_args < 2 || n_args > 3 || (kind != M_MAP && n_args != 2))
		fail(p, pos, "the macro %s() has the wrong number of arguments", name);
	if (args[0]->kind != N_IDENT)
		fail(p, pos, "the first argument of %s() is the name of the variable", name);
	m = new_node(p, N_MACRO, pos);
	m->macro = kind;
	m->name = args[0]->name;
	m->target = target;
	m->args = args + 1;
	m->n_args = n_args - 1;
	return m;
}

static Node *
parse_member(Parser *p, int depth)
{
	Node *n = parse_primary(p, depth);

	for (;;) {
		int pos = p->tok.pos;

		if (p->tok.kind == T_DOT) {
			Token f;
			Node *sel;

			next(p);
			f = p->tok;
			if (f.kind != T_IDENT)
				fail(p, f.pos, "a field name is expected after `.`");
			next(p);
			if (p->tok.kind == T_LPAREN) {	/* a method: a.f(args) */
				Node *call, *macro;
				char *name = cel_strndup(p->a, f.text, f.len);

				next(p);
				call = new_node(p, N_CALL, f.pos);
				call->name = name;
				call->target = n;
				call->args = parse_list(p, T_RPAREN, &call->n_args, depth, 0);
				next(p);
				if (strcmp(name, "matches") == 0 && call->n_args == 1 && call->args[0]->kind == N_CONST &&
				    call->args[0]->value.k == V_STRING)
					call->re.pattern = call->args[0]->value.v.s.p;
				macro = make_macro(p, n, name, call->args, call->n_args, f.pos);
				n = macro != NULL ? macro : call;
				continue;
			}
			sel = new_node(p, N_SELECT, pos);
			sel->name = cel_strndup(p->a, f.text, f.len);
			sel->target = n;
			n = sel;
		} else if (p->tok.kind == T_LBRACKET) {
			Node *idx = new_node(p, N_INDEX, pos);

			next(p);
			idx->target = n;
			idx->args = alloc_args(p, 1);
			idx->args[0] = parse_expr(p, depth + 1);
			idx->n_args = 1;
			expect(p, T_RBRACKET, "`]`");
			n = idx;
		} else {
			return n;
		}
	}
}

static Node *
unary(Parser *p, Op op, Node *x, int pos)
{
	Node *n = new_node(p, N_UNARY, pos);

	n->op = op;
	n->args = alloc_args(p, 1);
	n->args[0] = x;
	n->n_args = 1;
	return n;
}

static Node *
parse_unary(Parser *p, int depth)
{
	int pos = p->tok.pos;

	if (depth > MAX_DEPTH)
		fail(p, pos, "the expression is nested too deeply");
	if (p->tok.kind == T_NOT) {
		next(p);
		return unary(p, OP_NOT, parse_unary(p, depth + 1), pos);
	}
	if (p->tok.kind == T_MINUS) {
		next(p);
		/* the smallest int, which has no positive form */
		if (p->tok.kind == T_INT && p->tok.u == (uint64_t) INT64_MAX + 1) {
			Node *n = make_const(p, pos, V_INT);

			n->value.v.i = INT64_MIN;
			next(p);
			return n;
		}
		return unary(p, OP_NEG, parse_unary(p, depth + 1), pos);
	}
	return parse_member(p, depth);
}

static Node *
binary(Parser *p, Op op, Node *l, Node *r, int pos)
{
	Node *n = new_node(p, N_BINARY, pos);

	n->op = op;
	n->args = alloc_args(p, 2);
	n->args[0] = l;
	n->args[1] = r;
	n->n_args = 2;
	return n;
}

static Node *
parse_mul(Parser *p, int depth)
{
	Node *l = parse_unary(p, depth);

	for (;;) {
		int pos = p->tok.pos;
		Op op;

		if (p->tok.kind == T_STAR)
			op = OP_MUL;
		else if (p->tok.kind == T_SLASH)
			op = OP_DIV;
		else if (p->tok.kind == T_PERCENT)
			op = OP_MOD;
		else
			return l;
		next(p);
		l = binary(p, op, l, parse_unary(p, depth + 1), pos);
	}
}

static Node *
parse_add(Parser *p, int depth)
{
	Node *l = parse_mul(p, depth);

	for (;;) {
		int pos = p->tok.pos;
		Op op;

		if (p->tok.kind == T_PLUS)
			op = OP_ADD;
		else if (p->tok.kind == T_MINUS)
			op = OP_SUB;
		else
			return l;
		next(p);
		l = binary(p, op, l, parse_mul(p, depth + 1), pos);
	}
}

static Node *
parse_relation(Parser *p, int depth)
{
	Node *l = parse_add(p, depth);

	for (;;) {
		int pos = p->tok.pos;
		Op op;

		switch (p->tok.kind) {
		case T_LT: op = OP_LT; break;
		case T_LE: op = OP_LE; break;
		case T_GT: op = OP_GT; break;
		case T_GE: op = OP_GE; break;
		case T_EQ: op = OP_EQ; break;
		case T_NE: op = OP_NE; break;
		case T_IDENT:
			if (!tok_is_ident(p, "in"))
				return l;
			op = OP_IN;
			break;
		default:
			return l;
		}
		next(p);
		l = binary(p, op, l, parse_add(p, depth + 1), pos);
	}
}

static Node *
parse_and(Parser *p, int depth)
{
	Node *l = parse_relation(p, depth);

	while (p->tok.kind == T_AND) {
		int pos = p->tok.pos;

		next(p);
		l = binary(p, OP_AND, l, parse_relation(p, depth + 1), pos);
	}
	return l;
}

static Node *
parse_or(Parser *p, int depth)
{
	Node *l = parse_and(p, depth);

	while (p->tok.kind == T_OR) {
		int pos = p->tok.pos;

		next(p);
		l = binary(p, OP_OR, l, parse_and(p, depth + 1), pos);
	}
	return l;
}

static Node *
parse_expr(Parser *p, int depth)
{
	Node *c = parse_or(p, depth);

	if (p->tok.kind == T_QUESTION) {
		Node *n = new_node(p, N_TERNARY, p->tok.pos);

		next(p);
		n->args = alloc_args(p, 3);
		n->args[0] = c;
		n->args[1] = parse_or(p, depth + 1);
		expect(p, T_COLON, "`:`");
		n->args[2] = parse_expr(p, depth + 1);
		n->n_args = 3;
		return n;
	}
	return c;
}

Node *
cel_parse(CelArena *a, const char *source, char *error, size_t error_size)
{
	Parser p;
	Node *root;

	memset(&p, 0, sizeof p);
	p.a = a;
	p.src = source;
	p.n = strlen(source);
	p.error = error;
	p.error_size = error_size;
	if (error != NULL && error_size > 0)
		error[0] = 0;
	if (setjmp(p.jb) != 0)
		return NULL;
	next(&p);
	root = parse_expr(&p, 0);
	if (p.tok.kind != T_EOF)
		fail(&p, p.tok.pos, "unexpected input after the expression");
	return root;
}

/* ------------------------------------------------------------------ */
/* the program */

ProtobufCCelProgram *
protobuf_c_cel_compile(const char *expression, char *error, size_t error_size)
{
	ProtobufCCelProgram *prog = calloc(1, sizeof *prog);

	if (prog == NULL) {
		if (error != NULL && error_size > 0)
			snprintf(error, error_size, "out of memory");
		return NULL;
	}
	prog->source = strdup(expression);
	prog->root = prog->source != NULL ? cel_parse(&prog->arena, prog->source, error, error_size) : NULL;
	if (prog->root == NULL) {
		if (prog->source == NULL && error != NULL && error_size > 0)
			snprintf(error, error_size, "out of memory");
		protobuf_c_cel_program_free(prog);
		return NULL;
	}
	return prog;
}

/* the compiled patterns are not in the arena */
static void
free_patterns(Node *n)
{
	size_t i;

	if (n == NULL)
		return;
	if (n->re.pattern != NULL)
		protobuf_c_validate_pattern_free(&n->re);
	free_patterns(n->target);
	for (i = 0; i < n->n_args; i++)
		free_patterns(n->args[i]);
}

void
protobuf_c_cel_program_free(ProtobufCCelProgram *program)
{
	if (program == NULL)
		return;
	free_patterns(program->root);
	cel_arena_free(&program->arena);
	free(program->source);
	free(program);
}
