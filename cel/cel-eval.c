/*
 * CEL: the evaluator. A program is a tree that is walked, with the values of `this` and the other
 * variables bound. Everything that an evaluation makes lives in its arena. A value of CEL that is an
 * error is a value like the others (it goes through the operators, and `false && error` is false).
 */
#define _GNU_SOURCE 1
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cel-internal.h"
#include "../protobuf-c-protovalidate/protobuf-c-protovalidate.h"

#define MAX_EVAL_DEPTH 400

/* ------------------------------------------------------------------ */
/* values */

static Value
v_null(void)
{
	Value v;

	memset(&v, 0, sizeof v);
	v.k = V_NULL;
	return v;
}

static Value
v_bool(int b)
{
	Value v = v_null();

	v.k = V_BOOL;
	v.v.b = b != 0;
	return v;
}

static Value
v_int(int64_t i)
{
	Value v = v_null();

	v.k = V_INT;
	v.v.i = i;
	return v;
}

static Value
v_uint(uint64_t u)
{
	Value v = v_null();

	v.k = V_UINT;
	v.v.u = u;
	return v;
}

static Value
v_double(double d)
{
	Value v = v_null();

	v.k = V_DOUBLE;
	v.v.d = d;
	return v;
}

static Value
v_str(VKind k, const char *p, size_t n)
{
	Value v = v_null();

	v.k = k;
	v.v.s.p = p;
	v.v.s.n = n;
	return v;
}

static Value
v_time(VKind k, int64_t sec, int32_t nsec)
{
	Value v = v_null();

	v.k = k;
	v.v.t.sec = sec;
	v.v.t.nsec = nsec;
	return v;
}

Value
cel_error(CelCtx *c, const char *fmt, ...)
{
	Value v = v_null();
	va_list ap;
	char tmp[256];
	size_t n;
	char *copy;

	va_start(ap, fmt);
	vsnprintf(tmp, sizeof tmp, fmt, ap);
	va_end(ap);
	n = strlen(tmp);
	copy = cel_strndup(c->a, tmp, n);
	v.k = V_ERROR;
	v.v.err = copy != NULL ? copy : "out of memory";
	return v;
}

static Value
v_list(CelCtx *c, size_t n)
{
	Value v = v_null();
	CelList *l = cel_alloc(c->a, sizeof *l);

	if (l == NULL || (n > 0 && (l->items = cel_alloc(c->a, n * sizeof(Value))) == NULL))
		return cel_error(c, "out of memory");
	l->n = n;
	v.k = V_LIST;
	v.v.list = l;
	return v;
}

static Value
v_map(CelCtx *c, size_t n)
{
	Value v = v_null();
	CelMap *m = cel_alloc(c->a, sizeof *m);

	if (m == NULL || (n > 0 && ((m->keys = cel_alloc(c->a, n * sizeof(Value))) == NULL ||
				    (m->values = cel_alloc(c->a, n * sizeof(Value))) == NULL)))
		return cel_error(c, "out of memory");
	m->n = n;
	v.k = V_MAP;
	v.v.map = m;
	return v;
}

#define IS_ERR(x) ((x).k == V_ERROR)

static const char *
kind_name(VKind k)
{
	switch (k) {
	case V_NULL: return "null_type";
	case V_BOOL: return "bool";
	case V_INT: return "int";
	case V_UINT: return "uint";
	case V_DOUBLE: return "double";
	case V_STRING: return "string";
	case V_BYTES: return "bytes";
	case V_LIST: return "list";
	case V_MAP: return "map";
	case V_DURATION: return "google.protobuf.Duration";
	case V_TIMESTAMP: return "google.protobuf.Timestamp";
	case V_MESSAGE: return "message";
	default: return "error";
	}
}

/* ------------------------------------------------------------------ */
/* numbers */

static int
is_num(const Value *v)
{
	return v->k == V_INT || v->k == V_UINT || v->k == V_DOUBLE;
}

/* the order of two numbers of any of the three kinds: -1, 0, 1, or 2 if there is none (a NaN) */
static int
cmp_num(const Value *a, const Value *b)
{
	if (a->k == b->k) {
		switch (a->k) {
		case V_INT: return a->v.i < b->v.i ? -1 : a->v.i > b->v.i;
		case V_UINT: return a->v.u < b->v.u ? -1 : a->v.u > b->v.u;
		default:
			if (isnan(a->v.d) || isnan(b->v.d))
				return 2;
			return a->v.d < b->v.d ? -1 : a->v.d > b->v.d;
		}
	}
	if (a->k == V_DOUBLE || b->k == V_DOUBLE) {
		const Value *d = a->k == V_DOUBLE ? a : b, *o = a->k == V_DOUBLE ? b : a;
		int r;			/* o compared with d */

		if (isnan(d->v.d))
			return 2;
		if (o->k == V_INT) {
			if (d->v.d >= 9223372036854775808.0)
				r = -1;
			else if (d->v.d < -9223372036854775808.0)
				r = 1;
			else {
				double f = floor(d->v.d);
				int64_t t = (int64_t) f;

				r = o->v.i < t ? -1 : o->v.i > t ? 1 : (d->v.d > f ? -1 : 0);
			}
		} else {
			if (d->v.d >= 18446744073709551616.0)
				r = -1;
			else if (d->v.d < 0)
				r = 1;
			else {
				double f = floor(d->v.d);
				uint64_t t = (uint64_t) f;

				r = o->v.u < t ? -1 : o->v.u > t ? 1 : (d->v.d > f ? -1 : 0);
			}
		}
		return a == d ? -r : r;
	}
	/* int and uint */
	{
		const Value *i = a->k == V_INT ? a : b, *u = a->k == V_INT ? b : a;
		int r;			/* i compared with u */

		if (i->v.i < 0)
			r = -1;
		else
			r = (uint64_t) i->v.i < u->v.u ? -1 : (uint64_t) i->v.i > u->v.u;
		return a == i ? r : -r;
	}
}

/* ------------------------------------------------------------------ */
/* durations and timestamps */

#define NS 1000000000
#define MAX_DURATION_SECONDS INT64_C(315576000000)	/* about 10000 years, as protobuf says */
#define MIN_TIMESTAMP_SECONDS (-INT64_C(62135596800))	/* 0001-01-01T00:00:00Z */
#define MAX_TIMESTAMP_SECONDS INT64_C(253402300799)	/* 9999-12-31T23:59:59Z */

/* days since 1970-01-01 of a civil date, and back (Howard Hinnant's algorithms) */
static int64_t
days_from_civil(int64_t y, unsigned m, unsigned d)
{
	int64_t era;
	unsigned yoe, doy, doe;

	y -= m <= 2;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = (unsigned) (y - era * 400);
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + (int64_t) doe - 719468;
}

static void
civil_from_days(int64_t z, int64_t *y, unsigned *m, unsigned *d)
{
	int64_t era;
	unsigned doe, yoe, doy, mp;

	z += 719468;
	era = (z >= 0 ? z : z - 146096) / 146097;
	doe = (unsigned) (z - era * 146097);
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	*y = (int64_t) yoe + era * 400;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	*d = doy - (153 * mp + 2) / 5 + 1;
	*m = mp < 10 ? mp + 3 : mp - 9;
	*y += *m <= 2;
}

static void
frac_text(char *out, size_t size, int32_t nsec)
{
	char frac[16];
	size_t len;

	if (nsec == 0) {
		out[0] = 0;
		return;
	}
	snprintf(frac, sizeof frac, "%09d", (int) nsec);
	len = strlen(frac);
	while (len > 0 && frac[len - 1] == '0')
		frac[--len] = 0;
	snprintf(out, size, ".%s", frac);
}

static void
duration_text(char *out, size_t size, int64_t sec, int32_t nsec)
{
	char frac[16];
	const char *sign = (sec < 0 || nsec < 0) ? "-" : "";

	if (sec < 0)
		sec = -sec;
	if (nsec < 0)
		nsec = -nsec;
	frac_text(frac, sizeof frac, nsec);
	snprintf(out, size, "%s%lld%ss", sign, (long long) sec, frac);
}

static void
timestamp_text(char *out, size_t size, int64_t sec, int32_t nsec)
{
	int64_t days = sec / 86400, rem = sec % 86400, y;
	unsigned m, d;
	char frac[16];

	if (rem < 0) {
		rem += 86400;
		days--;
	}
	civil_from_days(days, &y, &m, &d);
	frac_text(frac, sizeof frac, nsec);
	snprintf(out, size, "%04lld-%02u-%02uT%02lld:%02lld:%02lld%sZ", (long long) y, m, d,
		 (long long) (rem / 3600), (long long) (rem % 3600 / 60), (long long) (rem % 60), frac);
}

