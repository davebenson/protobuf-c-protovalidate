/*
 * The CEL evaluator, without messages: an expression, and the value (or the error) that it has.
 * Values are written as CEL writes them: 1, 1u, 1.5, "s", b"s", [..], {..}, duration("1s"), error: ...
 */
#include "t/test-assert.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "protobuf-c-protovalidate/cel.h"

static int failures;

static void
is(const char *source, const char *want)
{
	char err[200];
	ProtobufCCelProgram *p = protobuf_c_cel_compile(source, err, sizeof err);
	char *got;

	if (p == NULL) {
		fprintf(stderr, "FAIL: [%s] does not parse: %s\n", source, err);
		failures++;
		return;
	}
	got = protobuf_c_cel_eval_to_string(p);
	/* an error is checked by its start: "error: division" matches "error: division by zero" */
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
	/* arithmetic, and its limits */
	is("1 + 2 * 3", "7");
	is("(1 + 2) * 3", "9");
	is("7 / 2", "3");
	is("-7 / 2", "-3");
	is("7 % 3", "1");
	is("-7 % 3", "-1");
	is("7u / 2u", "3u");
	is("1.5 + 2.25", "3.75");
	is("1.0 / 0.0", "+Inf");
	is("1 / 0", "error: division by zero");
	is("1 % 0", "error: modulus by zero");
	is("1u / 0u", "error: division by zero");
	is("9223372036854775807 + 1", "error: integer overflow");
	is("-9223372036854775808 - 1", "error: integer overflow");
	is("-9223372036854775808", "-9223372036854775808");
	is("-(-9223372036854775808)", "error: integer overflow");
	is("-9223372036854775808 / -1", "error: integer overflow");
	is("9223372036854775807 * 2", "error: integer overflow");
	is("0u - 1u", "error: unsigned integer overflow");
	is("18446744073709551615u + 1u", "error: unsigned integer overflow");
	is("1 + 1u", "error: no such overload");
	is("1 + 1.0", "error: no such overload");
	is("1.5 % 1.0", "error: no such overload");
	is("-1.5", "-1.5");
	is("-(2)", "-2");
	is("-(1u)", "error: no such overload");

	/* comparison and equality, across the number kinds */
	is("1 < 2", "true");
	is("2 <= 2", "true");
	is("1 == 1u", "true");
	is("1 == 1.0", "true");
	is("1u == 1.0", "true");
	is("-1 == 18446744073709551615u", "false");
	is("-1 < 1u", "true");
	is("1u > -1", "true");
	is("9223372036854775807 == 9223372036854775808.0", "false");
	is("9223372036854775807 < 9223372036854775808.0", "true");
	is("1.5 > 1", "true");
	is("1.5 < 2u", "true");
	is("1.0 / 0.0 > 1", "true");
	is("0.0 / 0.0 == 0.0 / 0.0", "false");
	is("0.0 / 0.0 != 0.0 / 0.0", "true");
	is("0.0 / 0.0 < 1.0", "false");
	is("'a' < 'b'", "true");
	is("'abc' < 'abd'", "true");
	is("'a' < 'ab'", "true");
	is("b'a' < b'b'", "true");
	is("false < true", "true");
	is("1 == 'a'", "false");
	is("1 != 'a'", "true");
	is("null == null", "true");
	is("null == 0", "false");
	is("[1, 2] == [1, 2]", "true");
	is("[1, 2] == [1, 3]", "false");
	is("[1, 2] == [1u, 2.0]", "true");
	is("{'a': 1, 'b': 2} == {'b': 2, 'a': 1}", "true");
	is("{'a': 1} == {'a': 2}", "false");
	is("1 < 'a'", "error: no such overload");
	is("[1] < [2]", "error: no such overload");

	/* logic: the error is absorbed when the other side decides */
	is("true && false", "false");
	is("true || false", "true");
	is("!true", "false");
	is("false && 1 / 0 == 1", "false");
	is("true || 1 / 0 == 1", "true");
	is("1 / 0 == 1 && false", "false");
	is("1 / 0 == 1 || true", "true");
	is("1 / 0 == 1 && true", "error: division by zero");
	is("1 / 0 == 1 || false", "error: division by zero");
	is("1 && true", "error: no such overload");
	is("!1", "error: no such overload");
	is("true ? 1 : 2", "1");
	is("false ? 1 : 2", "2");
	is("true ? 1 : 1 / 0", "1");
	is("false ? 1 / 0 : 2", "2");
	is("1 ? 2 : 3", "error: no such overload");

	/* strings and bytes */
	is("'ab' + 'cd'", "\"abcd\"");
	is("b'ab' + b'cd'", "b\"abcd\"");
	is("size('héllo')", "5");
	is("'héllo'.size()", "5");
	is("size(b'héllo')", "6");
	is("'abc'.startsWith('ab')", "true");
	is("'abc'.startsWith('b')", "false");
	is("'abc'.endsWith('bc')", "true");
	is("'abc'.contains('b')", "true");
	is("'abc'.contains('')", "true");
	is("'abc'.contains('d')", "false");
	is("'AbC'.lowerAscii()", "\"abc\"");
	is("'AbC'.upperAscii()", "\"ABC\"");
	is("'  a b \\n'.trim()", "\"a b\"");
	is("'a-b-c'.replace('-', '+')", "\"a+b+c\"");
	is("'a-b-c'.replace('-', '+', 1)", "\"a+b-c\"");
	is("'a-b-c'.split('-')", "[\"a\", \"b\", \"c\"]");
	is("'a-b-c'.split('-', 2)", "[\"a\", \"b-c\"]");
	is("'abc'.split('')", "[\"a\", \"b\", \"c\"]");
	is("['a', 'b'].join('-')", "\"a-b\"");
	is("['a', 'b'].join()", "\"ab\"");
	is("'hello'.substring(1)", "\"ello\"");
	is("'hello'.substring(1, 3)", "\"el\"");
	is("'hello'.substring(6)", "error: substring: index out of range");
	is("'héllo'.indexOf('l')", "2");
	is("'hello'.indexOf('z')", "-1");
	is("'hello'.lastIndexOf('l')", "3");
	is("'héllo'.charAt(1)", "\"é\"");
	is("'abc'.matches('^a')", "true");
	is("'abc'.matches('^b')", "false");
	is("matches('abc', 'b')", "true");
	is("'abc'.matches('(')", "error: matches");
	is("'a' in ['a', 'b']", "true");

	/* lists and maps */
	is("[1, 2, 3][1]", "2");
	is("[1, 2, 3][3]", "error: index out of bounds");
	is("[1, 2, 3][-1]", "error: index out of bounds");
	is("[1, 2] + [3]", "[1, 2, 3]");
	is("size([1, 2, 3])", "3");
	is("2 in [1, 2, 3]", "true");
	is("2.0 in [1, 2, 3]", "true");
	is("4 in [1, 2, 3]", "false");
	is("{'a': 1, 'b': 2}['b']", "2");
	is("{'a': 1}['z']", "error: no such key");
	is("{'a': 1}.a", "1");
	is("{'a': 1}.z", "error: no such key");
	is("'a' in {'a': 1}", "true");
	is("'z' in {'a': 1}", "false");
	is("1 in {1u: 'x'}", "true");
	is("size({'a': 1, 'b': 2})", "2");
	is("{'a': 1, 'a': 2}", "error: duplicate map key");
	is("[1, 2, 3].unique()", "true");
	is("[1, 2, 1].unique()", "false");
	is("[1, 1.0].unique()", "false");

	/* macros */
	is("[1, 2, 3].all(x, x > 0)", "true");
	is("[1, 2, 3].all(x, x > 1)", "false");
	is("[].all(x, false)", "true");
	is("[1, 2, 3].exists(x, x == 2)", "true");
	is("[1, 2, 3].exists(x, x == 5)", "false");
	is("[].exists(x, true)", "false");
	is("[1, 2, 3].exists_one(x, x > 2)", "true");
	is("[1, 2, 3].exists_one(x, x > 1)", "false");
	is("[1, 2, 3].map(x, x * 2)", "[2, 4, 6]");
	is("[1, 2, 3].map(x, x > 1, x * 10)", "[20, 30]");
	is("[1, 2, 3, 4].filter(x, x % 2 == 0)", "[2, 4]");
	is("{'a': 1, 'b': 2}.all(k, {'a': 1, 'b': 2}[k] > 0)", "true");
	is("{'a': 1, 'b': 2}.exists(k, k == 'b')", "true");
	is("[[1, 2], [3]].all(l, l.all(x, x > 0))", "true");
	is("[1, 2, 3].map(x, [x].map(y, y + x))", "[[2], [4], [6]]");
	is("[1, 0].all(x, 1 / x > 0)", "error: division by zero");
	is("[0, -1].all(x, 1 / x > 0)", "false");
	is("[1, 0].exists(x, 1 / x > 0)", "true");
	is("[0, 0].exists(x, 1 / x > 0)", "error: division by zero");
	is("[1, 2].all(x, 1)", "error: no such overload");
	is("1.all(x, true)", "error: expression of type");
	is("5.all(x, true)", "error: expression of type");

	/* conversions */
	is("int(3.9)", "3");
	is("int(-3.9)", "-3");
	is("int(3u)", "3");
	is("int('42')", "42");
	is("int('-42')", "-42");
	is("int('x')", "error: invalid int");
	is("int(18446744073709551615u)", "error: int out of range");
	is("int(1.0e30)", "error: int out of range");
	is("uint(3)", "3u");
	is("uint(-3)", "error: uint out of range");
	is("uint('7')", "7u");
	is("uint(2.9)", "2u");
	is("double(3)", "3.0");
	is("double('1.5')", "1.5");
	is("string(1)", "\"1\"");
	is("string(1u)", "\"1\"");
	is("string(1.5)", "\"1.5\"");
	is("string(1.0)", "\"1\"");
	is("string(true)", "\"true\"");
	is("string(null)", "\"null\"");
	is("string(b'abc')", "\"abc\"");
	is("string(b'\\xff')", "error: invalid UTF-8");
	is("bytes('abc')", "b\"abc\"");
	is("bool('true')", "true");
	is("bool('maybe')", "error: invalid bool");
	is("dyn(1) == 1", "true");

	/* durations and timestamps */
	is("duration('10s')", "duration(\"10s\")");
	is("duration('1h30m')", "duration(\"5400s\")");
	is("duration('1.5s')", "duration(\"1.5s\")");
	is("duration('-2m')", "duration(\"-120s\")");
	is("duration('100ms')", "duration(\"0.1s\")");
	is("duration('1h') > duration('59m')", "true");
	is("duration('1s') + duration('2s') == duration('3s')", "true");
	is("duration('1s') < duration('2s')", "true");
	is("duration('x')", "error: invalid duration");
	is("duration('1')", "error: invalid duration");
	is("-duration('5s')", "duration(\"-5s\")");
	is("duration('10s').getSeconds()", "10");
	is("duration('90m').getHours()", "1");
	is("timestamp('2023-01-02T03:04:05Z')", "timestamp(\"2023-01-02T03:04:05Z\")");
	is("timestamp('2023-01-02T03:04:05.5Z')", "timestamp(\"2023-01-02T03:04:05.5Z\")");
	is("timestamp('2023-01-02T03:04:05+01:00')", "timestamp(\"2023-01-02T02:04:05Z\")");
	is("timestamp('2023-02-30T00:00:00Z')", "error: invalid timestamp");
	is("timestamp('nonsense')", "error: invalid timestamp");
	is("timestamp(0)", "timestamp(\"1970-01-01T00:00:00Z\")");
	is("timestamp('2023-01-02T03:04:05Z') + duration('1h') == timestamp('2023-01-02T04:04:05Z')", "true");
	is("timestamp('2023-01-02T03:04:05Z') - timestamp('2023-01-02T03:04:04Z') == duration('1s')", "true");
	is("timestamp('2023-01-02T03:04:05Z') < timestamp('2023-01-03T00:00:00Z')", "true");
	is("timestamp('2023-01-02T03:04:05Z').getFullYear()", "2023");
	is("timestamp('2023-01-02T03:04:05Z').getMonth()", "0");
	is("timestamp('2023-01-02T03:04:05Z').getDayOfMonth()", "1");
	is("timestamp('2023-01-02T03:04:05Z').getDayOfWeek()", "1");
	is("timestamp('2023-01-02T03:04:05Z').getDayOfYear()", "1");
	is("timestamp('2023-01-02T03:04:05Z').getHours()", "3");
	is("int(timestamp('2023-01-02T03:04:05Z'))", "1672628645");
	is("string(timestamp('2023-01-02T03:04:05Z'))", "\"2023-01-02T03:04:05Z\"");
	is("string(duration('90s'))", "\"90s\"");
	is("now == now", "true");
	is("now > timestamp('2020-01-01T00:00:00Z')", "true");
	is("timestamp('9999-12-31T23:59:59Z') + duration('1s')", "error: timestamp out of range");

	/* format */
	is("'%s'.format(['a'])", "\"a\"");
	is("'%s and %s'.format(['a', 1])", "\"a and 1\"");
	is("'%d'.format([42])", "\"42\"");
	is("'%d'.format([42u])", "\"42\"");
	is("'%.2f'.format([3.14159])", "\"3.14\"");
	is("'%f'.format([1.5])", "\"1.500000\"");
	is("'%e'.format([1500.0])", "\"1.500000e+03\"");
	is("'%x'.format([255])", "\"ff\"");
	is("'%X'.format([255])", "\"FF\"");
	is("'%o'.format([8])", "\"10\"");
	is("'%b'.format([5])", "\"101\"");
	is("'%x'.format(['hi'])", "\"6869\"");
	is("'100%%'.format([])", "\"100%\"");
	is("'%s'.format([[1, 'a']])", "\"[1, \\\"a\\\"]\"");
	is("'%s'.format([duration('1m')])", "\"60s\"");
	is("'%s'.format([timestamp('2023-01-02T03:04:05Z')])", "\"2023-01-02T03:04:05Z\"");
	is("'%s'.format([null])", "\"null\"");
	is("'%d'.format(['a'])", "error: format");
	is("'%s %s'.format(['a'])", "error: format: too few");
	is("'%s'.format(['a', 'b'])", "error: format: too many");
	is("'%q'.format([1])", "error: format: unknown");
	is("'must be at least %s characters'.format([5])", "\"must be at least 5 characters\"");

	/* the functions of protovalidate */
	is("'a@b.c'.isEmail()", "true");
	is("'nonsense'.isEmail()", "false");
	is("'example.com'.isHostname()", "true");
	is("'127.0.0.1'.isIp()", "true");
	is("'127.0.0.1'.isIp(4)", "true");
	is("'127.0.0.1'.isIp(6)", "false");
	is("'::1'.isIp(6)", "true");
	is("'::1'.isIp(7)", "false");
	is("'10.0.0.0/8'.isIpPrefix()", "true");
	is("'10.0.0.1/8'.isIpPrefix(true)", "false");
	is("'10.0.0.1/8'.isIpPrefix(4, false)", "true");
	is("'10.0.0.1/8'.isIpPrefix(6)", "false");
	is("'https://example.com'.isUri()", "true");
	is("'/a/b'.isUri()", "false");
	is("'/a/b'.isUriRef()", "true");
	is("'example.com:80'.isHostAndPort(true)", "true");
	is("'example.com'.isHostAndPort(true)", "false");
	is("'example.com'.isHostAndPort(false)", "true");
	is("(1.0 / 0.0).isInf()", "true");
	is("(0.0 / 0.0).isNan()", "true");
	is("(1.0).isNan()", "false");

	/* names that are not defined, and calls that do not exist */
	is("nothing", "error: undeclared reference to 'nothing'");
	is("nothing(1)", "error: undeclared reference to 'nothing'");
	is("'a'.nothing()", "error: undeclared reference to 'nothing'");
	is("size()", "error: no such overload");
	is("size(1)", "error: no such overload");
	is("1.foo", "error:");

	if (failures > 0) {
		fprintf(stderr, "%d failures\n", failures);
		return 1;
	}
	puts("cel eval: ok");
	return 0;
}
