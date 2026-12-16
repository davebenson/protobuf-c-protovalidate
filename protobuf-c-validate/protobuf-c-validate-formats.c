/*
 * The string formats of protovalidate: what the CEL functions isEmail(), isHostname(), isIp(),
 * isIpPrefix(), isUri(), isUriRef() and isHostAndPort() say, and the regular expressions of the
 * other well-known rules, written as code (no regex library needed).
 */
#include <stdint.h>
#include <string.h>

#include "protobuf-c-validate.h"

static int
is_alpha(unsigned char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int
is_digit(unsigned char c)
{
	return c >= '0' && c <= '9';
}

static int
is_hex(unsigned char c)
{
	return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int
hex_value(unsigned char c)
{
	return is_digit(c) ? c - '0' : (c | 0x20) - 'a' + 10;
}

/* ------------------------------------------------------------------ */
/* UTF-8 */

/* Is the `n` bytes at `s` well-formed UTF-8 (no overlongs, no surrogates, up to U+10FFFF)? */
static int
utf8_valid(const unsigned char *s, size_t n)
{
	size_t i = 0;

	while (i < n) {
		unsigned char c = s[i];

		if (c < 0x80) {
			i++;
		} else if (c >= 0xc2 && c <= 0xdf) {
			if (i + 1 >= n || (s[i + 1] & 0xc0) != 0x80)
				return 0;
			i += 2;
		} else if (c >= 0xe0 && c <= 0xef) {
			if (i + 2 >= n || (s[i + 1] & 0xc0) != 0x80 || (s[i + 2] & 0xc0) != 0x80)
				return 0;
			if (c == 0xe0 && s[i + 1] < 0xa0)
				return 0;
			if (c == 0xed && s[i + 1] >= 0xa0)
				return 0;
			i += 3;
		} else if (c >= 0xf0 && c <= 0xf4) {
			if (i + 3 >= n || (s[i + 1] & 0xc0) != 0x80 || (s[i + 2] & 0xc0) != 0x80 ||
			    (s[i + 3] & 0xc0) != 0x80)
				return 0;
			if (c == 0xf0 && s[i + 1] < 0x90)
				return 0;
			if (c == 0xf4 && s[i + 1] >= 0x90)
				return 0;
			i += 4;
		} else {
			return 0;
		}
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* IP addresses */

/* A dotted-decimal IPv4 address in [s, end): four octets, no leading zeros. Stores the 4 bytes. */
static int
parse_ipv4(const char *s, const char *end, uint8_t out[4])
{
	int i;

	for (i = 0; i < 4; i++) {
		unsigned v = 0;
		const char *start = s;

		while (s < end && is_digit((unsigned char) *s) && s - start < 4) {
			v = v * 10 + (unsigned) (*s - '0');
			s++;
		}
		if (s == start || s - start > 3 || v > 255 || (s - start > 1 && *start == '0'))
			return 0;
		out[i] = (uint8_t) v;
		if (i < 3) {
			if (s >= end || *s != '.')
				return 0;
			s++;
		}
	}
	return s == end;
}

/* An IPv6 address in [s, end) (no zone): stores the 16 bytes. */
static int
parse_ipv6(const char *s, const char *end, uint8_t out[16])
{
	uint16_t head[8], tail[8];
	int n_head = 0, n_tail = 0, compressed = 0;
	uint16_t *cur = head;
	int *n = &n_head;
	int groups_max = 8;
	const char *p = s;

	if (end - s < 2)
		return 0;
	if (p[0] == ':') {
		if (p[1] != ':')
			return 0;		/* a leading single colon */
		compressed = 1;
		cur = tail;
		n = &n_tail;
		p += 2;
		if (p == end) {
			memset(out, 0, 16);
			return 1;		/* "::" */
		}
	}
	for (;;) {
		const char *g = p;
		unsigned v = 0;

		while (p < end && is_hex((unsigned char) *p) && p - g < 5) {
			v = v * 16 + (unsigned) hex_value((unsigned char) *p);
			p++;
		}
		if (p - g > 4 || p == g)
			return 0;
		if (p < end && *p == '.') {
			/* the last 32 bits as an IPv4 address: it replaces two groups */
			uint8_t v4[4];

			if (!parse_ipv4(g, end, v4))
				return 0;
			if (*n + 2 > groups_max - (compressed && n == &n_tail ? n_head : 0))
				return 0;
			cur[(*n)++] = (uint16_t) (v4[0] << 8 | v4[1]);
			cur[(*n)++] = (uint16_t) (v4[2] << 8 | v4[3]);
			p = end;
			break;
		}
		if (*n >= 8)
			return 0;
		cur[(*n)++] = (uint16_t) v;
		if (p == end)
			break;
		if (*p != ':')
			return 0;
		p++;
		if (p < end && *p == ':') {
			if (compressed)
				return 0;	/* a second "::" */
			compressed = 1;
			cur = tail;
			n = &n_tail;
			p++;
			if (p == end)
				break;		/* trailing "::" */
		} else if (p == end) {
			return 0;		/* a trailing single colon */
		}
	}
	{
		int total = n_head + n_tail, i;

		if (compressed ? total > 7 : total != 8)
			return 0;
		memset(out, 0, 16);
		for (i = 0; i < n_head; i++) {
			out[2 * i] = (uint8_t) (head[i] >> 8);
			out[2 * i + 1] = (uint8_t) head[i];
		}
		for (i = 0; i < n_tail; i++) {
			int at = 8 - n_tail + i;

			out[2 * at] = (uint8_t) (tail[i] >> 8);
			out[2 * at + 1] = (uint8_t) tail[i];
		}
	}
	return 1;
}

/* An IPv6 address with an optional zone ("%" and one or more characters) in [s, end). */
static int
parse_ipv6_zoned(const char *s, const char *end, uint8_t out[16])
{
	const char *pct = memchr(s, '%', (size_t) (end - s));

	if (pct != NULL) {
		if (pct + 1 >= end)
			return 0;
		end = pct;
	}
	return parse_ipv6(s, end, out);
}

int
protobuf_c_validate_is_ip(const char *s, int version)
{
	uint8_t a[16];
	size_t n = strlen(s);

	if (version != 0 && version != 4 && version != 6)
		return 0;
	if (version != 6 && parse_ipv4(s, s + n, a))
		return 1;
	return version != 4 && parse_ipv6_zoned(s, s + n, a);
}

int
protobuf_c_validate_is_ip_prefix(const char *s, int version, int strict)
{
	const char *slash = strrchr(s, '/'), *p;
	uint8_t a[16];
	unsigned len = 0;
	int bits, is6;

	if (slash == NULL || (version != 0 && version != 4 && version != 6))
		return 0;
	if (parse_ipv4(s, slash, a)) {
		is6 = 0;
		bits = 32;
	} else if (parse_ipv6(s, slash, a)) {
		is6 = 1;
		bits = 128;
	} else {
		return 0;
	}
	if ((version == 4 && is6) || (version == 6 && !is6))
		return 0;
	p = slash + 1;
	if (*p == 0 || strlen(p) > 3 || (p[0] == '0' && p[1] != 0))
		return 0;
	for (; *p != 0; p++) {
		if (!is_digit((unsigned char) *p))
			return 0;
		len = len * 10 + (unsigned) (*p - '0');
	}
	if ((int) len > bits)
		return 0;
	if (strict) {
		/* the bits after the prefix must be zero */
		int i;

		for (i = (int) len; i < bits; i++)
			if (a[i / 8] & (0x80 >> (i % 8)))
				return 0;
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* hostnames, email, host and port */

/* A hostname in [s, end), as RFC 1034 and 1123 have it: labels of letters, digits and hyphens, 1 to 63
 * characters, none starting or ending with a hyphen; at most 253 characters (a final dot does not
 * count); the last label not all digits. */
static int
is_hostname_range(const char *s, const char *end)
{
	const char *label = s, *p;
	size_t total = (size_t) (end - s);
	int last_all_digits = 1;

	if (total > 0 && end[-1] == '.') {
		end--;
		total--;
	}
	if (total == 0 || total > 253)
		return 0;
	for (p = s; p <= end; p++) {
		if (p == end || *p == '.') {
			size_t n = (size_t) (p - label);

			if (n == 0 || n > 63 || label[0] == '-' || p[-1] == '-')
				return 0;
			last_all_digits = 1;
			{
				const char *q;

				for (q = label; q < p; q++)
					if (!is_digit((unsigned char) *q))
						last_all_digits = 0;
			}
			label = p + 1;
		} else if (!is_alpha((unsigned char) *p) && !is_digit((unsigned char) *p) && *p != '-') {
			return 0;
		}
	}
	return !last_all_digits;
}

int
protobuf_c_validate_is_hostname(const char *s)
{
	return is_hostname_range(s, s + strlen(s));
}

int
protobuf_c_validate_is_email(const char *s)
{
	const char *at = strchr(s, '@'), *p, *label;

	/* the "valid" email address of the HTML standard: atext, then labels of a domain */
	if (at == NULL || at == s)
		return 0;
	for (p = s; p < at; p++)
		if (!is_alpha((unsigned char) *p) && !is_digit((unsigned char) *p) &&
		    strchr(".!#$%&'*+/=?^_`{|}~-", *p) == NULL)
			return 0;
	label = at + 1;
	if (*label == 0)
		return 0;
	for (p = label;; p++) {
		if (*p == 0 || *p == '.') {
			size_t n = (size_t) (p - label);

			if (n == 0 || n > 63 || label[0] == '-' || p[-1] == '-')
				return 0;
			if (*p == 0)
				return 1;
			label = p + 1;
		} else if (!is_alpha((unsigned char) *p) && !is_digit((unsigned char) *p) && *p != '-') {
			return 0;
		}
	}
}

int
protobuf_c_validate_is_host_and_port(const char *s, int port_required)
{
	size_t n = strlen(s);
	const char *end = s + n, *port = NULL, *host_end;
	uint8_t a[16];

	if (n == 0)
		return 0;
	if (s[0] == '[') {
		const char *close = strrchr(s, ']');

		if (close == NULL || !parse_ipv6_zoned(s + 1, close, a))
			return 0;
		host_end = close;
		if (close + 1 < end) {
			if (close[1] != ':')
				return 0;
			port = close + 2;
		}
	} else {
		const char *colon = strrchr(s, ':');

		host_end = colon != NULL ? colon : end;
		if (colon != NULL)
			port = colon + 1;
		if (!is_hostname_range(s, host_end) && !parse_ipv4(s, host_end, a))
			return 0;
	}
	(void) host_end;
	if (port == NULL)
		return !port_required;
	if (*port == 0 || end - port > 5 || (port[0] == '0' && port[1] != 0))
		return 0;
	{
		unsigned v = 0;
		const char *p;

		for (p = port; p < end; p++) {
			if (!is_digit((unsigned char) *p))
				return 0;
			v = v * 10 + (unsigned) (*p - '0');
		}
		return v <= 65535;
	}
}

/* ------------------------------------------------------------------ */
/* URIs, RFC 3986 */

static int
is_unreserved(unsigned char c)
{
	return is_alpha(c) || is_digit(c) || c == '-' || c == '.' || c == '_' || c == '~';
}

static int
is_sub_delim(unsigned char c)
{
	return c != 0 && strchr("!$&'()*+,;=", c) != NULL;
}

/* what a part may have besides unreserved characters, sub-delims and "%XX" */
#define EXTRA_COLON 1		/* ':' (userinfo, pchar) */
#define EXTRA_AT 2		/* '@' (pchar) */
#define EXTRA_SLASH 4		/* '/' (a path) */
#define EXTRA_QUESTION 8	/* '?' (query, fragment) */
#define EXTRA_NO_SUBDELIMS 16	/* a zone: unreserved and "%XX" only */

/* Scan in [p, end) what a part of a URI may have, until a character that it may not: the pointer to
 * it, or NULL if a "%" is not followed by two hex digits. */
static const char *
scan_part(const char *p, const char *end, unsigned extra)
{
	for (; p < end; p++) {
		unsigned char c = (unsigned char) *p;

		if (c == '%') {
			if (end - p < 3 || !is_hex((unsigned char) p[1]) || !is_hex((unsigned char) p[2]))
				return NULL;
			p += 2;
		} else if (is_unreserved(c)) {
			continue;
		} else if (is_sub_delim(c)) {
			if (extra & EXTRA_NO_SUBDELIMS)
				break;
		} else if ((c == ':' && (extra & EXTRA_COLON)) || (c == '@' && (extra & EXTRA_AT)) ||
			   (c == '/' && (extra & EXTRA_SLASH)) || (c == '?' && (extra & EXTRA_QUESTION))) {
			continue;
		} else {
			break;
		}
	}
	return p;
}

/* [p, end) is exactly one part, and its "%XX"s, decoded, are UTF-8 (the host and its zone are) */
static int
part_pct_utf8(const char *p, const char *end)
{
	unsigned char buf[256];
	size_t n = 0;

	for (; p < end; p++) {
		if (n >= sizeof buf)
			return 1;		/* a longer host: not checked further */
		if (*p == '%') {
			buf[n++] = (unsigned char) (hex_value((unsigned char) p[1]) * 16 + hex_value((unsigned char) p[2]));
			p += 2;
		} else {
			buf[n++] = (unsigned char) *p;
		}
	}
	return utf8_valid(buf, n);
}

/* IPvFuture: "v" 1*HEXDIG "." 1*( unreserved / sub-delims / ":" ), in [p, end) */
static int
is_ipvfuture(const char *p, const char *end)
{
	const char *q;

	if (p >= end || (*p != 'v' && *p != 'V'))
		return 0;
	p++;
	for (q = p; q < end && is_hex((unsigned char) *q); q++)
		;
	if (q == p || q >= end || *q != '.')
		return 0;
	q++;
	if (q >= end)
		return 0;
	for (; q < end; q++)
		if (!is_unreserved((unsigned char) *q) && !is_sub_delim((unsigned char) *q) && *q != ':')
			return 0;
	return 1;
}

/* authority = [ userinfo "@" ] host [ ":" port ] in [p, end) */
static int
is_authority(const char *p, const char *end)
{
	const char *at = memchr(p, '@', (size_t) (end - p)), *host_end, *q;
	uint8_t a[16];

	if (at != NULL) {
		const char *stop = scan_part(p, at, EXTRA_COLON);

		if (stop != at)
			return 0;
		p = at + 1;
	}
	if (p < end && *p == '[') {
		const char *close = memchr(p, ']', (size_t) (end - p));

		if (close == NULL)
			return 0;
		{
			const char *inner = p + 1, *pct = memchr(inner, '%', (size_t) (close - inner));

			if (is_ipvfuture(inner, close)) {
				/* fine */
			} else if (pct == NULL) {
				if (!parse_ipv6(inner, close, a))
					return 0;
			} else {
				/* a zone: "%25" and 1*( unreserved / pct-encoded ) */
				const char *zone = pct + 3, *stop;

				if (close - pct < 4 || pct[1] != '2' || pct[2] != '5' || !parse_ipv6(inner, pct, a))
					return 0;
				stop = scan_part(zone, close, EXTRA_NO_SUBDELIMS);
				if (stop != close || !part_pct_utf8(zone, close))
					return 0;
			}
		}
		host_end = close + 1;
	} else {
		const char *colon = memchr(p, ':', (size_t) (end - p));
		const char *stop;

		host_end = colon != NULL ? colon : end;
		stop = scan_part(p, host_end, 0);
		if (stop != host_end || !part_pct_utf8(p, host_end))
			return 0;
	}
	if (host_end == end)
		return 1;
	if (*host_end != ':')
		return 0;
	for (q = host_end + 1; q < end; q++)
		if (!is_digit((unsigned char) *q))
			return 0;
	return 1;
}

/* One of the two URI grammars: URI (with a scheme) or, if `ref`, also a relative reference. */
static int
is_uri_impl(const char *s, int ref)
{
	const char *end = s + strlen(s), *p = s, *stop, *path_start;
	int has_scheme = 0;

	if (is_alpha((unsigned char) *p)) {
		const char *q = p + 1;

		while (q < end && (is_alpha((unsigned char) *q) || is_digit((unsigned char) *q) ||
				   *q == '+' || *q == '-' || *q == '.'))
			q++;
		if (q < end && *q == ':') {
			has_scheme = 1;
			p = q + 1;
		}
	}
	if (!has_scheme && !ref)
		return 0;
	if (end - p >= 2 && p[0] == '/' && p[1] == '/') {
		const char *auth = p + 2, *auth_end = auth;

		while (auth_end < end && *auth_end != '/' && *auth_end != '?' && *auth_end != '#')
			auth_end++;
		if (!is_authority(auth, auth_end))
			return 0;
		p = auth_end;
	} else if (!has_scheme && p < end && *p != '/' && *p != '?' && *p != '#') {
		/* path-noscheme: the first segment has no ':' */
		const char *q;

		for (q = p; q < end && *q != '/' && *q != '?' && *q != '#'; q++)
			if (*q == ':')
				return 0;
	}
	path_start = p;
	stop = scan_part(path_start, end, EXTRA_COLON | EXTRA_AT | EXTRA_SLASH);
	if (stop == NULL)
		return 0;
	p = stop;
	if (p < end && *p == '?') {
		stop = scan_part(p + 1, end, EXTRA_COLON | EXTRA_AT | EXTRA_SLASH | EXTRA_QUESTION);
		if (stop == NULL)
			return 0;
		p = stop;
	}
	if (p < end && *p == '#') {
		stop = scan_part(p + 1, end, EXTRA_COLON | EXTRA_AT | EXTRA_SLASH | EXTRA_QUESTION);
		if (stop == NULL)
			return 0;
		p = stop;
	}
	return p == end;
}

int
protobuf_c_validate_is_uri(const char *s)
{
	return is_uri_impl(s, 0);
}

int
protobuf_c_validate_is_uri_ref(const char *s)
{
	return is_uri_impl(s, 1);
}

/* ------------------------------------------------------------------ */
/* the regular expressions of the well-known rules */

int
protobuf_c_validate_is_uuid(const char *s)
{
	size_t i;

	if (strlen(s) != 36)
		return 0;
	for (i = 0; i < 36; i++) {
		if (i == 8 || i == 13 || i == 18 || i == 23) {
			if (s[i] != '-')
				return 0;
		} else if (!is_hex((unsigned char) s[i])) {
			return 0;
		}
	}
	return 1;
}

int
protobuf_c_validate_is_tuuid(const char *s)
{
	size_t i;

	if (strlen(s) != 32)
		return 0;
	for (i = 0; i < 32; i++)
		if (!is_hex((unsigned char) s[i]))
			return 0;
	return 1;
}

int
protobuf_c_validate_is_ulid(const char *s)
{
	size_t i;

	if (strlen(s) != 26 || s[0] < '0' || s[0] > '7')
		return 0;
	for (i = 1; i < 26; i++) {
		unsigned char c = (unsigned char) s[i];

		/* Crockford's base 32: no I, L, O or U */
		if (!is_digit(c) && !(is_alpha(c) && (c | 0x20) != 'i' && (c | 0x20) != 'l' &&
				      (c | 0x20) != 'o' && (c | 0x20) != 'u'))
			return 0;
	}
	return 1;
}

int
protobuf_c_validate_is_protobuf_fqn(const char *s, int leading_dot)
{
	int first = 1;

	if (leading_dot) {
		if (*s != '.')
			return 0;
		s++;
	}
	if (*s == 0)
		return 0;
	for (; *s != 0; s++) {
		unsigned char c = (unsigned char) *s;

		if (c == '.') {
			if (first)
				return 0;	/* an empty part */
			first = 1;
		} else if (is_alpha(c) || c == '_') {
			first = 0;
		} else if (is_digit(c) && !first) {
			continue;
		} else {
			return 0;
		}
	}
	return !first;
}

int
protobuf_c_validate_is_http_header_name(const char *s, int strict)
{
	if (*s == 0)
		return 0;
	if (!strict) {
		for (; *s != 0; s++)
			if (*s == '\n' || *s == '\r')
				return 0;
		return 1;
	}
	if (*s == ':')
		s++;
	if (*s == 0)
		return 0;
	for (; *s != 0; s++) {
		unsigned char c = (unsigned char) *s;

		if (!is_alpha(c) && !is_digit(c) && strchr("!#$%&'*+.^_|~`-", c) == NULL)
			return 0;
	}
	return 1;
}

int
protobuf_c_validate_is_http_header_value(const char *s, int strict)
{
	for (; *s != 0; s++) {
		unsigned char c = (unsigned char) *s;

		if (strict ? ((c < 0x20 && c != '\t') || c == 0x7f) : (c == '\n' || c == '\r'))
			return 0;
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* bytes */

int
protobuf_c_validate_bytes_is_ip(const ProtobufCBinaryData *d, int version)
{
	if (version == 4)
		return d->len == 4;
	if (version == 6)
		return d->len == 16;
	return d->len == 4 || d->len == 16;
}
