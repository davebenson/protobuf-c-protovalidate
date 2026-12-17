# protoc-gen-c-protovalidate

A protoc plugin that turns the rules of [protovalidate](https://github.com/bufbuild/protovalidate)
(`buf.validate`) into C. For each message type of a `.proto` file that has rules (or
has a message in it that does) it writes

```c
int foo__bar__validate(const Foo__Bar *message, ProtobufCValidation *v);
```

into `foo.protovalidate.pb-c.[ch]`, next to protoc-gen-c's `foo.pb-c.[ch]`, plus a table,
`foo__validators[]` / `foo__n_validators`, to find a message type's validator by its
descriptor (`protobuf_c_validator_find`). The checks are plain C compiled in: no
interpreter, no allocation unless something is violated.

The runtime half (`ProtobufCValidation`, the violations, field paths, helpers) is
`<protobuf-c-protovalidate/protobuf-c-protovalidate.h>`, the library `libprotobuf-c-protovalidate` (it needs only
protobuf-c; protobuf-c-grpc plugs the generated validators into a gRPC server).

## Use

```proto
import "buf/validate/validate.proto";

message Person {
  string name = 1 [(buf.validate.field).string = {min_len: 2, max_len: 10}];
  int32  age  = 2 [(buf.validate.field).int32 = {gte: 0, lte: 150}];
  repeated string tags = 3 [(buf.validate.field).repeated = {max_items: 3, unique: true}];
}
```

```sh
protoc --c_out=. --c-protovalidate_out=. -I. -I<share>/protobuf-c-protovalidate/proto person.proto
```

```c
ProtobufCValidation *v = protobuf_c_validation_new(0);   /* or PROTOBUF_C_VALIDATION_FAIL_FAST */
if (foo__person__validate(&person, v) != 0)
        puts(protobuf_c_validation_to_string(v));         /* "age: must be ... (int32.gte_lte)" */
```

A violation has the path of the field (`addresses[1].zip`, `limits["b"]`, also in parts:
`path[]`), the rule id (`string.min_len`, `int32.gt_lt`, `required`, ... as in
protovalidate), the path of the rule in the field's rules (`rule_path`: `int32.gt`,
`repeated.items.string.min_len`, `map.keys.string.min_len`) and a message. Map-key
violations are marked `for_key`. Rules of the wrapper types (`google.protobuf.Int32Value`...)
apply to their `value`.

## In a gRPC server or client

[protobuf-c-grpc](https://github.com/davebenson/protobuf-c-grpc) uses this library, if it finds it: its
`libprotobuf-c-grpc-protovalidate` (`<protobuf-c-grpc/protobuf-c-grpc-protovalidate.h>`) makes a validator factory
for a server or a client from the `<file>__validators` tables that this plugin generates, and refuses a request
that breaks a rule with `INVALID_ARGUMENT` before the handler.

Plugin parameters (`--c-protovalidate_out=skip_cel,...:dir`, comma separated):

| parameter | meaning |
|---|---|
| `skip_cel` | ignore `cel` / `cel_expression` and predefined rules (otherwise they are generated) |
| `validated=a.proto;b.proto` | files whose validators come from another run, to descend into their messages |
| `broken_as_errors` | a message whose rules are wrong gets a validator that reports `!rules` (an error of the schema), instead of stopping the run; for the conformance executor |

A rule that cannot be honoured (an expression that is not CEL, a `pattern` that does not compile) is an error by default, so that nothing is silently
unchecked.

## What is supported (phase 1)

* presence as protoc-gen-c lays it out: proto2, proto3 (`optional` too), editions 2023
  (`field_presence`), oneofs; `required`, `ignore` (`IF_ZERO_VALUE`, `ALWAYS`)
* all integer types, `float`, `double` (`const`, `lt/lte/gt/gte` incl. reversed
  "exclusive" ranges, `in`, `not_in`, `finite`; NaN fails ranges)
* `bool.const`; `enum` (`const`, `defined_only`, `in`, `not_in`)
* `string` (`const`, `len`, `min_len`, `max_len`, `*_bytes`, `prefix`, `suffix`,
  `contains`, `not_contains`, `in`, `not_in`) and `bytes` (the same, without chars)
* `pattern` of `string` and `bytes` (PCRE2, optional: see the README of the package)
* the well-known formats of `string` (`email`, `hostname`, `ip`, `ipv4`, `ipv6`, `uri`, `uri_ref`, `address`,
  `uuid`, `tuuid`, `ulid`, `ip_prefix`, `ip_with_prefixlen` and their v4/v6 forms, `host_and_port`,
  `protobuf_fqn`, `protobuf_dot_fqn`, `well_known_regex`) and of `bytes` (`ip`, `ipv4`, `ipv6`, `uuid`)
* `repeated` (`min_items`, `max_items`, `unique`, `items`), `map` (`min_pairs`,
  `max_pairs`, `keys`, `values`)
* `Duration` and `Timestamp` (`const`, ranges, `in`, `not_in`; `lt_now`, `gt_now`, `within` read the system clock,
  or `protobuf_c_validate_set_now()`), `Any` (`in`, `not_in`) and `FieldMask` (`const`, `in`, `not_in`)
* nested messages are validated (with the path), `(buf.validate.oneof).required`,
  `(buf.validate.message).oneof`

* CEL: `cel` and `cel_expression` (of messages, fields, items, keys and values) and predefined rules: see
  [../cel/README.md](../cel/README.md)

Not yet: the `c_package` file option.

## Conformance

`conformance/` runs protovalidate's own test suite (2888 cases) against the generated
code: see [conformance/README.md](../conformance/README.md).

Needs protobuf-c 1.5.3 (the plugin and `validate.proto` use features/proto3 optional).
