AC_PREREQ([2.63])

AC_INIT([protobuf-c-protovalidate],
        [0.1.0],
        [https://github.com/protobuf-c/protobuf-c/issues],
        [protobuf-c-protovalidate],
        [https://github.com/protobuf-c/protobuf-c])
AC_CONFIG_SRCDIR([protobuf-c-validate/protobuf-c-validate.c])
AC_CONFIG_AUX_DIR([build-aux])
AC_CONFIG_MACRO_DIR([m4])
AM_INIT_AUTOMAKE([foreign 1.11 -Wall -Wno-portability silent-rules subdir-objects])
AM_SILENT_RULES([yes])
AC_PROG_CC
AC_USE_SYSTEM_EXTENSIONS
LT_INIT

PKG_PROG_PKG_CONFIG
PKG_INSTALLDIR

PKG_CHECK_MODULES([PROTOBUF_C], [libprotobuf-c])
save_CPPFLAGS="$CPPFLAGS"
CPPFLAGS="$CPPFLAGS $PROTOBUF_C_CFLAGS"
# the plugin and validate.proto need what protobuf-c 1.5.3 has (proto3 `optional`, editions)
AC_MSG_CHECKING([whether protobuf-c is 1.5.3 or newer])
AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[#include <protobuf-c/protobuf-c.h>
#if PROTOBUF_C_VERSION_NUMBER < 1005003
#error protobuf-c is older than 1.5.3
#endif]], [[return PROTOBUF_C_FIELD_FLAG_MAP;]])],
  [have_pbc_features=yes], [have_pbc_features=no])
AC_MSG_RESULT([$have_pbc_features])
AM_CONDITIONAL([PBC_FEATURES], [test "$have_pbc_features" = yes])
CPPFLAGS="$save_CPPFLAGS"
AC_CHECK_LIB([m], [sqrt])

# `pattern` rules are checked by PCRE2
AC_ARG_WITH([pcre2], AS_HELP_STRING([--without-pcre2], [do not use PCRE2: a pattern cannot then be checked]))
have_pcre2=no
PCRE2_REQUIRES=
AS_IF([test "x$with_pcre2" != xno],
      [PKG_CHECK_MODULES([PCRE2], [libpcre2-8], [have_pcre2=yes; PCRE2_REQUIRES=libpcre2-8], [have_pcre2=no])])
AC_SUBST([PCRE2_REQUIRES])
AM_CONDITIONAL([WITH_PCRE2], [test "$have_pcre2" = yes])

# the validators for a protobuf-c-grpc server or client
AC_ARG_WITH([grpc], AS_HELP_STRING([--without-grpc], [do not build the validators for protobuf-c-grpc]))
have_grpc=no
AS_IF([test "x$with_grpc" != xno],
      [PKG_CHECK_MODULES([PROTOBUF_C_GRPC], [libprotobuf-c-grpc], [have_grpc=yes], [have_grpc=no])])
AM_CONDITIONAL([WITH_GRPC], [test "$have_grpc" = yes])

# the tools of the tests
AC_ARG_WITH([protoc], AS_HELP_STRING([--with-protoc=PATH], [protoc, for the tests]))
AC_ARG_WITH([protoc-gen-c], AS_HELP_STRING([--with-protoc-gen-c=PATH], [protoc-gen-c, for the tests]))
AC_ARG_WITH([protoc-gen-c-svc], AS_HELP_STRING([--with-protoc-gen-c-svc=PATH], [protoc-gen-c-svc, for the tests of the gRPC validators]))
AS_IF([test "x$with_protoc" != x], [PROTOC="$with_protoc"], [AC_PATH_PROG([PROTOC], [protoc])])
AS_IF([test "x$with_protoc_gen_c" != x], [PROTOC_GEN_C="$with_protoc_gen_c"], [AC_PATH_PROG([PROTOC_GEN_C], [protoc-gen-c])])
AS_IF([test "x$with_protoc_gen_c_svc" != x], [PROTOC_GEN_C_SVC="$with_protoc_gen_c_svc"], [AC_PATH_PROG([PROTOC_GEN_C_SVC], [protoc-gen-c-svc])])
AC_SUBST([PROTOC])
AC_SUBST([PROTOC_GEN_C])
AC_SUBST([PROTOC_GEN_C_SVC])
AM_CONDITIONAL([BUILD_TESTS], [test -n "$PROTOC" -a -n "$PROTOC_GEN_C" -a "$have_pbc_features" = yes])
AM_CONDITIONAL([BUILD_GRPC_TESTS], [test -n "$PROTOC" -a -n "$PROTOC_GEN_C" -a -n "$PROTOC_GEN_C_SVC" -a "$have_pbc_features" = yes -a "$have_grpc" = yes])

AC_CONFIG_FILES([Makefile libprotobuf-c-validate.pc libprotobuf-c-grpc-validate.pc])
AC_OUTPUT
