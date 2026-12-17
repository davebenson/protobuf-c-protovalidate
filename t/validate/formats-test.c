/*
 * The string formats (protobuf-c-protovalidate-formats.c) against the cases of protovalidate's
 * conformance suite for the CEL functions isEmail, isHostname, isIp, isIpPrefix, isUri,
 * isUriRef and isHostAndPort (format-cases.h, made by tools/gen-format-cases.py), and a few
 * more of the well-known regular expressions.
 */
#include "t/test-assert.h"
#include <stdio.h>
#include <string.h>

#include "protobuf-c-protovalidate/protobuf-c-protovalidate.h"

#include "format-cases.h"

static int failures;

static void
check(const char *what, int got, int want)
{
	if (got != want) {
		fprintf(stderr, "FAIL: %s: %s, wanted %s\n", what, got ? "valid" : "invalid", want ? "valid" : "invalid");
		failures++;
	}
}

static void
test_cases(void)
{
	size_t i, n = sizeof format_cases / sizeof format_cases[0];

	for (i = 0; i < n; i++) {
		const FormatCase *c = &format_cases[i];
		char what[200];
		int got = 0;

		if (strlen(c->val) != c->len)		/* a NUL in it: a C string cannot say */
			continue;
		snprintf(what, sizeof what, "%s %s [%.40s]", c->kind, c->name, c->val);
		if (strcmp(c->kind, "email") == 0)
			got = protobuf_c_validate_is_email(c->val);
		else if (strcmp(c->kind, "hostname") == 0)
			got = protobuf_c_validate_is_hostname(c->val);
		else if (strcmp(c->kind, "ip") == 0)
			got = protobuf_c_validate_is_ip(c->val, c->version);
		else if (strcmp(c->kind, "ip_prefix") == 0)
			got = protobuf_c_validate_is_ip_prefix(c->val, c->version, c->strict == 1);
		else if (strcmp(c->kind, "host_and_port") == 0)
			got = protobuf_c_validate_is_host_and_port(c->val, c->port_required == 1);
		else if (strcmp(c->kind, "uri") == 0)
			got = protobuf_c_validate_is_uri(c->val);
		else if (strcmp(c->kind, "uri_ref") == 0)
			got = protobuf_c_validate_is_uri_ref(c->val);
		else
			test_assert(0);
		check(what, got, c->valid);
	}
	printf("formats: %zu cases of the CEL functions\n", n);
}