/* a duration as Go reads it: "1h30m", "-1.5s", "100ms" */
static int
parse_duration(const char *s, size_t n, int64_t *sec, int32_t *nsec)
{
	size_t i = 0;
	int neg = 0;
	__int128 total = 0;			/* nanoseconds */

	if (i < n && (s[i] == '-' || s[i] == '+'))
		neg = s[i++] == '-';
	if (i == n)
		return 0;
	if (n - i == 1 && s[i] == '0') {
		*sec = 0;
		*nsec = 0;
		return 1;
	}
	while (i < n) {
		__int128 whole = 0, frac = 0, scale = 1, unit = 0;
		int any = 0;

		while (i < n && s[i] >= '0' && s[i] <= '9') {
			whole = whole * 10 + (s[i] - '0');
			if (whole > ((__int128) 1 << 100))
				return 0;
			i++;
			any = 1;
		}
		if (i < n && s[i] == '.') {
			i++;
			while (i < n && s[i] >= '0' && s[i] <= '9') {
				if (scale < (__int128) 1000000000000000000LL) {
					frac = frac * 10 + (s[i] - '0');
					scale *= 10;
				}
				i++;
				any = 1;
			}
		}
		if (!any)
			return 0;
		if (n - i >= 2 && s[i] == 'm' && s[i + 1] == 's') {
			unit = 1000000;
			i += 2;
		} else if (n - i >= 2 && (unsigned char) s[i] == 0xc2 && (unsigned char) s[i + 1] == 0xb5 && n - i >= 3 && s[i + 2] == 's') {
			unit = 1000;
			i += 3;
		} else if (n - i >= 2 && s[i] == 'u' && s[i + 1] == 's') {
			unit = 1000;
			i += 2;
		} else if (n - i >= 2 && s[i] == 'n' && s[i + 1] == 's') {
			unit = 1;
			i += 2;
		} else if (i < n && s[i] == 'h') {
			unit = (__int128) 3600 * NS;
			i++;
		} else if (i < n && s[i] == 'm') {
			unit = (__int128) 60 * NS;
			i++;
		} else if (i < n && s[i] == 's') {
			unit = NS;
			i++;
		} else {
			return 0;
		}
		total += whole * unit + frac * unit / scale;
		if (total > ((__int128) MAX_DURATION_SECONDS + 1) * NS)
			return 0;
	}
	if (neg)
		total = -total;
	*sec = (int64_t) (total / NS);
	*nsec = (int32_t) (total % NS);
	if (*sec > MAX_DURATION_SECONDS || *sec < -MAX_DURATION_SECONDS)
		return 0;
	return 1;
}

