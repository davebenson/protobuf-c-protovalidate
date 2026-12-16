# protobuf-c-protovalidate

The rules of [protovalidate](https://github.com/bufbuild/protovalidate) (`buf.validate`) for
[protobuf-c](https://github.com/protobuf-c/protobuf-c): write the rules in your `.proto` files, and get
C functions that check your messages against them.

```proto
message Person {
  string name = 1 [(buf.validate.field).string = {min_len: 2, max_len: 10}];
  int32  age  = 2 [(buf.validate.field).int32 = {gte: 0, lte: 150}];
}
```

```c
ProtobufCValidation *v = protobuf_c_validation_new(0);
if (person__validate(&person, v) != 0)
        fputs(protobuf_c_validation_to_string(v), stderr);   /* "age: must be ... (int32.gte_lte)" */
```

What is here:

| | |
|---|---|
| `protoc-gen-c-validate` | the protoc plugin: for each message with rules, `int pkg__msg__validate(const T *, ProtobufCValidation *)`. No interpreter; the checks are plain C. [validate/README.md](validate/README.md) |
| `libprotobuf-c-validate` | the runtime of the generated code (violations, field paths, helpers). Needs only protobuf-c |
| `libprotobuf-c-grpc-validate` | validators for a [protobuf-c-grpc](https://github.com/davebenson/protobuf-c-grpc) server or client, through its validator hook: refuse a bad request with `INVALID_ARGUMENT` before the handler, and, if asked, check responses and a client's own messages |
| `conformance/` | an executor for protovalidate's conformance suite. [conformance/README.md](conformance/README.md) |

## Status

The standard rules of protovalidate are done for numbers, `bool`, `bytes`, `enum`, `string`, `repeated`,
`map`, `oneof`, `required`, `ignore`, nested messages and the wrapper types, in proto2, proto3 and editions;
and the string and bytes formats (`email`, `hostname`, `ip`, `ipv4`, `ipv6`, the prefix rules, `uri`,
`uri_ref`, `address`, `host_and_port`, `uuid`, `tuuid`, `ulid`, `protobuf_fqn`, `well_known_regex`, and
`bytes.ip`, `ipv4`, `ipv6`, `uuid`), and the rules of `Duration`, `Timestamp` (including `lt_now`, `gt_now` and
`within`), `Any` and `FieldMask`. The formats are written as code, not regular expressions, and are tested
with the 636 cases of protovalidate's own library tests (`t/validate/format-cases.h`, made by
`tools/gen-format-cases.py`).

`pattern` is checked by PCRE2 (optional: without it a `pattern` rule is an error of the check, not a
violation), compiled once and kept, with RE2's choices (UTF-8, `$` only at the end of the text, `\d \w \s` of
ASCII) and a limit on how long a match may take. A pattern that does not compile is an error when the code is
generated.

CEL: the `cel` and `cel_expression` rules of messages and fields (and of the items, keys and values of
lists and maps) and predefined rules (extensions of the rule messages) are done, by an interpreter in the runtime
library ([cel/README.md](cel/README.md)): the plugin checks that an expression parses when it generates the
code, and the generated code runs it. `skip_cel` ignores such rules. A CEL expression is not type-checked
when the code is generated, as cel-go does it: a type error is found when the rule first meets a value.

Conformance: 2846 of 2888 cases pass, and the 42 that do not are messages that protobuf-c cannot
represent: **groups and delimited encoding** (`features.message_encoding = DELIMITED`: 39 cases), and strings
with a NUL byte (a `char *` has no length: 3 cases). The suite will therefore
never pass in full; `conformance/classify.py` sorts the failures by cause and fails if one has no known cause.

## Build

Needs protobuf-c (1.5.3 for the plugin), and, for the gRPC validators, protobuf-c-grpc.

```sh
cmake -S . -B build && cmake --build build && ctest --test-dir build
# or
autoreconf -i && ./configure && make && make check
```

The tests need `protoc` and `protoc-gen-c`; those of the gRPC validators also `protoc-gen-c-svc` (from
protobuf-c-grpc). The conformance test needs a checkout of protovalidate and Go:
`cmake -DPROTOVALIDATE_DIR=/path/to/protovalidate ...`.

On macOS the programs that protoc starts (the plugin, the executor) do not get `DYLD_*` variables: link
with an rpath to protobuf-c's directory (`LDFLAGS=-Wl,-rpath,...`).

## Using it

1. `import "buf/validate/validate.proto";` (installed in `share/protobuf-c-protovalidate/proto`) and write the rules.
2. `protoc --c_out=. --c-validate_out=. -I. -I<share>/protobuf-c-protovalidate/proto your.proto`
3. Call `pkg__msg__validate()`, or give the generated `<file>__validators` tables to
   `protobuf_c_grpc_validate_factory_new()` and the factory to a server's `validator_factories`
   ([protobuf-c-grpc-validate.h](protobuf-c-validate/protobuf-c-grpc-validate.h)).

## Layout

```
validate/            the plugin, validate.proto and the .proto files it needs, with their generated C
protobuf-c-validate/ the runtime, and the gRPC validator factory
conformance/         the conformance executor and its runner
t/                   tests (t/validate/), with the test helpers copied from protobuf-c-grpc
```