static void
test_regexes(void)
{
	ProtobufCBinaryData d4 = { 4, (uint8_t *) "\x7f\0\0\1" }, d16 = { 16, (uint8_t *) "0123456789abcdef" }, d5 = { 5, (uint8_t *) "01234" };

	check("uuid", protobuf_c_validate_is_uuid("550e8400-e29b-41d4-a716-446655440000"), 1);
	check("uuid upper", protobuf_c_validate_is_uuid("550E8400-E29B-41D4-A716-446655440000"), 1);
	check("uuid short", protobuf_c_validate_is_uuid("550e8400-e29b-41d4-a716-44665544000"), 0);
	check("uuid no dashes", protobuf_c_validate_is_uuid("550e8400e29b41d4a716446655440000"), 0);
	check("uuid bad dash", protobuf_c_validate_is_uuid("550e8400-e29b-41d4-a716_446655440000"), 0);
	check("tuuid", protobuf_c_validate_is_tuuid("550e8400e29b41d4a716446655440000"), 1);
	check("tuuid dashes", protobuf_c_validate_is_tuuid("550e8400-e29b-41d4-a716-446655440000"), 0);
	check("ulid", protobuf_c_validate_is_ulid("01ARZ3NDEKTSV4RRFFQ69G5FAV"), 1);
	check("ulid lower", protobuf_c_validate_is_ulid("01arz3ndektsv4rrffq69g5fav"), 1);
	check("ulid too big a first digit", protobuf_c_validate_is_ulid("81ARZ3NDEKTSV4RRFFQ69G5FAV"), 0);
	check("ulid I", protobuf_c_validate_is_ulid("01ARZ3NDEKTSV4RRFFQ69G5FAI"), 0);
	check("ulid U", protobuf_c_validate_is_ulid("01ARZ3NDEKTSV4RRFFQ69G5FAU"), 0);
	check("ulid 25", protobuf_c_validate_is_ulid("01ARZ3NDEKTSV4RRFFQ69G5FA"), 0);
	check("fqn", protobuf_c_validate_is_protobuf_fqn("foo.Bar_1", 0), 1);
	check("fqn single", protobuf_c_validate_is_protobuf_fqn("foo", 0), 1);
	check("fqn leading dot", protobuf_c_validate_is_protobuf_fqn(".foo", 0), 0);
	check("fqn trailing dot", protobuf_c_validate_is_protobuf_fqn("foo.", 0), 0);
	check("fqn double dot", protobuf_c_validate_is_protobuf_fqn("foo..bar", 0), 0);
	check("fqn leading digit", protobuf_c_validate_is_protobuf_fqn("1foo", 0), 0);
	check("fqn part leading digit", protobuf_c_validate_is_protobuf_fqn("a.1b", 0), 0);
	check("fqn empty", protobuf_c_validate_is_protobuf_fqn("", 0), 0);
	check("dot fqn", protobuf_c_validate_is_protobuf_fqn(".foo.Bar", 1), 1);
	check("dot fqn no dot", protobuf_c_validate_is_protobuf_fqn("foo.Bar", 1), 0);
	check("dot fqn only dot", protobuf_c_validate_is_protobuf_fqn(".", 1), 0);
	check("header name", protobuf_c_validate_is_http_header_name("Content-Type", 1), 1);
	check("header name pseudo", protobuf_c_validate_is_http_header_name(":path", 1), 1);
	check("header name colon only", protobuf_c_validate_is_http_header_name(":", 1), 0);
	check("header name space", protobuf_c_validate_is_http_header_name("a b", 1), 0);
	check("header name space loose", protobuf_c_validate_is_http_header_name("a b", 0), 1);
	check("header name newline loose", protobuf_c_validate_is_http_header_name("a\nb", 0), 0);
	check("header name empty", protobuf_c_validate_is_http_header_name("", 0), 0);
	check("header value", protobuf_c_validate_is_http_header_value("text/html; charset=utf-8", 1), 1);
	check("header value tab", protobuf_c_validate_is_http_header_value("a\tb", 1), 1);
	check("header value ctl", protobuf_c_validate_is_http_header_value("a\001b", 1), 0);
	check("header value ctl loose", protobuf_c_validate_is_http_header_value("a\001b", 0), 1);
	check("header value del", protobuf_c_validate_is_http_header_value("a\177b", 1), 0);
	check("header value newline loose", protobuf_c_validate_is_http_header_value("a\nb", 0), 0);
	check("header value empty", protobuf_c_validate_is_http_header_value("", 1), 1);
	check("bytes ip", protobuf_c_validate_bytes_is_ip(&d4, 0) && protobuf_c_validate_bytes_is_ip(&d16, 0), 1);
	check("bytes ip 5", protobuf_c_validate_bytes_is_ip(&d5, 0), 0);
	check("bytes ipv4", protobuf_c_validate_bytes_is_ip(&d4, 4) && !protobuf_c_validate_bytes_is_ip(&d16, 4), 1);
	check("bytes ipv6", protobuf_c_validate_bytes_is_ip(&d16, 6) && !protobuf_c_validate_bytes_is_ip(&d4, 6), 1);
}

int
main(void)
{
	test_cases();
	test_regexes();
	if (failures > 0) {
		fprintf(stderr, "%d failures\n", failures);
		return 1;
	}
	puts("formats: ok");
	return 0;
}
