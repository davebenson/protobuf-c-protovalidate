ACLOCAL_AMFLAGS = -I m4

check_PROGRAMS =
TESTS =
BUILT_SOURCES =
CLEANFILES =
lib_LTLIBRARIES =
bin_PROGRAMS =
pkgconfig_DATA =
EXTRA_DIST = README.md validate/README.md conformance/README.md conformance/run.sh conformance/executor.c \
	conformance/gen-table.sh conformance/classify.py conformance/strip-unsupported.py \
	libprotobuf-c-validate.pc.in libprotobuf-c-grpc-validate.pc.in

AM_CPPFLAGS = -I$(top_srcdir) -I$(top_srcdir)/validate
PCRE2_DEFS =
PCRE2_TEST_ARG =
if WITH_PCRE2
PCRE2_TEST_ARG = pcre2
PCRE2_DEFS = -DPROTOBUF_C_VALIDATE_HAVE_PCRE2=1 $(PCRE2_CFLAGS)
endif

# ---- the runtime of the generated code (needs only protobuf-c) ----
lib_LTLIBRARIES += libprotobuf-c-validate.la
libprotobuf_c_validate_la_SOURCES = protobuf-c-validate/protobuf-c-validate.c \
	protobuf-c-validate/protobuf-c-validate-formats.c protobuf-c-validate/protobuf-c-validate-pattern.c \
	cel/cel-parse.c cel/cel-print.c cel/cel-eval.c cel/cel-message.c cel/cel-rule.c cel/cel-internal.h
libprotobuf_c_validate_la_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) $(PCRE2_DEFS)
libprotobuf_c_validate_la_LIBADD = $(PROTOBUF_C_LIBS) $(PCRE2_LIBS)
libprotobuf_c_validate_la_LDFLAGS = -version-info 0:0:0 -no-undefined
validateincludedir = $(includedir)/protobuf-c-validate
validateinclude_HEADERS = protobuf-c-validate/protobuf-c-validate.h protobuf-c-validate/cel.h
pkgconfig_DATA += libprotobuf-c-validate.pc

# ---- validators for a protobuf-c-grpc server or client ----
if WITH_GRPC
lib_LTLIBRARIES += libprotobuf-c-grpc-validate.la
libprotobuf_c_grpc_validate_la_SOURCES = validate/protobuf-c-grpc-validate.c
libprotobuf_c_grpc_validate_la_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) $(PROTOBUF_C_GRPC_CFLAGS)
libprotobuf_c_grpc_validate_la_LIBADD = libprotobuf-c-validate.la $(PROTOBUF_C_GRPC_LIBS)
libprotobuf_c_grpc_validate_la_LDFLAGS = -version-info 0:0:0 -no-undefined
validateinclude_HEADERS += protobuf-c-validate/protobuf-c-grpc-validate.h
pkgconfig_DATA += libprotobuf-c-grpc-validate.pc
endif

# ---- the plugin (protobuf-c 1.5.3) ----
if PBC_FEATURES
bin_PROGRAMS += protoc-gen-c-validate
protoc_gen_c_validate_SOURCES = validate/protoc-gen-c-validate.c \
	validate/buf/validate/validate.pb-c.c validate/google/protobuf/compiler/plugin.pb-c.c \
	validate/google/protobuf/descriptor.pb-c.c \
	validate/google/protobuf/duration.pb-c.c validate/google/protobuf/timestamp.pb-c.c \
	validate/google/protobuf/field_mask.pb-c.c \
	validate/buf/validate/validate.pb-c.h validate/google/protobuf/compiler/plugin.pb-c.h \
	validate/google/protobuf/descriptor.pb-c.h \
	validate/google/protobuf/duration.pb-c.h validate/google/protobuf/timestamp.pb-c.h \
	validate/google/protobuf/field_mask.pb-c.h
