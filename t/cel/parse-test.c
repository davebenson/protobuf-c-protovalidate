/*
 * The CEL parser: expressions as they are written, and as the parser reads them (fully parenthesized),
 * the literals, and the expressions that are not CEL.
 */
#include "t/test-assert.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "protobuf-c-protovalidate/cel.h"

static int failures;

static void
parses(const char *source, const char *want)
{
	char err[200];
	ProtobufCCelProgram *p = protobuf_c_cel_compile(source, err, sizeof err);
	char *got;

	if (p == NULL) {
		fprintf(stderr, "FAIL: [%s] does not parse: %s\n", source, err);
		failures++;
		return;
	}
	got = protobuf_c_cel_program_to_string(p);
	if (strcmp(got, want) != 0) {
		fprintf(stderr, "FAIL: [%s]\n   wanted [%s]\n      got [%s]\n", source, want, got);
		failures++;
	}
	free(got);
	protobuf_c_cel_program_free(p);
}

static void
rejected(const char *source, const char *why)
{
	char err[200];
	ProtobufCCelProgram *p = protobuf_c_cel_compile(source, err, sizeof err);

	if (p != NULL) {
		fprintf(stderr, "FAIL: [%s] parsed, and is not CEL (%s)\n", source, why);
		protobuf_c_cel_program_free(p);
		failures++;
	} else if (err[0] == 0) {
		fprintf(stderr, "FAIL: [%s] has no error message\n", source);
		failures++;
	}
}