/* RFC 3339: 2006-01-02T15:04:05.999999999Z, or with an offset */
static int
parse_timestamp(const char *s, size_t n, int64_t *sec, int32_t *nsec)
{
	unsigned y, mo, d, h, mi, se;
	size_t i = 0;
	int64_t days;
	int off = 0;

	if (n < 20)
		return 0;
#define DIG(k) (s[k] >= '0' && s[k] <= '9')
#define NUM2(k) ((unsigned) ((s[k] - '0') * 10 + (s[k + 1] - '0')))
	if (!(DIG(0) && DIG(1) && DIG(2) && DIG(3) && s[4] == '-' && DIG(5) && DIG(6) && s[7] == '-' && DIG(8) &&
	      DIG(9) && (s[10] == 'T' || s[10] == 't') && DIG(11) && DIG(12) && s[13] == ':' && DIG(14) &&
	      DIG(15) && s[16] == ':' && DIG(17) && DIG(18)))
		return 0;
	y = (unsigned) ((s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0'));
	mo = NUM2(5);
	d = NUM2(8);
	h = NUM2(11);
	mi = NUM2(14);
	se = NUM2(17);
	i = 19;
	*nsec = 0;
	if (i < n && s[i] == '.') {
		int digits = 0;
		int64_t f = 0;

		i++;
		while (i < n && s[i] >= '0' && s[i] <= '9') {
			if (digits < 9) {
				f = f * 10 + (s[i] - '0');
				digits++;
			}
			i++;
		}
		if (digits == 0)
			return 0;
		while (digits++ < 9)
			f *= 10;
		*nsec = (int32_t) f;
	}
	if (i < n && (s[i] == 'Z' || s[i] == 'z')) {
		i++;
	} else if (i + 6 == n && (s[i] == '+' || s[i] == '-') && DIG(i + 1) && DIG(i + 2) && s[i + 3] == ':' &&
		   DIG(i + 4) && DIG(i + 5)) {
		off = (int) (NUM2(i + 1) * 3600 + NUM2(i + 4) * 60);
		if (s[i] == '-')
			off = -off;
		i += 6;
	} else {
		return 0;
	}
#undef DIG
#undef NUM2
	if (i != n || mo < 1 || mo > 12 || d < 1 || h > 23 || mi > 59 || se > 60 || y < 1)
		return 0;
	{
		static const unsigned mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
		unsigned max = mdays[mo - 1] + (mo == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));

		if (d > max)
			return 0;
	}
	days = days_from_civil(y, mo, d);
	*sec = days * 86400 + (int64_t) h * 3600 + (int64_t) mi * 60 + (int64_t) se - off;
	return *sec >= MIN_TIMESTAMP_SECONDS && *sec <= MAX_TIMESTAMP_SECONDS;
}

/* ------------------------------------------------------------------ */
/* strings */

static size_t
utf8_len(const char *s, size_t n)
{
	size_t i, count = 0;

	for (i = 0; i < n; i++)
		if (((unsigned char) s[i] & 0xc0) != 0x80)
			count++;
	return count;
}

/* the byte offset of the `k`th code point (k == the length gives n) */
static size_t
utf8_offset(const char *s, size_t n, size_t k)
{
	size_t i = 0;

	while (i < n && k > 0) {
		i++;
		while (i < n && ((unsigned char) s[i] & 0xc0) == 0x80)
			i++;
		k--;
	}
	return i;
}

static int
str_eq(const Value *a, const Value *b)
{
	return a->v.s.n == b->v.s.n && (a->v.s.n == 0 || memcmp(a->v.s.p, b->v.s.p, a->v.s.n) == 0);
}

static int
str_cmp(const Value *a, const Value *b)
{
	size_t n = a->v.s.n < b->v.s.n ? a->v.s.n : b->v.s.n;
	int r = n ? memcmp(a->v.s.p, b->v.s.p, n) : 0;

	if (r != 0)
		return r < 0 ? -1 : 1;
	return a->v.s.n < b->v.s.n ? -1 : a->v.s.n > b->v.s.n;
}

/* ------------------------------------------------------------------ */
/* equality */

static int values_equal(const Value *a, const Value *b);

static int
values_equal(const Value *a, const Value *b)
{
	size_t i, j;

	if (is_num(a) && is_num(b))
		return cmp_num(a, b) == 0;
	if (a->k != b->k)
		return 0;
	switch (a->k) {
	case V_NULL:
		return 1;
	case V_BOOL:
		return a->v.b == b->v.b;
	case V_STRING:
	case V_BYTES:
		return str_eq(a, b);
	case V_DURATION:
	case V_TIMESTAMP:
		return a->v.t.sec == b->v.t.sec && a->v.t.nsec == b->v.t.nsec;
	case V_LIST:
		if (a->v.list->n != b->v.list->n)
			return 0;
		for (i = 0; i < a->v.list->n; i++)
			if (!values_equal(&a->v.list->items[i], &b->v.list->items[i]))
				return 0;
		return 1;
	case V_MAP:
		if (a->v.map->n != b->v.map->n)
			return 0;
		for (i = 0; i < a->v.map->n; i++) {
			for (j = 0; j < b->v.map->n; j++)
				if (values_equal(&a->v.map->keys[i], &b->v.map->keys[j]))
					break;
			if (j == b->v.map->n || !values_equal(&a->v.map->values[i], &b->v.map->values[j]))
				return 0;
		}
		return 1;
	case V_MESSAGE: {
		size_t na, nb;
		uint8_t *pa, *pb;
		int same;

		if (a->v.msg->descriptor != b->v.msg->descriptor)
			return 0;
		na = protobuf_c_message_get_packed_size(a->v.msg);
		nb = protobuf_c_message_get_packed_size(b->v.msg);
		if (na != nb)
			return 0;
		pa = malloc(na ? na : 1);
		pb = malloc(nb ? nb : 1);
		same = 0;
		if (pa != NULL && pb != NULL) {
			protobuf_c_message_pack(a->v.msg, pa);
			protobuf_c_message_pack(b->v.msg, pb);
			same = memcmp(pa, pb, na) == 0;
		}
		free(pa);
		free(pb);
		return same;
	}
	default:
		return 0;
	}
}

/* ------------------------------------------------------------------ */
/* printing */

typedef struct {
	char *p;
	size_t n, cap;
} Sb;

static void
sb_put(Sb *b, const char *s, size_t n)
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
sb_puts(Sb *b, const char *s)
{
	sb_put(b, s, strlen(s));
}

/* a double as CEL's string() has it: the shortest text that reads back, +Inf, -Inf, NaN */
static void
double_text(char *out, size_t size, double d)
{
	int prec;

	if (isnan(d)) {
		snprintf(out, size, "NaN");
		return;
	}
	if (isinf(d)) {
		snprintf(out, size, d > 0 ? "+Inf" : "-Inf");
		return;
	}
	for (prec = 15; prec <= 17; prec++) {
		snprintf(out, size, "%.*g", prec, d);
		if (strtod(out, NULL) == d)
			break;
	}
}

/* `quote`: strings in quotes, as in a list; else bare, as string() has them */
static void
value_text(Sb *b, const Value *v, int quote)
{
	char tmp[96];
	size_t i;

	switch (v->k) {
	case V_NULL: sb_puts(b, "null"); break;
	case V_BOOL: sb_puts(b, v->v.b ? "true" : "false"); break;
	case V_INT: snprintf(tmp, sizeof tmp, "%lld", (long long) v->v.i); sb_puts(b, tmp); break;
	case V_UINT: snprintf(tmp, sizeof tmp, quote ? "%lluu" : "%llu", (unsigned long long) v->v.u); sb_puts(b, tmp); break;
	case V_DOUBLE:
		double_text(tmp, sizeof tmp, v->v.d);
		sb_puts(b, tmp);
		if (quote && strpbrk(tmp, ".eIN") == NULL)
			sb_puts(b, ".0");
		break;
	case V_STRING:
	case V_BYTES:
		if (quote) {
			sb_puts(b, v->k == V_BYTES ? "b\"" : "\"");
			for (i = 0; i < v->v.s.n; i++) {
				unsigned char ch = (unsigned char) v->v.s.p[i];

				if (ch == '"' || ch == '\\') {
					tmp[0] = '\\';
					tmp[1] = (char) ch;
					sb_put(b, tmp, 2);
				} else if (ch == '\n') {
					sb_puts(b, "\\n");
				} else if (ch < 0x20 || ch == 0x7f || (v->k == V_BYTES && ch >= 0x80)) {
					snprintf(tmp, sizeof tmp, "\\x%02x", ch);
					sb_puts(b, tmp);
				} else {
					sb_put(b, (const char *) &ch, 1);
				}
			}
			sb_puts(b, "\"");
		} else {
			sb_put(b, v->v.s.p, v->v.s.n);
		}
		break;
	case V_LIST:
		sb_puts(b, "[");
		for (i = 0; i < v->v.list->n; i++) {
			if (i > 0)
				sb_puts(b, ", ");
			value_text(b, &v->v.list->items[i], 1);
		}
		sb_puts(b, "]");
		break;
	case V_MAP:
		sb_puts(b, "{");
		for (i = 0; i < v->v.map->n; i++) {
			if (i > 0)
				sb_puts(b, ", ");
			value_text(b, &v->v.map->keys[i], 1);
			sb_puts(b, ": ");
			value_text(b, &v->v.map->values[i], 1);
		}
		sb_puts(b, "}");
		break;
	case V_DURATION:
		duration_text(tmp, sizeof tmp, v->v.t.sec, v->v.t.nsec);
		if (quote)
			sb_puts(b, "duration(\"");
		sb_puts(b, tmp);
		if (quote)
			sb_puts(b, "\")");
		break;
	case V_TIMESTAMP:
		timestamp_text(tmp, sizeof tmp, v->v.t.sec, v->v.t.nsec);
		if (quote)
			sb_puts(b, "timestamp(\"");
		sb_puts(b, tmp);
		if (quote)
			sb_puts(b, "\")");
		break;
	case V_MESSAGE:
		sb_puts(b, v->v.msg->descriptor->name);
		sb_puts(b, "{...}");
		break;
	case V_ERROR:
		sb_puts(b, "error: ");
		sb_puts(b, v->v.err);
		break;
	}
}

char *
cel_value_debug(const Value *v)
{
	Sb b = { 0 };

	value_text(&b, v, 1);
	if (b.p == NULL)
		b.p = strdup("");
	return b.p;
}

/* the text of `v` in the arena, as string() would make it */
static Value
to_string_value(CelCtx *c, const Value *v)
{
	Sb b = { 0 };
	char *copy;
	Value r;

	size_t n;

	value_text(&b, v, 0);
	n = b.n;
	copy = cel_strndup(c->a, b.p != NULL ? b.p : "", n);
	free(b.p);
	if (copy == NULL)
		return cel_error(c, "out of memory");
	r = v_str(V_STRING, copy, n);
	return r;
}

/* ------------------------------------------------------------------ */
/* operators */

static Value
no_overload(CelCtx *c, const char *op, const Value *a, const Value *b)
{
	if (b != NULL)
		return cel_error(c, "no such overload: %s %s %s", kind_name(a->k), op, kind_name(b->k));
	return cel_error(c, "no such overload: %s %s", op, kind_name(a->k));
}

static Value
dur_from_ns(CelCtx *c, __int128 total)
{
	if (total > (__int128) MAX_DURATION_SECONDS * NS || total < -(__int128) MAX_DURATION_SECONDS * NS)
		return cel_error(c, "duration out of range");
	return v_time(V_DURATION, (int64_t) (total / NS), (int32_t) (total % NS));
}

static Value
ts_from_ns(CelCtx *c, __int128 total)
{
	__int128 sec = total / NS, rem = total % NS;

	if (rem < 0) {
		rem += NS;
		sec--;
	}
	if (sec < MIN_TIMESTAMP_SECONDS || sec > MAX_TIMESTAMP_SECONDS)
		return cel_error(c, "timestamp out of range");
	return v_time(V_TIMESTAMP, (int64_t) sec, (int32_t) rem);
}

static __int128
time_ns(const Value *v)
{
	return (__int128) v->v.t.sec * NS + v->v.t.nsec;
}

static Value
arith(CelCtx *c, Op op, const Value *a, const Value *b)
{
	static const char *const names[] = { "+", "-", "*", "/", "%" };
	const char *name = names[op];

	if (a->k == V_INT && b->k == V_INT) {
		int64_t r;

		switch (op) {
		case OP_ADD: return __builtin_add_overflow(a->v.i, b->v.i, &r) ? cel_error(c, "integer overflow") : v_int(r);
		case OP_SUB: return __builtin_sub_overflow(a->v.i, b->v.i, &r) ? cel_error(c, "integer overflow") : v_int(r);
		case OP_MUL: return __builtin_mul_overflow(a->v.i, b->v.i, &r) ? cel_error(c, "integer overflow") : v_int(r);
		case OP_DIV:
			if (b->v.i == 0)
				return cel_error(c, "division by zero");
			if (a->v.i == INT64_MIN && b->v.i == -1)
				return cel_error(c, "integer overflow");
			return v_int(a->v.i / b->v.i);
		default:
			if (b->v.i == 0)
				return cel_error(c, "modulus by zero");
			if (a->v.i == INT64_MIN && b->v.i == -1)
				return v_int(0);
			return v_int(a->v.i % b->v.i);
		}
	}
	if (a->k == V_UINT && b->k == V_UINT) {
		uint64_t r;

		switch (op) {
		case OP_ADD: return __builtin_add_overflow(a->v.u, b->v.u, &r) ? cel_error(c, "unsigned integer overflow") : v_uint(r);
		case OP_SUB: return __builtin_sub_overflow(a->v.u, b->v.u, &r) ? cel_error(c, "unsigned integer overflow") : v_uint(r);
		case OP_MUL: return __builtin_mul_overflow(a->v.u, b->v.u, &r) ? cel_error(c, "unsigned integer overflow") : v_uint(r);
		case OP_DIV: return b->v.u == 0 ? cel_error(c, "division by zero") : v_uint(a->v.u / b->v.u);
		default: return b->v.u == 0 ? cel_error(c, "modulus by zero") : v_uint(a->v.u % b->v.u);
		}
	}
	if (a->k == V_DOUBLE && b->k == V_DOUBLE) {
		switch (op) {
		case OP_ADD: return v_double(a->v.d + b->v.d);
		case OP_SUB: return v_double(a->v.d - b->v.d);
		case OP_MUL: return v_double(a->v.d * b->v.d);
		case OP_DIV: return v_double(a->v.d / b->v.d);
		default: return no_overload(c, name, a, b);
		}
	}
	if (op == OP_ADD) {
		if ((a->k == V_STRING && b->k == V_STRING) || (a->k == V_BYTES && b->k == V_BYTES)) {
			size_t n = a->v.s.n + b->v.s.n;
			char *p = cel_alloc(c->a, n + 1);

			if (p == NULL)
				return cel_error(c, "out of memory");
			memcpy(p, a->v.s.p, a->v.s.n);
			memcpy(p + a->v.s.n, b->v.s.p, b->v.s.n);
			return v_str(a->k, p, n);
		}
		if (a->k == V_LIST && b->k == V_LIST) {
			Value r = v_list(c, a->v.list->n + b->v.list->n);

			if (IS_ERR(r))
				return r;
			if (a->v.list->n > 0)
				memcpy(r.v.list->items, a->v.list->items, a->v.list->n * sizeof(Value));
			if (b->v.list->n > 0)
				memcpy(r.v.list->items + a->v.list->n, b->v.list->items, b->v.list->n * sizeof(Value));
			return r;
		}
		if (a->k == V_DURATION && b->k == V_DURATION)
			return dur_from_ns(c, time_ns(a) + time_ns(b));
		if (a->k == V_TIMESTAMP && b->k == V_DURATION)
			return ts_from_ns(c, time_ns(a) + time_ns(b));
		if (a->k == V_DURATION && b->k == V_TIMESTAMP)
			return ts_from_ns(c, time_ns(a) + time_ns(b));
	}
	if (op == OP_SUB) {
		if (a->k == V_DURATION && b->k == V_DURATION)
			return dur_from_ns(c, time_ns(a) - time_ns(b));
		if (a->k == V_TIMESTAMP && b->k == V_DURATION)
			return ts_from_ns(c, time_ns(a) - time_ns(b));
		if (a->k == V_TIMESTAMP && b->k == V_TIMESTAMP)
			return dur_from_ns(c, time_ns(a) - time_ns(b));
	}
	return no_overload(c, name, a, b);
}

/* < <= > >=: the order of two values of kinds that have one */
static Value
compare(CelCtx *c, Op op, const Value *a, const Value *b)
{
	static const char *const names[] = { "<", "<=", ">", ">=" };
	int r;

	if (is_num(a) && is_num(b)) {
		r = cmp_num(a, b);
		if (r == 2)
			return v_bool(0);		/* a NaN is not less, nor greater, than anything */
	} else if (a->k == b->k && (a->k == V_STRING || a->k == V_BYTES)) {
		r = str_cmp(a, b);
	} else if (a->k == V_BOOL && b->k == V_BOOL) {
		r = a->v.b < b->v.b ? -1 : a->v.b > b->v.b;
	} else if (a->k == b->k && (a->k == V_DURATION || a->k == V_TIMESTAMP)) {
		__int128 x = time_ns(a), y = time_ns(b);

		r = x < y ? -1 : x > y;
	} else {
		return no_overload(c, names[op - OP_LT], a, b);
	}
	switch (op) {
	case OP_LT: return v_bool(r < 0);
	case OP_LE: return v_bool(r <= 0);
	case OP_GT: return v_bool(r > 0);
	default: return v_bool(r >= 0);
	}
}

static int
list_has(const CelList *l, const Value *x)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		if (values_equal(&l->items[i], x))
			return 1;
	return 0;
}