protoc_gen_c_validate_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) $(PCRE2_DEFS)
protoc_gen_c_validate_LDADD = libprotobuf-c-validate.la $(PROTOBUF_C_LIBS) $(PCRE2_LIBS) -lm
validateprotodir = $(datadir)/protobuf-c-protovalidate/proto/buf/validate
dist_validateproto_DATA = validate/buf/validate/validate.proto
validatepbcdir = $(includedir)/buf/validate
validatepbc_HEADERS = validate/buf/validate/validate.pb-c.h
validatedescdir = $(includedir)/protobuf-c-validate/google/protobuf
validatedesc_HEADERS = validate/google/protobuf/descriptor.pb-c.h
EXTRA_DIST += validate/google/protobuf/duration.proto validate/google/protobuf/timestamp.proto \
	validate/google/protobuf/field_mask.proto validate/google/protobuf/compiler/plugin.proto
endif

# ---- tests ----
# the formats need nothing but the runtime
check_PROGRAMS += t/validate/test-validate-formats t/cel/test-cel-parse t/cel/test-cel-eval
TESTS += t/validate/test-validate-formats t/cel/test-cel-parse t/cel/test-cel-eval
t_cel_test_cel_parse_SOURCES = t/cel/parse-test.c
t_cel_test_cel_parse_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) -I$(srcdir)/t
t_cel_test_cel_parse_LDADD = libprotobuf-c-validate.la $(PROTOBUF_C_LIBS) -lm
t_cel_test_cel_eval_SOURCES = t/cel/eval-test.c
t_cel_test_cel_eval_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) -I$(srcdir)/t
t_cel_test_cel_eval_LDADD = libprotobuf-c-validate.la $(PROTOBUF_C_LIBS) -lm
t_validate_test_validate_formats_SOURCES = t/validate/formats-test.c t/validate/format-cases.h
t_validate_test_validate_formats_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) -I$(srcdir)/t -I$(srcdir)/t/validate
t_validate_test_validate_formats_LDADD = libprotobuf-c-validate.la $(PROTOBUF_C_LIBS)

# the rest need protoc, protoc-gen-c and the plugin
if BUILD_TESTS
EXTRA_DIST += t/validate/predefined-ext.proto t/validate/predefined.proto t/validate/predefined-test.c tools/gen-format-cases.py t/cel/parse-test.c t/cel/eval-test.c t/cel/message-test.c t/cel/types.proto t/cel/types2.proto validate/google/protobuf/wrappers.proto t/validate/wkt.proto t/validate/wkt-test.c t/validate/formats-test.c t/validate/format-cases.h validate/google/protobuf/any.proto t/validate/rules.proto t/validate/rules2.proto t/validate/rules3.proto \
	t/validate/bad-predefined.proto t/validate/bad-regex.proto t/validate/bad-cel.proto t/validate/bad-mismatch.proto \
	t/validate/plugin-errors.sh t/validate/validate-test.c t/validate/checker.proto \
	t/validate/grpc-test.c t/test-assert.h t/free-port.h t/loop-backend.h t/loop-backend-poll.c \
	t/stream-helpers.h

check_PROGRAMS += t/validate/test-validate t/validate/test-validate-wkt t/validate/test-validate-predefined t/cel/test-cel-message
TESTS += t/validate/test-validate t/validate/test-validate-wkt t/validate/test-validate-predefined t/cel/test-cel-message t/validate/plugin-errors.test
t_validate_test_validate_predefined_SOURCES = t/validate/predefined-test.c
nodist_t_validate_test_validate_predefined_SOURCES = t/validate/predefined-ext.pb-c.c t/validate/predefined-ext.validate.pb-c.c \
	t/validate/predefined.pb-c.c t/validate/predefined.validate.pb-c.c t/validate/predefined-ext.pb-c.h \
	t/validate/predefined-ext.validate.pb-c.h t/validate/predefined.pb-c.h t/validate/predefined.validate.pb-c.h