int
main(void)
{
	/* literals */
	parses("1", "1");
	parses("1u", "1u");
	parses("0x1F", "31");
	parses("0xffu", "255u");
	parses("1.5", "1.5");
	parses(".5", "0.5");
	parses("1e3", "1000.0");
	parses("1.5e-2", "0.015");
	parses("-9223372036854775808", "-9223372036854775808");
	parses("18446744073709551615u", "18446744073709551615u");
	parses("true && false", "(true && false)");
	parses("null", "null");
	parses("'a\"b'", "\"a\\\"b\"");
	parses("\"a'b\"", "\"a'b\"");
	parses("'\\n\\t\\\\'", "\"\\n\\t\\\\\"");
	parses("'\\x41\\u00e9\\U0001F600\\101'", "\"A\xc3\xa9\xf0\x9f\x98\x80" "A\"");
	parses("r'\\n'", "\"\\\\n\"");
	parses("'''a\nb'''", "\"a\\nb\"");
	parses("\"\"\"x'y\"z\"\"\"", "\"x'y\\\"z\"");
	parses("b'\\xff\\101'", "b\"\\xffA\"");
	parses("rb'\\x'", "b\"\\\\x\"");

	/* precedence and associativity */
	parses("1 + 2 * 3", "(1 + (2 * 3))");
	parses("1 - 2 - 3", "((1 - 2) - 3)");
	parses("8 / 4 / 2", "((8 / 4) / 2)");
	parses("a || b && c", "(a || (b && c))");
	parses("a && b || c", "((a && b) || c)");
	parses("a < b == c", "((a < b) == c)");
	parses("1 + 2 < 4", "((1 + 2) < 4)");
	parses("x in [1, 2] || y", "((x in [1, 2]) || y)");
	parses("a ? b : c ? d : e", "(a ? b : (c ? d : e))");
	parses("a || b ? c : d", "((a || b) ? c : d)");
	parses("!a && b", "((!a) && b)");
	parses("-a * b", "((-a) * b)");
	parses("!!a", "(!(!a))");
	parses("--1", "(-(-1))");
	parses("(1 + 2) * 3", "((1 + 2) * 3)");
	parses("this % 2u == 0u", "((this % 2u) == 0u)");

	/* members, calls, indexing */
	parses("this.a.b", "this.a.b");
	parses("this.a[0].b", "this.a[0].b");
	parses("this['k']", "this[\"k\"]");
	parses("size(this)", "size(this)");
	parses("this.size()", "this.size()");
	parses("this.startsWith('foo')", "this.startsWith(\"foo\")");
	parses("this.val.isIpPrefix(this.version, this.strict)", "this.val.isIpPrefix(this.version, this.strict)");
	parses("dyn(this).b == 'foo'", "(dyn(this).b == \"foo\")");
	parses("'%s'.format([this])", "\"%s\".format([this])");
	parses(".a.b", "a.b");
	parses("int(this) >= 1049587200", "(int(this) >= 1049587200)");

	/* lists and maps */
	parses("[]", "[]");
	parses("[1, 2, 3,]", "[1, 2, 3]");
	parses("{}", "{}");
	parses("{'a': 1, 'b': [2],}", "{\"a\": 1, \"b\": [2]}");

	/* has() and the macros */
	parses("has(this.a)", "has(this.a)");
	parses("has(this.a.b) && this.a.b > 1", "(has(this.a.b) && (this.a.b > 1))");
	parses("this.all(k, this[k] == 1)", "this.all(k, (this[k] == 1))");
	parses("this.exists(e, e > 1)", "this.exists(e, (e > 1))");
	parses("this.exists_one(e, e > 1)", "this.exists_one(e, (e > 1))");
	parses("rule.map(n, -n)", "rule.map(n, (-n))");
	parses("this.map(n, n > 1, n * 2)", "this.map(n, (n > 1), (n * 2))");
	parses("this.filter(n, n > 1)", "this.filter(n, (n > 1))");
	parses("this in rule || this in rule.map(n, -n)", "((this in rule) || (this in rule.map(n, (-n))))");

	/* comments and whitespace */
	parses("  1 // one\n + 2  ", "(1 + 2)");

	/* the expressions of protovalidate's own rules */
	parses("this != getField(rules, 'const') ? 'must equal %s'.format([getField(rules, 'const')]) : ''",
	       "((this != getField(rules, \"const\")) ? \"must equal %s\".format([getField(rules, \"const\")]) : \"\")");
	parses("!has(rules.gte) && !has(rules.gt) && this >= rules.lt? 'must be less than %s'.format([rules.lt]) : ''",
	       "((((!has(rules.gte)) && (!has(rules.gt))) && (this >= rules.lt)) ? \"must be less than %s\".format([rules.lt]) : \"\")");

	/* what is not CEL */
	rejected("", "empty");
	rejected("1 +", "operand missing");
	rejected("(1", "paren");
	rejected("1)", "paren");
	rejected("[1, 2", "list");
	rejected("{1: }", "map");
	rejected("a ? b", "ternary");
	rejected("a.", "field");
	rejected("a.1", "field");
	rejected("'abc", "unterminated");
	rejected("'a\nb'", "newline in a single-quoted string");
	rejected("'\\q'", "bad escape");
	rejected("'\\xZZ'", "bad hex");
	rejected("b'\\u00e9'", "\\u in bytes");
	rejected("'\\ud800'", "surrogate");
	rejected("9223372036854775808", "too big for an int");
	rejected("99999999999999999999", "too big");
	rejected("a = b", "assignment");
	rejected("a & b", "single &");
	rejected("a | b", "single |");
	rejected("1 2", "two expressions");
	rejected("has(a)", "has of a non-selection");
	rejected("has(a.b, c)", "has of two");
	rejected("this.all(1, true)", "macro variable");
	rejected("this.all(x)", "macro arity");
	rejected("this.exists(x, a, b)", "macro arity");
	rejected("while", "reserved word");
	rejected("in", "keyword");
	rejected("f(1,)", "trailing comma in a call");
	rejected("#", "bad character");
	{
		char deep[2000];
		size_t i;

		for (i = 0; i < 600; i++)
			deep[i] = '(';
		deep[600] = '1';
		for (i = 0; i < 600; i++)
			deep[601 + i] = ')';
		deep[1201] = 0;
		rejected(deep, "nested too deeply (no stack overflow)");
	}

	if (failures > 0) {
		fprintf(stderr, "%d failures\n", failures);
		return 1;
	}
	puts("cel parse: ok");
	return 0;
}
