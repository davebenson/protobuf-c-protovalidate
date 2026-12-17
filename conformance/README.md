# protovalidate conformance

protovalidate's [conformance harness](https://github.com/bufbuild/protovalidate/tree/main/tools/protovalidate-conformance)
sends an executor test cases (messages and what validating them should say) and compares
what comes back, down to the numbers and types in the paths of the field and of the rule.
This directory is the executor for `protoc-gen-c-protovalidate`.

```sh
git clone https://github.com/bufbuild/protovalidate
conformance/run.sh protovalidate /tmp/conformance      # needs Go, protoc, protoc-gen-c 1.5.3
# or, with CMake:  cmake -DPROTOVALIDATE_DIR=$PWD/protovalidate ... && ctest -R conformance
```

`run.sh` builds the harness, generates C and validators (`broken_as_errors`)
for all the case protos, builds `executor.c` with them (`gen-table.sh` makes the table of their
descriptors and validators; the executor is not generic: it finds a case's type in that table, unpacks
it, and calls the generated validator), runs the harness, and sorts the failures by cause
(`classify.py`). It fails if a failure has no known cause.

## State

2846 of 2888 pass. The 42 that do not are all of what protobuf-c cannot represent:

| failures | cause |
|---:|---|
| 39 | groups or delimited encoding (`features.message_encoding = DELIMITED`): `strip-unsupported.py` removes those messages from the case protos, and the cases of them have no type to run on |
| 3 | a string with a NUL byte: protobuf-c's strings are `char *`, with no length |

Everything else passes: the standard rules, the formats and `pattern`, the well-known types, `custom_rules`, `predefined_rules`
and the 636 cases of the library functions (`is_email`, `is_uri`...) that run as CEL. `classify.py` fails if a failure
has any other cause.

What it found in the generator: the `rule` path of a violation (`int32.gt` for `gt_lt`, `map.keys...`,
`repeated.items...`, `cel[0]`, `int32.[pkg.extension]`), which fields count as set (a proto2 string with a default),
`required` on a zero value hiding the field's other rules, `ignore` on items, keys and values, fields of a
message-level `oneof` ignored when zero, wrappers, rules across files, and (for CEL) the rules of items, keys and
values.