static const Value *
map_find(const CelMap *m, const Value *key)
{
	size_t i;

	for (i = 0; i < m->n; i++)
		if (values_equal(&m->keys[i], key))
			return &m->values[i];
	return NULL;
}

/* ------------------------------------------------------------------ */
/* the functions */

typedef Value (*Fn)(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t n_args);

static Value
fn_size(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *x = recv != NULL ? recv : &args[0];

	(void) n; (void) na;
	switch (x->k) {
	case V_STRING: return v_int((int64_t) utf8_len(x->v.s.p, x->v.s.n));
	case V_BYTES: return v_int((int64_t) x->v.s.n);
	case V_LIST: return v_int((int64_t) x->v.list->n);
	case V_MAP: return v_int((int64_t) x->v.map->n);
	default: return cel_error(c, "no such overload: size(%s)", kind_name(x->k));
	}
}

static Value
fn_starts_ends_contains(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *s = recv, *t = &args[0];

	(void) na;
	if (!(s->k == V_STRING && t->k == V_STRING) && !(s->k == V_BYTES && t->k == V_BYTES))
		return cel_error(c, "no such overload: %s.%s(%s)", kind_name(s->k), n->name, kind_name(t->k));
	if (n->name[0] == 's')
		return v_bool(t->v.s.n <= s->v.s.n && (t->v.s.n == 0 || memcmp(s->v.s.p, t->v.s.p, t->v.s.n) == 0));
	if (n->name[0] == 'e')
		return v_bool(t->v.s.n <= s->v.s.n &&
			      (t->v.s.n == 0 || memcmp(s->v.s.p + s->v.s.n - t->v.s.n, t->v.s.p, t->v.s.n) == 0));
	if (t->v.s.n == 0)
		return v_bool(1);
	return v_bool(memmem(s->v.s.p, s->v.s.n, t->v.s.p, t->v.s.n) != NULL);
}

static Value
fn_matches(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *s = recv != NULL ? recv : &args[0];
	const Value *re = recv != NULL ? &args[0] : &args[1];
	const char *err = NULL;
	int r;

	(void) na;
	if (s->k != V_STRING || re->k != V_STRING)
		return cel_error(c, "no such overload: matches(%s, %s)", kind_name(s->k), kind_name(re->k));
	if (n->re.pattern != NULL) {
		/* a literal: compiled once, by whichever thread comes first */
		r = protobuf_c_validate_pattern_matches((ProtobufCValidatePattern *) &n->re, s->v.s.p, s->v.s.n, &err);
	} else {
		ProtobufCValidatePattern tmp = PROTOBUF_C_VALIDATE_PATTERN_INIT(NULL);
		char *pat = cel_strndup(c->a, re->v.s.p, re->v.s.n);

		if (pat == NULL)
			return cel_error(c, "out of memory");
		tmp.pattern = pat;
		r = protobuf_c_validate_pattern_matches(&tmp, s->v.s.p, s->v.s.n, &err);
		protobuf_c_validate_pattern_free(&tmp);
	}
	if (r < 0)
		return cel_error(c, "matches: %s", err != NULL ? err : "failed");
	return v_bool(r);
}

static Value
fn_case(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	char *p;
	size_t i;
	int upper = n->name[0] == 'u';

	(void) args; (void) na;
	if (recv->k != V_STRING)
		return cel_error(c, "no such overload: %s", n->name);
	p = cel_strndup(c->a, recv->v.s.p, recv->v.s.n);
	if (p == NULL)
		return cel_error(c, "out of memory");
	for (i = 0; i < recv->v.s.n; i++)
		if (upper ? (p[i] >= 'a' && p[i] <= 'z') : (p[i] >= 'A' && p[i] <= 'Z'))
			p[i] = (char) (p[i] ^ 0x20);
	return v_str(V_STRING, p, recv->v.s.n);
}

static Value
fn_trim(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	size_t a = 0, b;

	(void) n; (void) args; (void) na;
	if (recv->k != V_STRING)
		return cel_error(c, "no such overload: trim");
	b = recv->v.s.n;
	while (a < b && strchr(" \t\n\r\v\f", recv->v.s.p[a]) != NULL && recv->v.s.p[a] != 0)
		a++;
	while (b > a && strchr(" \t\n\r\v\f", recv->v.s.p[b - 1]) != NULL && recv->v.s.p[b - 1] != 0)
		b--;
	return v_str(V_STRING, recv->v.s.p + a, b - a);
}

static Value
fn_replace(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *from = &args[0], *to = &args[1];
	int64_t limit = -1;
	size_t i = 0, cap, len = 0;
	char *out;

	(void) n;
	if (recv->k != V_STRING || from->k != V_STRING || to->k != V_STRING || (na == 3 && args[2].k != V_INT))
		return cel_error(c, "no such overload: replace");
	if (na == 3)
		limit = args[2].v.i;
	cap = recv->v.s.n + 1;
	if (from->v.s.n > 0 && to->v.s.n > from->v.s.n)
		cap += (recv->v.s.n / from->v.s.n + 1) * (to->v.s.n - from->v.s.n);
	else if (from->v.s.n == 0)
		cap += (recv->v.s.n + 1) * to->v.s.n;
	out = cel_alloc(c->a, cap + 1);
	if (out == NULL)
		return cel_error(c, "out of memory");
	if (from->v.s.n == 0) {			/* between every code point */
		int64_t done = 0;

		for (;;) {
			if (limit < 0 || done < limit) {
				memcpy(out + len, to->v.s.p, to->v.s.n);
				len += to->v.s.n;
				done++;
			}
			if (i >= recv->v.s.n)
				break;
			do
				out[len++] = recv->v.s.p[i++];
			while (i < recv->v.s.n && ((unsigned char) recv->v.s.p[i] & 0xc0) == 0x80);
		}
	} else {
		int64_t done = 0;

		while (i < recv->v.s.n) {
			if ((limit < 0 || done < limit) && i + from->v.s.n <= recv->v.s.n &&
			    memcmp(recv->v.s.p + i, from->v.s.p, from->v.s.n) == 0) {
				memcpy(out + len, to->v.s.p, to->v.s.n);
				len += to->v.s.n;
				i += from->v.s.n;
				done++;
			} else {
				out[len++] = recv->v.s.p[i++];
			}
		}
	}
	return v_str(V_STRING, out, len);
}

static Value
fn_split(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *sep = &args[0];
	int64_t limit = -1;
	size_t count = 1, i, start = 0, k = 0;
	Value r;

	(void) n;
	if (recv->k != V_STRING || sep->k != V_STRING || (na == 2 && args[1].k != V_INT))
		return cel_error(c, "no such overload: split");
	if (na == 2)
		limit = args[1].v.i;
	if (limit == 0)
		return v_list(c, 0);
	if (sep->v.s.n == 0) {
		r = v_list(c, utf8_len(recv->v.s.p, recv->v.s.n));
		if (IS_ERR(r))
			return r;
		for (i = 0; i < r.v.list->n; i++) {
			size_t len = utf8_offset(recv->v.s.p + start, recv->v.s.n - start, 1);

			r.v.list->items[i] = v_str(V_STRING, recv->v.s.p + start, len);
			start += len;
		}
		return r;
	}
	for (i = 0; i + sep->v.s.n <= recv->v.s.n; i++)
		if (memcmp(recv->v.s.p + i, sep->v.s.p, sep->v.s.n) == 0) {
			count++;
			i += sep->v.s.n - 1;
		}
	if (limit > 0 && (size_t) limit < count)
		count = (size_t) limit;
	r = v_list(c, count);
	if (IS_ERR(r))
		return r;
	for (i = 0; i + sep->v.s.n <= recv->v.s.n && k + 1 < count; i++)
		if (memcmp(recv->v.s.p + i, sep->v.s.p, sep->v.s.n) == 0) {
			r.v.list->items[k++] = v_str(V_STRING, recv->v.s.p + start, i - start);
			start = i + sep->v.s.n;
			i = start - 1;
		}
	r.v.list->items[k] = v_str(V_STRING, recv->v.s.p + start, recv->v.s.n - start);
	return r;
}