t_validate_test_validate_predefined_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) -I$(srcdir)/t -I$(builddir)/t/validate
t_validate_test_validate_predefined_LDADD = libprotobuf-c-validate.la $(PROTOBUF_C_LIBS) -lm
t_cel_test_cel_message_SOURCES = t/cel/message-test.c validate/google/protobuf/duration.pb-c.c \
	validate/google/protobuf/timestamp.pb-c.c validate/google/protobuf/wrappers.pb-c.c
nodist_t_cel_test_cel_message_SOURCES = t/cel/types.pb-c.c t/cel/types2.pb-c.c t/cel/types.pb-c.h t/cel/types2.pb-c.h
t_cel_test_cel_message_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) -I$(srcdir)/t -I$(builddir)/t/cel
t_cel_test_cel_message_LDADD = libprotobuf-c-validate.la $(PROTOBUF_C_LIBS) -lm
BUILT_SOURCES += t/cel/types.stamp
CLEANFILES += t/cel/types.stamp t/cel/types.pb-c.c t/cel/types.pb-c.h t/cel/types2.pb-c.c t/cel/types2.pb-c.h
t/cel/types.stamp: t/cel/types.proto t/cel/types2.proto
	$(AM_V_GEN)$(MKDIR_P) t/cel && $(PROTOC) --plugin=protoc-gen-c=$(PROTOC_GEN_C) -I$(top_srcdir)/t/cel -I$(top_srcdir)/validate --c_out=t/cel types.proto types2.proto && touch $@
t_validate_test_validate_wkt_SOURCES = t/validate/wkt-test.c validate/google/protobuf/any.pb-c.c \
	validate/google/protobuf/duration.pb-c.c validate/google/protobuf/timestamp.pb-c.c \
	validate/google/protobuf/field_mask.pb-c.c
nodist_t_validate_test_validate_wkt_SOURCES = t/validate/wkt.pb-c.c t/validate/wkt.validate.pb-c.c \
	t/validate/wkt.pb-c.h t/validate/wkt.validate.pb-c.h
t_validate_test_validate_wkt_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) -I$(srcdir)/t -I$(builddir)/t/validate
t_validate_test_validate_wkt_LDADD = libprotobuf-c-validate.la $(PROTOBUF_C_LIBS)
t_validate_test_validate_SOURCES = t/validate/validate-test.c
nodist_t_validate_test_validate_SOURCES = t/validate/rules.pb-c.c t/validate/rules2.pb-c.c t/validate/rules3.pb-c.c \
	t/validate/rules.validate.pb-c.c t/validate/rules2.validate.pb-c.c t/validate/rules3.validate.pb-c.c \
	t/validate/rules.pb-c.h t/validate/rules2.pb-c.h t/validate/rules3.pb-c.h \
	t/validate/rules.validate.pb-c.h t/validate/rules2.validate.pb-c.h t/validate/rules3.validate.pb-c.h
