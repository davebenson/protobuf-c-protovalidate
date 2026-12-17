# CEL in libprotobuf-c-protovalidate

An interpreter of [CEL](https://cel.dev), the Common Expression Language, for the `cel` and `cel_expression`
rules of protovalidate and for predefined rules. Header: `<protobuf-c-protovalidate/cel.h>`.

The generated code holds each rule as a static `ProtobufCCelRule` (id, message, expression); the expression is parsed
the first time the rule runs (by whichever thread comes first) and kept, and evaluating it is a walk of its tree
with `this` bound to the message, the field's value, or an item, key or value. The plugin parses the same
expressions when it generates the code, so one that is not CEL is an error then.

## What it has

* The grammar of CEL: every literal (int, uint with `u`, double, strings and bytes with their escapes, raw
  `r'..'` and triple-quoted ones, `true`, `false`, `null`), lists and maps, the operators with their precedence
  (`?:`, `||`, `&&`, `< <= > >= == != in`, `+ - * / %`, `! -`), member access, indexing, calls and methods,
  `has()` and the macros `all`, `exists`, `exists_one`, `map` (also with a filter) and `filter`.
* The semantics: `int`, `uint` and `double` with overflow checks, and comparison across the three; errors that are
  values, absorbed by `false && error` and `true || error`; `?:` and the macros stop as CEL's do; strings by code
  points; durations and timestamps.
* Messages of protobuf-c, read through their descriptors: every kind of field, enums as ints, lists and maps,
  `has()` by the presence rules of proto2, proto3 and editions, `Duration` and `Timestamp` as such, the
  wrappers as what they wrap.
* A library: `size`, `startsWith`, `endsWith`, `contains`, `matches` (PCRE2: see below), `lowerAscii`,
  `upperAscii`, `trim`, `replace`, `split`, `join`, `substring`, `indexOf`, `lastIndexOf`, `charAt`, `format`
  (`%s %d %f %e %x %X %o %b`), the conversions `int`, `uint`, `double`, `string`, `bytes`, `bool`, `dyn`,
  `duration`, `timestamp`, the parts of times (`getFullYear`...), `unique`, `isNan`, `isInf`, and protovalidate's
  `isEmail`, `isHostname`, `isIp`, `isIpPrefix`, `isUri`, `isUriRef`, `isHostAndPort`.
* Variables: `this`, `now`, and, for a predefined rule, `rule` (the value that the field gave the extension).

## What it does not

* **No static type checking.** cel-go checks an expression against the types of the message when it is compiled;
  here a type error is an error of the evaluation, found when the rule first meets a value of the wrong type.
  (A rule whose expression gives, say, an int is an error of the check, as it is there; but it is found at run time.)
* Not in the language: message construction (`Foo{a: 1}`), the optional syntax (`a?.b`), the `type()` function and the
  type identifiers, time zones in the parts of times (UTC only), `Any`, `Struct` and `Value` as CEL's types.
* The `rules` variable of predefined rules (the whole rule message), and the extension libraries of cel-go beyond
  the ones listed.
* No limit of cost, but one of nesting (200 deep in a parse, 400 in an evaluation), and `matches` gives up on a
  match that takes too long (a limit on PCRE2's backtracking).

`matches` needs PCRE2 (the library is built with it if it is found). RE2's syntax and PCRE2's are close enough for what
people write, with RE2's choices of UTF-8, `$` at the very end of the text only, and ASCII `\d \w \s`.

## Tests

`t/cel/parse-test.c` (the grammar and what is not CEL), `t/cel/eval-test.c` (about 290 expressions and their
values), `t/cel/message-test.c` (messages: every field, presence, lists, maps, the well-known types) and, for
the rules in generated code, `t/validate/predefined-test.c` and protovalidate's conformance suite
(`conformance/README.md`), whose custom and predefined rules and the 636 cases of its library functions pass.