static Value
fn_join(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const char *sep = "";
	size_t sep_n = 0, i, len = 0;
	char *out;

	(void) n;
	if (recv->k != V_LIST)
		return cel_error(c, "no such overload: join");
	if (na == 1) {
		if (args[0].k != V_STRING)
			return cel_error(c, "no such overload: join");
		sep = args[0].v.s.p;
		sep_n = args[0].v.s.n;
	}
	for (i = 0; i < recv->v.list->n; i++) {
		if (recv->v.list->items[i].k != V_STRING)
			return cel_error(c, "join: the list has an item that is not a string");
		len += recv->v.list->items[i].v.s.n + sep_n;
	}
	out = cel_alloc(c->a, len + 1);
	if (out == NULL)
		return cel_error(c, "out of memory");
	len = 0;
	for (i = 0; i < recv->v.list->n; i++) {
		if (i > 0) {
			memcpy(out + len, sep, sep_n);
			len += sep_n;
		}
		memcpy(out + len, recv->v.list->items[i].v.s.p, recv->v.list->items[i].v.s.n);
		len += recv->v.list->items[i].v.s.n;
	}
	return v_str(V_STRING, out, len);
}

static Value
fn_substring(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	size_t total, a, b, oa, ob;

	(void) n;
	if (recv->k != V_STRING || args[0].k != V_INT || (na == 2 && args[1].k != V_INT))
		return cel_error(c, "no such overload: substring");
	total = utf8_len(recv->v.s.p, recv->v.s.n);
	if (args[0].v.i < 0 || (uint64_t) args[0].v.i > total)
		return cel_error(c, "substring: index out of range");
	a = (size_t) args[0].v.i;
	b = total;
	if (na == 2) {
		if (args[1].v.i < args[0].v.i || (uint64_t) args[1].v.i > total)
			return cel_error(c, "substring: index out of range");
		b = (size_t) args[1].v.i;
	}
	oa = utf8_offset(recv->v.s.p, recv->v.s.n, a);
	ob = utf8_offset(recv->v.s.p, recv->v.s.n, b);
	return v_str(V_STRING, recv->v.s.p + oa, ob - oa);
}

static Value
fn_index_of(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	int last = n->name[0] == 'l';
	size_t total, from = 0, i, found = (size_t) -1;
	size_t sn;

	if (recv->k != V_STRING || args[0].k != V_STRING || (na == 2 && args[1].k != V_INT))
		return cel_error(c, "no such overload: %s", n->name);
	total = utf8_len(recv->v.s.p, recv->v.s.n);
	if (na == 2) {
		if (args[1].v.i < 0 || (uint64_t) args[1].v.i > total)
			return cel_error(c, "%s: offset out of range", n->name);
		from = (size_t) args[1].v.i;
	}
	sn = args[0].v.s.n;
	for (i = utf8_offset(recv->v.s.p, recv->v.s.n, from); i + sn <= recv->v.s.n; i++) {
		if (((unsigned char) recv->v.s.p[i] & 0xc0) == 0x80)
			continue;
		if (sn == 0 || memcmp(recv->v.s.p + i, args[0].v.s.p, sn) == 0) {
			found = i;
			if (!last)
				break;
		}
	}
	if (found == (size_t) -1)
		return v_int(-1);
	return v_int((int64_t) utf8_len(recv->v.s.p, found));
}

static Value
fn_char_at(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	size_t total, a, oa, ob;

	(void) n; (void) na;
	if (recv->k != V_STRING || args[0].k != V_INT)
		return cel_error(c, "no such overload: charAt");
	total = utf8_len(recv->v.s.p, recv->v.s.n);
	if (args[0].v.i < 0 || (uint64_t) args[0].v.i > total)
		return cel_error(c, "charAt: index out of range");
	a = (size_t) args[0].v.i;
	oa = utf8_offset(recv->v.s.p, recv->v.s.n, a);
	ob = utf8_offset(recv->v.s.p, recv->v.s.n, a + 1);
	return v_str(V_STRING, recv->v.s.p + oa, ob - oa);
}

/* string.format(list): %s %d %f %e %x %X %o %b %c and %%, with a precision for %f and %e */
static Value
fn_format(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const char *f;
	size_t i, argi = 0;
	Sb b = { 0 };
	Value r;
	char *copy;

	(void) n; (void) na;
	if (recv->k != V_STRING || args[0].k != V_LIST)
		return cel_error(c, "no such overload: format");
	f = recv->v.s.p;
	for (i = 0; i < recv->v.s.n; i++) {
		char spec;
		int prec = -1;
		const Value *a;
		char tmp[128];

		if (f[i] != '%') {
			sb_put(&b, f + i, 1);
			continue;
		}
		i++;
		if (i >= recv->v.s.n) {
			free(b.p);
			return cel_error(c, "format: the string ends in `%%`");
		}
		if (f[i] == '%') {
			sb_puts(&b, "%");
			continue;
		}
		if (f[i] == '.') {
			prec = 0;
			i++;
			while (i < recv->v.s.n && f[i] >= '0' && f[i] <= '9')
				prec = prec * 10 + (f[i++] - '0');
		}
		if (i >= recv->v.s.n) {
			free(b.p);
			return cel_error(c, "format: a bad specifier");
		}
		spec = f[i];
		if (argi >= args[0].v.list->n) {
			free(b.p);
			return cel_error(c, "format: too few arguments");
		}
		a = &args[0].v.list->items[argi++];
		switch (spec) {
		case 's':
			value_text(&b, a, 0);
			break;
		case 'd':
			if (a->k == V_INT)
				snprintf(tmp, sizeof tmp, "%lld", (long long) a->v.i);
			else if (a->k == V_UINT)
				snprintf(tmp, sizeof tmp, "%llu", (unsigned long long) a->v.u);
			else {
				free(b.p);
				return cel_error(c, "format: %%d needs an int, not a %s", kind_name(a->k));
			}
			sb_puts(&b, tmp);
			break;
		case 'f':
		case 'e':
			if (a->k != V_DOUBLE && a->k != V_INT && a->k != V_UINT) {
				free(b.p);
				return cel_error(c, "format: %%%c needs a number, not a %s", spec, kind_name(a->k));
			}
			{
				double d = a->k == V_DOUBLE ? a->v.d : a->k == V_INT ? (double) a->v.i : (double) a->v.u;

				if (isnan(d))
					snprintf(tmp, sizeof tmp, "NaN");
				else if (isinf(d))
					snprintf(tmp, sizeof tmp, d > 0 ? "+Inf" : "-Inf");
				else
					snprintf(tmp, sizeof tmp, spec == 'f' ? "%.*f" : "%.*e", prec < 0 ? 6 : prec, d);
			}
			sb_puts(&b, tmp);
			break;
		case 'x':
		case 'X':
		case 'o':
		case 'b':
			if (a->k == V_INT || a->k == V_UINT) {
				uint64_t u = a->k == V_UINT ? a->v.u : (uint64_t) (a->v.i < 0 ? -a->v.i : a->v.i);

				if (a->k == V_INT && a->v.i < 0)
					sb_puts(&b, "-");
				if (spec == 'b') {
					int bit, started = 0;

					for (bit = 63; bit >= 0; bit--) {
						if ((u >> bit) & 1)
							started = 1;
						if (started || bit == 0)
							sb_puts(&b, ((u >> bit) & 1) ? "1" : "0");
					}
				} else {
					snprintf(tmp, sizeof tmp, spec == 'x' ? "%llx" : spec == 'X' ? "%llX" : "%llo",
						 (unsigned long long) u);
					sb_puts(&b, tmp);
				}
			} else if ((a->k == V_STRING || a->k == V_BYTES) && (spec == 'x' || spec == 'X')) {
				size_t k;

				for (k = 0; k < a->v.s.n; k++) {
					snprintf(tmp, sizeof tmp, spec == 'x' ? "%02x" : "%02X", (unsigned char) a->v.s.p[k]);
					sb_puts(&b, tmp);
				}
			} else {
				free(b.p);
				return cel_error(c, "format: %%%c does not take a %s", spec, kind_name(a->k));
			}
			break;
		default:
			free(b.p);
			return cel_error(c, "format: unknown specifier %%%c", spec);
		}
	}
	if (argi != args[0].v.list->n) {
		free(b.p);
		return cel_error(c, "format: too many arguments");
	}
	copy = cel_strndup(c->a, b.p != NULL ? b.p : "", b.n);
	r = copy != NULL ? v_str(V_STRING, copy, b.n) : cel_error(c, "out of memory");
	free(b.p);
	return r;
}

/* conversions: int(), uint(), double(), string(), bytes(), bool(), dyn(), duration(), timestamp() */