t_validate_test_validate_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) -I$(srcdir)/t -I$(builddir)/t/validate
t_validate_test_validate_LDADD = libprotobuf-c-validate.la $(PROTOBUF_C_LIBS) -lm
BUILT_SOURCES += t/validate/validate.stamp
CLEANFILES += t/validate/validate.stamp t/validate/predefined-ext.pb-c.c t/validate/predefined-ext.pb-c.h t/validate/predefined-ext.validate.pb-c.c t/validate/predefined-ext.validate.pb-c.h t/validate/predefined.pb-c.c t/validate/predefined.pb-c.h t/validate/predefined.validate.pb-c.c t/validate/predefined.validate.pb-c.h t/validate/wkt.pb-c.c t/validate/wkt.pb-c.h t/validate/wkt.validate.pb-c.c t/validate/wkt.validate.pb-c.h t/validate/rules.pb-c.c t/validate/rules.pb-c.h t/validate/rules2.pb-c.c t/validate/rules2.pb-c.h t/validate/rules3.pb-c.c t/validate/rules3.pb-c.h t/validate/rules.validate.pb-c.c t/validate/rules.validate.pb-c.h t/validate/rules2.validate.pb-c.c t/validate/rules2.validate.pb-c.h t/validate/rules3.validate.pb-c.c t/validate/rules3.validate.pb-c.h t/validate/plugin-errors.test
t/validate/validate.stamp: t/validate/rules.proto t/validate/rules2.proto t/validate/rules3.proto t/validate/wkt.proto t/validate/predefined-ext.proto t/validate/predefined.proto validate/buf/validate/validate.proto protoc-gen-c-validate$(EXEEXT)
	$(AM_V_GEN)$(MKDIR_P) t/validate && $(PROTOC) --plugin=protoc-gen-c=$(PROTOC_GEN_C) --plugin=protoc-gen-c-validate=./protoc-gen-c-validate$(EXEEXT) -I$(top_srcdir)/t/validate -I$(top_srcdir)/validate --c_out=t/validate --c-validate_out=t/validate rules.proto rules2.proto rules3.proto wkt.proto predefined-ext.proto predefined.proto && touch $@
t/validate/plugin-errors.test: t/validate/plugin-errors.sh Makefile
	$(AM_V_GEN)printf '#!/bin/sh\nexec sh "%s/t/validate/plugin-errors.sh" "%s" "%s" "%s/protoc-gen-c-validate" "%s" %s\n' "$(abs_srcdir)" "$(PROTOC)" "$(PROTOC_GEN_C)" "$(abs_builddir)" "$(abs_srcdir)" "$(PCRE2_TEST_ARG)" > $@ && chmod +x $@
endif

# the validators of a gRPC server and client, from the code that the plugin makes for checker.proto
if BUILD_GRPC_TESTS
check_PROGRAMS += t/validate/test-validate-grpc
TESTS += t/validate/test-validate-grpc
t_validate_test_validate_grpc_SOURCES = t/validate/grpc-test.c t/loop-backend-poll.c
nodist_t_validate_test_validate_grpc_SOURCES = t/validate/checker.pb-c.c t/validate/checker.svc.pb-c.c t/validate/checker.validate.pb-c.c \
	t/validate/checker.pb-c.h t/validate/checker.svc.pb-c.h t/validate/checker.validate.pb-c.h
t_validate_test_validate_grpc_CPPFLAGS = $(AM_CPPFLAGS) $(PROTOBUF_C_CFLAGS) $(PROTOBUF_C_GRPC_CFLAGS) -I$(srcdir)/t -I$(builddir)/t/validate
t_validate_test_validate_grpc_LDADD = libprotobuf-c-grpc-validate.la libprotobuf-c-validate.la $(PROTOBUF_C_GRPC_LIBS) $(PROTOBUF_C_LIBS)
BUILT_SOURCES += t/validate/checker.stamp
CLEANFILES += t/validate/checker.stamp t/validate/checker.pb-c.c t/validate/checker.pb-c.h t/validate/checker.svc.pb-c.c t/validate/checker.svc.pb-c.h t/validate/checker.validate.pb-c.c t/validate/checker.validate.pb-c.h
t/validate/checker.stamp: t/validate/checker.proto validate/buf/validate/validate.proto protoc-gen-c-validate$(EXEEXT)
	$(AM_V_GEN)$(MKDIR_P) t/validate && $(PROTOC) --plugin=protoc-gen-c=$(PROTOC_GEN_C) --plugin=protoc-gen-c-svc=$(PROTOC_GEN_C_SVC) --plugin=protoc-gen-c-validate=./protoc-gen-c-validate$(EXEEXT) -I$(top_srcdir)/t/validate -I$(top_srcdir)/validate --c_out=t/validate --c-svc_out=t/validate --c-validate_out=t/validate checker.proto && touch $@
endif