static Value
fn_int(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *x = &args[0];

	(void) n; (void) recv; (void) na;
	switch (x->k) {
	case V_INT: return *x;
	case V_UINT:
		return x->v.u > (uint64_t) INT64_MAX ? cel_error(c, "int out of range") : v_int((int64_t) x->v.u);
	case V_DOUBLE:
		if (isnan(x->v.d) || x->v.d >= 9223372036854775808.0 || x->v.d < -9223372036854775808.0)
			return cel_error(c, "int out of range");
		return v_int((int64_t) x->v.d);
	case V_STRING: {
		char *end, *tmp = cel_strndup(c->a, x->v.s.p, x->v.s.n);
		long long v;

		if (tmp == NULL || tmp[0] == 0)
			return cel_error(c, "invalid int");
		v = strtoll(tmp, &end, 10);
		if (*end != 0 || tmp[0] == ' ' || (v == LLONG_MAX && tmp[strlen(tmp) - 1] != '7') || strlen(tmp) != x->v.s.n)
			return cel_error(c, "invalid int");
		return v_int(v);
	}
	case V_TIMESTAMP: return v_int(x->v.t.sec);
	default: return cel_error(c, "no such overload: int(%s)", kind_name(x->k));
	}
}

static Value
fn_uint(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *x = &args[0];

	(void) n; (void) recv; (void) na;
	switch (x->k) {
	case V_UINT: return *x;
	case V_INT: return x->v.i < 0 ? cel_error(c, "uint out of range") : v_uint((uint64_t) x->v.i);
	case V_DOUBLE:
		if (isnan(x->v.d) || x->v.d >= 18446744073709551616.0 || x->v.d <= -1.0)
			return cel_error(c, "uint out of range");
		return v_uint((uint64_t) x->v.d);
	case V_STRING: {
		char *end, *tmp = cel_strndup(c->a, x->v.s.p, x->v.s.n);
		unsigned long long v;

		if (tmp == NULL || tmp[0] == 0 || tmp[0] == '-' || tmp[0] == '+' || tmp[0] == ' ')
			return cel_error(c, "invalid uint");
		v = strtoull(tmp, &end, 10);
		if (*end != 0 || strlen(tmp) != x->v.s.n)
			return cel_error(c, "invalid uint");
		return v_uint(v);
	}
	default: return cel_error(c, "no such overload: uint(%s)", kind_name(x->k));
	}
}

static Value
fn_double(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *x = &args[0];

	(void) n; (void) recv; (void) na;
	switch (x->k) {
	case V_DOUBLE: return *x;
	case V_INT: return v_double((double) x->v.i);
	case V_UINT: return v_double((double) x->v.u);
	case V_STRING: {
		char *end, *tmp = cel_strndup(c->a, x->v.s.p, x->v.s.n);
		double d;

		if (tmp == NULL || tmp[0] == 0 || tmp[0] == ' ')
			return cel_error(c, "invalid double");
		d = strtod(tmp, &end);
		if (*end != 0 || strlen(tmp) != x->v.s.n)
			return cel_error(c, "invalid double");
		return v_double(d);
	}
	default: return cel_error(c, "no such overload: double(%s)", kind_name(x->k));
	}
}

static Value
fn_string(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *x = &args[0];

	(void) n; (void) recv; (void) na;
	switch (x->k) {
	case V_NULL: case V_BOOL: case V_INT: case V_UINT: case V_DOUBLE: case V_STRING:
	case V_DURATION: case V_TIMESTAMP:
		return to_string_value(c, x);
	case V_BYTES:
		if (!protobuf_c_validate_is_utf8(x->v.s.p, x->v.s.n))
			return cel_error(c, "invalid UTF-8 in bytes, cannot convert to string");
		return v_str(V_STRING, x->v.s.p, x->v.s.n);
	default:
		return cel_error(c, "no such overload: string(%s)", kind_name(x->k));
	}
}

static Value
fn_bytes(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	(void) n; (void) recv; (void) na;
	if (args[0].k == V_BYTES)
		return args[0];
	if (args[0].k == V_STRING)
		return v_str(V_BYTES, args[0].v.s.p, args[0].v.s.n);
	return cel_error(c, "no such overload: bytes(%s)", kind_name(args[0].k));
}

static Value
fn_bool(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const Value *x = &args[0];
	static const char *const yes[] = { "1", "t", "T", "true", "TRUE", "True" };
	static const char *const no[] = { "0", "f", "F", "false", "FALSE", "False" };
	size_t i;

	(void) n; (void) recv; (void) na;
	if (x->k == V_BOOL)
		return *x;
	if (x->k == V_STRING) {
		for (i = 0; i < 6; i++) {
			if (strlen(yes[i]) == x->v.s.n && memcmp(yes[i], x->v.s.p, x->v.s.n) == 0)
				return v_bool(1);
			if (strlen(no[i]) == x->v.s.n && memcmp(no[i], x->v.s.p, x->v.s.n) == 0)
				return v_bool(0);
		}
		return cel_error(c, "invalid bool");
	}
	return cel_error(c, "no such overload: bool(%s)", kind_name(x->k));
}

static Value
fn_dyn(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	(void) c; (void) n; (void) recv; (void) na;
	return args[0];
}

static Value
fn_duration(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	int64_t s;
	int32_t ns;

	(void) n; (void) recv; (void) na;
	if (args[0].k == V_DURATION)
		return args[0];
	if (args[0].k != V_STRING)
		return cel_error(c, "no such overload: duration(%s)", kind_name(args[0].k));
	if (!parse_duration(args[0].v.s.p, args[0].v.s.n, &s, &ns))
		return cel_error(c, "invalid duration");
	return v_time(V_DURATION, s, ns);
}

static Value
fn_timestamp(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	int64_t s;
	int32_t ns;

	(void) n; (void) recv; (void) na;
	if (args[0].k == V_TIMESTAMP)
		return args[0];
	if (args[0].k == V_INT)
		return ts_from_ns(c, (__int128) args[0].v.i * NS);
	if (args[0].k != V_STRING)
		return cel_error(c, "no such overload: timestamp(%s)", kind_name(args[0].k));
	if (!parse_timestamp(args[0].v.s.p, args[0].v.s.n, &s, &ns))
		return cel_error(c, "invalid timestamp");
	return v_time(V_TIMESTAMP, s, ns);
}

/* the parts of times: getFullYear, getMonth (0 to 11), getDayOfMonth (0 based), getDayOfWeek (0 = Sunday),
 * getDayOfYear (0 based), getHours, getMinutes, getSeconds, getMilliseconds; durations have the last four, in total */
static Value
fn_time_part(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	const char *name = n->name + 3;		/* after "get" */

	(void) args; (void) na;
	if (recv->k == V_DURATION) {
		int64_t sec = recv->v.t.sec;
		int32_t ns = recv->v.t.nsec;

		if (strcmp(name, "Hours") == 0)
			return v_int(sec / 3600);
		if (strcmp(name, "Minutes") == 0)
			return v_int(sec / 60);
		if (strcmp(name, "Seconds") == 0)
			return v_int(sec);
		if (strcmp(name, "Milliseconds") == 0)
			return v_int(ns / 1000000);
		return cel_error(c, "no such overload: duration.%s", n->name);
	}
	if (recv->k == V_TIMESTAMP) {
		int64_t days = recv->v.t.sec / 86400, rem = recv->v.t.sec % 86400, y;
		unsigned m, d;

		if (rem < 0) {
			rem += 86400;
			days--;
		}
		civil_from_days(days, &y, &m, &d);
		if (strcmp(name, "FullYear") == 0)
			return v_int(y);
		if (strcmp(name, "Month") == 0)
			return v_int((int64_t) m - 1);
		if (strcmp(name, "DayOfMonth") == 0)
			return v_int((int64_t) d - 1);
		if (strcmp(name, "DayOfWeek") == 0)
			return v_int(((days % 7) + 11) % 7);	/* 1970-01-01 was a Thursday (4) */
		if (strcmp(name, "DayOfYear") == 0)
			return v_int(days - days_from_civil(y, 1, 1));
		if (strcmp(name, "Hours") == 0)
			return v_int(rem / 3600);
		if (strcmp(name, "Minutes") == 0)
			return v_int(rem % 3600 / 60);
		if (strcmp(name, "Seconds") == 0)
			return v_int(rem % 60);
		if (strcmp(name, "Milliseconds") == 0)
			return v_int(recv->v.t.nsec / 1000000);
	}
	return cel_error(c, "no such overload: %s", n->name);
}

static Value
fn_unique(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	size_t i, j;

	(void) n; (void) args; (void) na;
	if (recv->k != V_LIST)
		return cel_error(c, "no such overload: unique");
	for (i = 0; i < recv->v.list->n; i++)
		for (j = i + 1; j < recv->v.list->n; j++)
			if (values_equal(&recv->v.list->items[i], &recv->v.list->items[j]))
				return v_bool(0);
	return v_bool(1);
}

static Value
fn_is_nan_inf(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	(void) args; (void) na;
	if (recv->k != V_DOUBLE)
		return cel_error(c, "no such overload: %s", n->name);
	return v_bool(n->name[2] == 'N' ? isnan(recv->v.d) : isinf(recv->v.d));
}

/* the functions of protovalidate for strings: isEmail(), isHostname(), isIp([version]), isIpPrefix([version], [strict]),
 * isUri(), isUriRef(), isHostAndPort(port_required) */
static Value
fn_format_check(CelCtx *c, const Node *n, const Value *recv, const Value *args, size_t na)
{
	char *s;
	const char *name = n->name;

	if (recv->k != V_STRING)
		return cel_error(c, "no such overload: %s", name);
	if (memchr(recv->v.s.p, 0, recv->v.s.n) != NULL)
		return v_bool(0);		/* a C string cannot say: none of the formats has a NUL */
	s = cel_strndup(c->a, recv->v.s.p, recv->v.s.n);
	if (s == NULL)
		return cel_error(c, "out of memory");
	if (strcmp(name, "isEmail") == 0)
		return v_bool(protobuf_c_validate_is_email(s));
	if (strcmp(name, "isHostname") == 0)
		return v_bool(protobuf_c_validate_is_hostname(s));
	if (strcmp(name, "isUri") == 0)
		return v_bool(protobuf_c_validate_is_uri(s));
	if (strcmp(name, "isUriRef") == 0)
		return v_bool(protobuf_c_validate_is_uri_ref(s));
	if (strcmp(name, "isHostAndPort") == 0) {
		if (args[0].k != V_BOOL)
			return cel_error(c, "no such overload: isHostAndPort");
		return v_bool(protobuf_c_validate_is_host_and_port(s, args[0].v.b));
	}
	if (strcmp(name, "isIp") == 0) {
		if (na == 1 && args[0].k != V_INT)
			return cel_error(c, "no such overload: isIp");
		return v_bool(protobuf_c_validate_is_ip(s, na == 1 && args[0].v.i >= 0 && args[0].v.i <= 6 && args[0].v.i != 5 ? (int) args[0].v.i : na == 1 ? -1 : 0));
	}
	/* isIpPrefix: ([version] [, strict]) */
	{
		int version = 0, strict = 0;
		size_t k = 0;

		if (na >= 1 && args[0].k == V_INT) {
			version = args[0].v.i >= 0 && args[0].v.i <= 6 && args[0].v.i != 5 ? (int) args[0].v.i : -1;
			k = 1;
		}
		if (na > k) {
			if (args[k].k != V_BOOL || na > k + 1)
				return cel_error(c, "no such overload: isIpPrefix");
			strict = args[k].v.b;
		}
		return v_bool(protobuf_c_validate_is_ip_prefix(s, version, strict));
	}
}

typedef struct {
	const char *name;
	int method;			/* 1: a method (a.f()), 0: a function (f(a)), 2: both */
	int min_args, max_args;		/* not counting the receiver */
	Fn fn;
} FnEntry;

static const FnEntry functions[] = {
	{ "size", 2, 0, 1, fn_size },
	{ "startsWith", 1, 1, 1, fn_starts_ends_contains },
	{ "endsWith", 1, 1, 1, fn_starts_ends_contains },
	{ "contains", 1, 1, 1, fn_starts_ends_contains },
	{ "matches", 2, 1, 2, fn_matches },
	{ "lowerAscii", 1, 0, 0, fn_case },
	{ "upperAscii", 1, 0, 0, fn_case },
	{ "trim", 1, 0, 0, fn_trim },
	{ "replace", 1, 2, 3, fn_replace },
	{ "split", 1, 1, 2, fn_split },
	{ "join", 1, 0, 1, fn_join },
	{ "substring", 1, 1, 2, fn_substring },
	{ "indexOf", 1, 1, 2, fn_index_of },
	{ "lastIndexOf", 1, 1, 2, fn_index_of },
	{ "charAt", 1, 1, 1, fn_char_at },
	{ "format", 1, 1, 1, fn_format },
	{ "int", 0, 1, 1, fn_int },
	{ "uint", 0, 1, 1, fn_uint },
	{ "double", 0, 1, 1, fn_double },
	{ "string", 0, 1, 1, fn_string },
	{ "bytes", 0, 1, 1, fn_bytes },
	{ "bool", 0, 1, 1, fn_bool },
	{ "dyn", 0, 1, 1, fn_dyn },
	{ "duration", 0, 1, 1, fn_duration },
	{ "timestamp", 0, 1, 1, fn_timestamp },
	{ "getFullYear", 1, 0, 1, fn_time_part },
	{ "getMonth", 1, 0, 1, fn_time_part },
	{ "getDayOfMonth", 1, 0, 1, fn_time_part },
	{ "getDayOfWeek", 1, 0, 1, fn_time_part },
	{ "getDayOfYear", 1, 0, 1, fn_time_part },
	{ "getHours", 1, 0, 1, fn_time_part },
	{ "getMinutes", 1, 0, 1, fn_time_part },
	{ "getSeconds", 1, 0, 1, fn_time_part },
	{ "getMilliseconds", 1, 0, 1, fn_time_part },
	{ "unique", 1, 0, 0, fn_unique },
	{ "isNan", 1, 0, 0, fn_is_nan_inf },
	{ "isInf", 1, 0, 0, fn_is_nan_inf },
	{ "isEmail", 1, 0, 0, fn_format_check },
	{ "isHostname", 1, 0, 0, fn_format_check },
	{ "isIp", 1, 0, 1, fn_format_check },
	{ "isIpPrefix", 1, 0, 2, fn_format_check },
	{ "isUri", 1, 0, 0, fn_format_check },
	{ "isUriRef", 1, 0, 0, fn_format_check },
	{ "isHostAndPort", 1, 1, 1, fn_format_check }
};

static Value
call_function(CelCtx *c, const Node *n)
{
	const FnEntry *e = NULL;
	Value recv, argv[4];
	size_t i;
	int is_method = n->target != NULL;

	for (i = 0; i < sizeof functions / sizeof functions[0]; i++)
		if (strcmp(functions[i].name, n->name) == 0 && (functions[i].method == 2 ||
								functions[i].method == (is_method ? 1 : 0))) {
			e = &functions[i];
			break;
		}
	/* size(x) as a function takes its one argument as the receiver's */
	if (e == NULL && !is_method && strcmp(n->name, "matches") == 0)
		e = &functions[4];
	if (e == NULL)
		return cel_error(c, "undeclared reference to '%s' (in container '')", n->name);
	if (n->n_args > 4)
		return cel_error(c, "too many arguments to %s", n->name);
	{
		size_t min = e->min_args, max = e->max_args;

		if (e->method == 2 && !is_method) {		/* size(x), matches(x, re): the receiver is an argument */
			min++;
			max++;
		}
		if (n->n_args < min || n->n_args > max)
			return cel_error(c, "no such overload: %s with %zu arguments", n->name, n->n_args);
	}
	if (is_method) {
		recv = cel_eval(c, n->target);
		if (IS_ERR(recv))
			return recv;
	}
	for (i = 0; i < n->n_args; i++) {
		argv[i] = cel_eval(c, n->args[i]);
		if (IS_ERR(argv[i]))
			return argv[i];
	}
	return e->fn(c, n, is_method ? &recv : NULL, argv, n->n_args);
}

/* ------------------------------------------------------------------ */
/* the walk */

static const Value *
lookup(CelCtx *c, const char *name)
{
	const CelVar *v;

	for (v = c->vars; v != NULL; v = v->up)
		if (strcmp(v->name, name) == 0)
			return &v->v;
	for (v = c->globals; v != NULL && v->name != NULL; v++)
		if (strcmp(v->name, name) == 0)
			return &v->v;
	return NULL;
}

static Value
eval_select(CelCtx *c, const Node *n)
{
	Value t = cel_eval(c, n->target);

	if (IS_ERR(t))
		return t;
	if (t.k == V_MESSAGE)
		return cel_message_select(c, t.v.msg, n->name, n->test_only);
	if (t.k == V_MAP) {
		Value key = v_str(V_STRING, n->name, strlen(n->name));
		const Value *r = map_find(t.v.map, &key);

		if (n->test_only)
			return v_bool(r != NULL);
		return r != NULL ? *r : cel_error(c, "no such key: %s", n->name);
	}
	return cel_error(c, "type '%s' does not support field selection", kind_name(t.k));
}

static Value
eval_index(CelCtx *c, const Node *n)
{
	Value t = cel_eval(c, n->target), k;

	if (IS_ERR(t))
		return t;
	k = cel_eval(c, n->args[0]);
	if (IS_ERR(k))
		return k;
	if (t.k == V_LIST) {
		int64_t i;

		if (k.k == V_INT)
			i = k.v.i;
		else if (k.k == V_UINT && k.v.u <= (uint64_t) INT64_MAX)
			i = (int64_t) k.v.u;
		else if (k.k == V_DOUBLE && k.v.d == floor(k.v.d) && fabs(k.v.d) < 9.2e18)
			i = (int64_t) k.v.d;
		else
			return cel_error(c, "no such overload: list index of %s", kind_name(k.k));
		if (i < 0 || (uint64_t) i >= t.v.list->n)
			return cel_error(c, "index out of bounds: %lld", (long long) i);
		return t.v.list->items[i];
	}
	if (t.k == V_MAP) {
		const Value *r = map_find(t.v.map, &k);

		return r != NULL ? *r : cel_error(c, "no such key");
	}
	return cel_error(c, "type '%s' does not support indexing", kind_name(t.k));
}

/* && and ||: an error is absorbed by a value that decides the result, from either side */
static Value
eval_logic(CelCtx *c, const Node *n)
{
	int is_and = n->op == OP_AND;
	Value a = cel_eval(c, n->args[0]), b;

	if (!IS_ERR(a)) {
		if (a.k != V_BOOL)
			return no_overload(c, is_and ? "&&" : "||", &a, NULL);
		if (a.v.b != is_and)		/* false && x, true || x */
			return a;
	}
	b = cel_eval(c, n->args[1]);
	if (!IS_ERR(b)) {
		if (b.k != V_BOOL)
			return no_overload(c, is_and ? "&&" : "||", &b, NULL);
		if (b.v.b != is_and)
			return b;
	}
	if (IS_ERR(a))
		return a;
	if (IS_ERR(b))
		return b;
	return v_bool(is_and);		/* true && true, false || false */
}

static Value
eval_binary(CelCtx *c, const Node *n)
{
	Value a, b;

	if (n->op == OP_AND || n->op == OP_OR)
		return eval_logic(c, n);
	a = cel_eval(c, n->args[0]);
	if (IS_ERR(a))
		return a;
	b = cel_eval(c, n->args[1]);
	if (IS_ERR(b))
		return b;
	switch (n->op) {
	case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD:
		return arith(c, n->op, &a, &b);
	case OP_LT: case OP_LE: case OP_GT: case OP_GE:
		return compare(c, n->op, &a, &b);
	case OP_EQ:
		return v_bool(values_equal(&a, &b));
	case OP_NE:
		return v_bool(!values_equal(&a, &b));
	default:			/* in */
		if (b.k == V_LIST)
			return v_bool(list_has(b.v.list, &a));
		if (b.k == V_MAP)
			return v_bool(map_find(b.v.map, &a) != NULL);
		return no_overload(c, "in", &a, &b);
	}
}

static Value
eval_macro(CelCtx *c, const Node *n)
{
	Value range = cel_eval(c, n->target), out;
	size_t count, i, hits = 0, kept = 0;
	int saw_error = 0, decided = 0;
	Value first_err;
	CelVar var;
	Value *results = NULL;

	if (IS_ERR(range))
		return range;
	if (range.k != V_LIST && range.k != V_MAP)
		return cel_error(c, "expression of type '%s' cannot be range of a comprehension", kind_name(range.k));
	count = range.k == V_LIST ? range.v.list->n : range.v.map->n;
	if (n->macro == M_MAP || n->macro == M_FILTER) {
		results = cel_alloc(c->a, (count ? count : 1) * sizeof(Value));
		if (results == NULL)
			return cel_error(c, "out of memory");
	}
	var.name = n->name;
	var.up = c->vars;
	c->vars = &var;
	memset(&first_err, 0, sizeof first_err);
	for (i = 0; i < count && !decided; i++) {
		Value r, item = range.k == V_LIST ? range.v.list->items[i] : range.v.map->keys[i];

		var.v = item;
		if (n->macro == M_MAP) {
			if (n->n_args == 2) {		/* map(x, filter, expr) */
				Value f = cel_eval(c, n->args[0]);

				if (IS_ERR(f)) {
					c->vars = var.up;
					return f;
				}
				if (f.k != V_BOOL) {
					c->vars = var.up;
					return cel_error(c, "no such overload: filter of map() is not a bool");
				}
				if (!f.v.b)
					continue;
			}
			r = cel_eval(c, n->args[n->n_args - 1]);
			if (IS_ERR(r)) {
				c->vars = var.up;
				return r;
			}
			results[kept++] = r;
			continue;
		}
		r = cel_eval(c, n->args[0]);
		if (!IS_ERR(r) && r.k != V_BOOL)
			r = cel_error(c, "no such overload: the predicate of %s() is not a bool", n->name);
		if (n->macro == M_FILTER) {
			if (IS_ERR(r)) {
				c->vars = var.up;
				return r;
			}
			if (r.v.b)
				results[kept++] = item;
			continue;
		}
		if (IS_ERR(r)) {
			if (!saw_error)
				first_err = r;
			saw_error = 1;
			continue;
		}
		switch (n->macro) {
		case M_ALL:
			if (!r.v.b)
				decided = 1;
			break;
		case M_EXISTS:
			if (r.v.b)
				decided = 1;
			break;
		default:			/* exists_one */
			if (r.v.b && ++hits > 1)
				decided = 1;
			break;
		}
	}
	c->vars = var.up;
	switch (n->macro) {
	case M_ALL:
		if (decided)
			return v_bool(0);
		return saw_error ? first_err : v_bool(1);
	case M_EXISTS:
		if (decided)
			return v_bool(1);
		return saw_error ? first_err : v_bool(0);
	case M_EXISTS_ONE:
		if (saw_error)
			return first_err;
		return v_bool(hits == 1);
	default:
		out = v_list(c, kept);
		if (!IS_ERR(out) && kept > 0)
			memcpy(out.v.list->items, results, kept * sizeof(Value));
		return out;
	}
}

Value
cel_eval(CelCtx *c, const Node *n)
{
	Value r;
	size_t i;

	if (c->depth > MAX_EVAL_DEPTH)
		return cel_error(c, "the expression is nested too deeply");
	c->depth++;
	switch (n->kind) {
	case N_CONST:
		r = n->value;
		break;
	case N_IDENT: {
		const Value *v = lookup(c, n->name);

		r = v != NULL ? *v : cel_error(c, "undeclared reference to '%s' (in container '')", n->name);
		break;
	}
	case N_SELECT:
		r = eval_select(c, n);
		break;
	case N_INDEX:
		r = eval_index(c, n);
		break;
	case N_CALL:
		r = call_function(c, n);
		break;
	case N_UNARY: {
		Value a = cel_eval(c, n->args[0]);

		if (IS_ERR(a)) {
			r = a;
		} else if (n->op == OP_NOT) {
			r = a.k == V_BOOL ? v_bool(!a.v.b) : no_overload(c, "!", &a, NULL);
		} else if (a.k == V_INT) {
			r = a.v.i == INT64_MIN ? cel_error(c, "integer overflow") : v_int(-a.v.i);
		} else if (a.k == V_DOUBLE) {
			r = v_double(-a.v.d);
		} else if (a.k == V_DURATION) {
			r = dur_from_ns(c, -time_ns(&a));
		} else {
			r = no_overload(c, "-", &a, NULL);
		}
		break;
	}
	case N_BINARY:
		r = eval_binary(c, n);
		break;
	case N_TERNARY: {
		Value cond = cel_eval(c, n->args[0]);

		if (IS_ERR(cond))
			r = cond;
		else if (cond.k != V_BOOL)
			r = no_overload(c, "?:", &cond, NULL);
		else
			r = cel_eval(c, n->args[cond.v.b ? 1 : 2]);
		break;
	}
	case N_LIST:
		r = v_list(c, n->n_args);
		for (i = 0; !IS_ERR(r) && i < n->n_args; i++) {
			r.v.list->items[i] = cel_eval(c, n->args[i]);
			if (IS_ERR(r.v.list->items[i]))
				r = r.v.list->items[i];
		}
		break;
	case N_MAP:
		r = v_map(c, n->n_args / 2);
		for (i = 0; !IS_ERR(r) && i < n->n_args / 2; i++) {
			Value k = cel_eval(c, n->args[2 * i]), v;

			if (IS_ERR(k)) {
				r = k;
				break;
			}
			if (map_find(r.v.map, &k) != NULL && i > 0) {
				size_t j;
				int dup = 0;

				for (j = 0; j < i; j++)
					if (values_equal(&r.v.map->keys[j], &k))
						dup = 1;
				if (dup) {
					r = cel_error(c, "duplicate map key");
					break;
				}
			}
			v = cel_eval(c, n->args[2 * i + 1]);
			if (IS_ERR(v)) {
				r = v;
				break;
			}
			r.v.map->keys[i] = k;
			r.v.map->values[i] = v;
		}
		break;
	case N_MACRO:
		r = eval_macro(c, n);
		break;
	default:
		r = cel_error(c, "internal error");
		break;
	}
	c->depth--;
	return r;
}

/* ------------------------------------------------------------------ */
/* for tests */

char *
protobuf_c_cel_eval_to_string(const ProtobufCCelProgram *program)
{
	CelArena a = { 0 };
	CelCtx c;
	CelVar globals[2];
	Value r;
	char *s;
	struct timespec ts;

	memset(&c, 0, sizeof c);
	memset(globals, 0, sizeof globals);
	clock_gettime(CLOCK_REALTIME, &ts);
	globals[0].name = "now";
	globals[0].v = v_time(V_TIMESTAMP, ts.tv_sec, (int32_t) ts.tv_nsec);
	c.a = &a;
	c.globals = globals;
	r = cel_eval(&c, program->root);
	s = cel_value_debug(&r);
	cel_arena_free(&a);
	return s;
}

static Value
ctx_message(CelCtx *c, const ProtobufCMessage *m)
{
	return cel_message_to_value(c, m);
}

char *
protobuf_c_cel_eval_message_to_string(const ProtobufCCelProgram *program, const ProtobufCMessage *message)
{
	CelArena a = { 0 };
	CelCtx c;
	CelVar globals[3];
	Value r;
	char *s;
	struct timespec ts;

	memset(&c, 0, sizeof c);
	memset(globals, 0, sizeof globals);
	clock_gettime(CLOCK_REALTIME, &ts);
	c.a = &a;
	c.globals = globals;
	globals[0].name = "now";
	globals[0].v = v_time(V_TIMESTAMP, ts.tv_sec, (int32_t) ts.tv_nsec);
	globals[1].name = "this";
	globals[1].v = ctx_message(&c, message);
	r = cel_eval(&c, program->root);
	s = cel_value_debug(&r);
	cel_arena_free(&a);
	return s;
}
