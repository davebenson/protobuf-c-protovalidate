# protobuf-c-protovalidate: the rules of protovalidate (buf.validate) for protobuf-c.
#
#   protoc-gen-c-validate      the protoc plugin: validators as generated C (needs protobuf-c 1.5.3)
#   protobuf-c-validate        the runtime of the generated code (needs only protobuf-c)
#   protobuf-c-grpc-validate   validators for a protobuf-c-grpc server or client
#                              (needs protobuf-c-grpc, which has the hook)
cmake_minimum_required(VERSION 3.10 FATAL_ERROR)
project(protobuf-c-protovalidate VERSION 0.1.0 LANGUAGES C)

include(GNUInstallDirs)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PROTOBUF_C REQUIRED IMPORTED_TARGET libprotobuf-c)
include(CheckCSourceCompiles)
set(CMAKE_REQUIRED_INCLUDES ${PROTOBUF_C_INCLUDE_DIRS})
# the plugin and validate.proto need what protobuf-c 1.5.3 has: proto3 `optional`, editions
check_c_source_compiles("
#include <protobuf-c/protobuf-c.h>
#if PROTOBUF_C_VERSION_NUMBER < 1005003
#error protobuf-c is older than 1.5.3
#endif
int main(void) { return PROTOBUF_C_FIELD_FLAG_MAP; }" PROTOBUF_C_HAS_FEATURES)
unset(CMAKE_REQUIRED_INCLUDES)

option(BUILD_TESTS "Build the tests (need protoc and protoc-gen-c)" ON)
option(WITH_PCRE2 "Build `pattern` rules with PCRE2 (without it, a pattern cannot be checked)" ON)
option(WITH_GRPC "Build the validators for protobuf-c-grpc (needs it, with its poll I/O system)" ON)
set(PROTOVALIDATE_DIR "" CACHE PATH "checkout of bufbuild/protovalidate, for the conformance test")

set(PCRE2_REQUIRES "")
if(WITH_PCRE2)
  pkg_check_modules(PCRE2 IMPORTED_TARGET libpcre2-8)
  if(PCRE2_FOUND)
    set(PCRE2_REQUIRES "libpcre2-8")
  else()
    message(STATUS "PCRE2 not found: `pattern` rules cannot be checked")
  endif()
endif()
if(WITH_GRPC)
  pkg_check_modules(PROTOBUF_C_GRPC IMPORTED_TARGET libprotobuf-c-grpc)
  if(NOT PROTOBUF_C_GRPC_FOUND)
    message(STATUS "libprotobuf-c-grpc not found: not building protobuf-c-grpc-validate")
  endif()
endif()

function(pv_pc name)
  set(prefix ${CMAKE_INSTALL_PREFIX})
  set(exec_prefix \${prefix})
  set(libdir ${CMAKE_INSTALL_FULL_LIBDIR})
  set(includedir ${CMAKE_INSTALL_FULL_INCLUDEDIR})
  set(VERSION ${PROJECT_VERSION})
  set(PCRE2_REQUIRES ${PCRE2_REQUIRES})
  configure_file(${CMAKE_CURRENT_SOURCE_DIR}/lib${name}.pc.in lib${name}.pc @ONLY)
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lib${name}.pc
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
endfunction()

# ---- the runtime ----
add_library(protobuf-c-validate protobuf-c-validate/protobuf-c-validate.c
  protobuf-c-validate/protobuf-c-validate-formats.c protobuf-c-validate/protobuf-c-validate-pattern.c
  cel/cel-parse.c cel/cel-print.c cel/cel-eval.c cel/cel-message.c cel/cel-rule.c)
# (generated code of a file that imports validate.proto includes descriptor.pb-c.h: installed
# here, in include/protobuf-c-validate/google/protobuf, next to validate.pb-c.h's own)
target_include_directories(protobuf-c-validate PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/validate>)
target_link_libraries(protobuf-c-validate PUBLIC PkgConfig::PROTOBUF_C)
if(PCRE2_FOUND)
  target_compile_definitions(protobuf-c-validate PRIVATE PROTOBUF_C_VALIDATE_HAVE_PCRE2=1)
  target_link_libraries(protobuf-c-validate PUBLIC PkgConfig::PCRE2)
endif()
target_compile_options(protobuf-c-validate PRIVATE -Wall -Wextra)
set_target_properties(protobuf-c-validate PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION 0)
install(TARGETS protobuf-c-validate
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES protobuf-c-validate/protobuf-c-validate.h protobuf-c-validate/cel.h
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/protobuf-c-validate)
pv_pc(protobuf-c-validate)

# ---- validators for a protobuf-c-grpc server or client ----
if(PROTOBUF_C_GRPC_FOUND)
  add_library(protobuf-c-grpc-validate validate/protobuf-c-grpc-validate.c)
  target_include_directories(protobuf-c-grpc-validate PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>)
  target_link_libraries(protobuf-c-grpc-validate PUBLIC protobuf-c-validate PkgConfig::PROTOBUF_C_GRPC)
  target_compile_options(protobuf-c-grpc-validate PRIVATE -Wall -Wextra)
  set_target_properties(protobuf-c-grpc-validate PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION 0)
  install(TARGETS protobuf-c-grpc-validate
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
  install(FILES protobuf-c-validate/protobuf-c-grpc-validate.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/protobuf-c-validate)
  pv_pc(protobuf-c-grpc-validate)
endif()

# ---- the plugin ----
if(PROTOBUF_C_HAS_FEATURES)
  add_executable(protoc-gen-c-validate validate/protoc-gen-c-validate.c
    validate/buf/validate/validate.pb-c.c
    validate/google/protobuf/compiler/plugin.pb-c.c
    validate/google/protobuf/descriptor.pb-c.c
    validate/google/protobuf/duration.pb-c.c validate/google/protobuf/timestamp.pb-c.c
    validate/google/protobuf/field_mask.pb-c.c)
  target_include_directories(protoc-gen-c-validate PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/validate ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_options(protoc-gen-c-validate PRIVATE -Wall -Wextra)
  # (it parses the CEL of the rules, to say if one is wrong: the parser is in the runtime)
  target_link_libraries(protoc-gen-c-validate protobuf-c-validate PkgConfig::PROTOBUF_C m)
  if(PCRE2_FOUND)
    target_compile_definitions(protoc-gen-c-validate PRIVATE PROTOBUF_C_VALIDATE_HAVE_PCRE2=1)
    target_link_libraries(protoc-gen-c-validate PkgConfig::PCRE2)
  endif()
  set_source_files_properties(
    validate/buf/validate/validate.pb-c.c validate/google/protobuf/compiler/plugin.pb-c.c
    validate/google/protobuf/descriptor.pb-c.c
    validate/google/protobuf/duration.pb-c.c validate/google/protobuf/timestamp.pb-c.c
    validate/google/protobuf/field_mask.pb-c.c PROPERTIES COMPILE_OPTIONS "-w")
  install(TARGETS protoc-gen-c-validate RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  # what a program that uses the rules needs: the proto to import, and the headers that
  # protoc-gen-c's code for such a proto includes
  install(FILES validate/buf/validate/validate.proto
    DESTINATION ${CMAKE_INSTALL_DATADIR}/protobuf-c-protovalidate/proto/buf/validate)
  install(FILES validate/buf/validate/validate.pb-c.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/buf/validate)
  install(FILES validate/google/protobuf/descriptor.pb-c.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/protobuf-c-validate/google/protobuf)
endif()

# ---- tests ----
# the formats need nothing but the runtime
if(BUILD_TESTS)
  enable_testing()
  add_executable(test-validate-formats t/validate/formats-test.c)
  target_include_directories(test-validate-formats PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/t)
  target_link_libraries(test-validate-formats protobuf-c-validate)
  add_test(NAME validate-formats COMMAND test-validate-formats)
  # CEL: the parser, and the evaluator
  foreach(t parse eval)
    add_executable(test-cel-${t} t/cel/${t}-test.c)
    target_include_directories(test-cel-${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/t)
    target_link_libraries(test-cel-${t} protobuf-c-validate m)
    add_test(NAME cel-${t} COMMAND test-cel-${t})
    set_tests_properties(cel-${t} PROPERTIES TIMEOUT 60)
  endforeach()
  set_tests_properties(validate-formats PROPERTIES TIMEOUT 60)
endif()
# the rest need protoc, protoc-gen-c and the plugin
if(BUILD_TESTS AND TARGET protoc-gen-c-validate)
  find_program(PROTOC protoc REQUIRED)
  find_program(PROTOC_GEN_C protoc-gen-c REQUIRED)
  set(VT ${CMAKE_CURRENT_BINARY_DIR}/t/validate)
  file(MAKE_DIRECTORY ${VT})
  set(VGEN)
  foreach(p rules rules2 rules3)
    list(APPEND VGEN ${VT}/${p}.pb-c.c ${VT}/${p}.pb-c.h
         ${VT}/${p}.validate.pb-c.c ${VT}/${p}.validate.pb-c.h)
  endforeach()
  add_custom_command(
    OUTPUT ${VGEN}
    COMMAND ${PROTOC} --plugin=protoc-gen-c=${PROTOC_GEN_C}
            --plugin=protoc-gen-c-validate=$<TARGET_FILE:protoc-gen-c-validate>
            -I${CMAKE_CURRENT_SOURCE_DIR}/t/validate -I${CMAKE_CURRENT_SOURCE_DIR}/validate
            --c_out=${VT} --c-validate_out=${VT} rules.proto rules2.proto rules3.proto
    DEPENDS t/validate/rules.proto t/validate/rules2.proto t/validate/rules3.proto
            validate/buf/validate/validate.proto protoc-gen-c-validate)
  add_executable(test-validate t/validate/validate-test.c ${VGEN})
  target_include_directories(test-validate PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/t ${CMAKE_CURRENT_SOURCE_DIR}/validate ${VT})
  target_link_libraries(test-validate protobuf-c-validate m)
  set(VWKT ${VT}/wkt.pb-c.c ${VT}/wkt.pb-c.h ${VT}/wkt.validate.pb-c.c ${VT}/wkt.validate.pb-c.h)
  add_custom_command(
    OUTPUT ${VWKT}
    COMMAND ${PROTOC} --plugin=protoc-gen-c=${PROTOC_GEN_C}
            --plugin=protoc-gen-c-validate=$<TARGET_FILE:protoc-gen-c-validate>
            -I${CMAKE_CURRENT_SOURCE_DIR}/t/validate -I${CMAKE_CURRENT_SOURCE_DIR}/validate
            --c_out=${VT} --c-validate_out=${VT} wkt.proto
    DEPENDS t/validate/wkt.proto validate/buf/validate/validate.proto protoc-gen-c-validate)
  # predefined rules: extensions of the rule messages
  set(VPRE ${VT}/predefined-ext.pb-c.c ${VT}/predefined-ext.pb-c.h ${VT}/predefined-ext.validate.pb-c.c
           ${VT}/predefined-ext.validate.pb-c.h ${VT}/predefined.pb-c.c ${VT}/predefined.pb-c.h
           ${VT}/predefined.validate.pb-c.c ${VT}/predefined.validate.pb-c.h)
  add_custom_command(
    OUTPUT ${VPRE}
    COMMAND ${PROTOC} --plugin=protoc-gen-c=${PROTOC_GEN_C}
            --plugin=protoc-gen-c-validate=$<TARGET_FILE:protoc-gen-c-validate>
            -I${CMAKE_CURRENT_SOURCE_DIR}/t/validate -I${CMAKE_CURRENT_SOURCE_DIR}/validate
            --c_out=${VT} --c-validate_out=${VT} predefined-ext.proto predefined.proto
    DEPENDS t/validate/predefined-ext.proto t/validate/predefined.proto validate/buf/validate/validate.proto
            protoc-gen-c-validate)
  add_executable(test-validate-predefined t/validate/predefined-test.c ${VPRE})
  target_include_directories(test-validate-predefined PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/t ${CMAKE_CURRENT_SOURCE_DIR}/validate ${VT})
  target_link_libraries(test-validate-predefined protobuf-c-validate m)
  add_test(NAME validate-predefined COMMAND test-validate-predefined)
  set_tests_properties(validate-predefined PROPERTIES TIMEOUT 60)
  # CEL on messages
  set(VCEL ${VT}/types.pb-c.c ${VT}/types.pb-c.h ${VT}/types2.pb-c.c ${VT}/types2.pb-c.h)
  add_custom_command(
    OUTPUT ${VCEL}
    COMMAND ${PROTOC} --plugin=protoc-gen-c=${PROTOC_GEN_C}
            -I${CMAKE_CURRENT_SOURCE_DIR}/t/cel -I${CMAKE_CURRENT_SOURCE_DIR}/validate
            --c_out=${VT} types.proto types2.proto
    DEPENDS t/cel/types.proto t/cel/types2.proto)
  add_executable(test-cel-message t/cel/message-test.c ${VCEL}
    validate/google/protobuf/duration.pb-c.c validate/google/protobuf/timestamp.pb-c.c
    validate/google/protobuf/wrappers.pb-c.c)
  target_include_directories(test-cel-message PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/t ${CMAKE_CURRENT_SOURCE_DIR}/validate ${VT})
  target_link_libraries(test-cel-message protobuf-c-validate m)
  add_test(NAME cel-message COMMAND test-cel-message)
  set_tests_properties(cel-message PROPERTIES TIMEOUT 60)
  add_executable(test-validate-wkt t/validate/wkt-test.c ${VWKT}
    validate/google/protobuf/any.pb-c.c validate/google/protobuf/duration.pb-c.c
    validate/google/protobuf/timestamp.pb-c.c validate/google/protobuf/field_mask.pb-c.c)
  target_include_directories(test-validate-wkt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/t ${CMAKE_CURRENT_SOURCE_DIR}/validate ${VT})
  target_link_libraries(test-validate-wkt protobuf-c-validate)
  add_test(NAME validate-wkt COMMAND test-validate-wkt)
  add_test(NAME validate COMMAND test-validate)
  add_test(NAME validate-plugin COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/t/validate/plugin-errors.sh
           ${PROTOC} ${PROTOC_GEN_C} $<TARGET_FILE:protoc-gen-c-validate> ${CMAKE_CURRENT_SOURCE_DIR}
           $<IF:$<BOOL:${PCRE2_FOUND}>,pcre2,>)
  set_tests_properties(validate validate-wkt validate-plugin PROPERTIES TIMEOUT 60)

  # a service whose messages have rules: the validators of a server and a client
  if(TARGET protobuf-c-grpc-validate)
    find_program(PROTOC_GEN_C_SVC protoc-gen-c-svc REQUIRED)
    set(VCHECKER ${VT}/checker.pb-c.c ${VT}/checker.pb-c.h ${VT}/checker.svc.pb-c.c ${VT}/checker.svc.pb-c.h
                 ${VT}/checker.validate.pb-c.c ${VT}/checker.validate.pb-c.h)
    add_custom_command(
      OUTPUT ${VCHECKER}
      COMMAND ${PROTOC} --plugin=protoc-gen-c=${PROTOC_GEN_C}
              --plugin=protoc-gen-c-svc=${PROTOC_GEN_C_SVC}
              --plugin=protoc-gen-c-validate=$<TARGET_FILE:protoc-gen-c-validate>
              -I${CMAKE_CURRENT_SOURCE_DIR}/t/validate -I${CMAKE_CURRENT_SOURCE_DIR}/validate
              --c_out=${VT} --c-svc_out=${VT} --c-validate_out=${VT} checker.proto
      DEPENDS t/validate/checker.proto validate/buf/validate/validate.proto protoc-gen-c-validate)
    add_executable(test-validate-grpc t/validate/grpc-test.c t/loop-backend-poll.c ${VCHECKER})
    target_include_directories(test-validate-grpc PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
      ${CMAKE_CURRENT_SOURCE_DIR}/t ${CMAKE_CURRENT_SOURCE_DIR}/validate ${VT})
    target_link_libraries(test-validate-grpc protobuf-c-grpc-validate)
    add_test(NAME validate-grpc COMMAND test-validate-grpc)
    set_tests_properties(validate-grpc PROPERTIES TIMEOUT 60)
  endif()

  # protovalidate's conformance suite (conformance/README.md): needs a checkout of
  # bufbuild/protovalidate and Go, so only if asked for: -DPROTOVALIDATE_DIR=<checkout>
  if(PROTOVALIDATE_DIR)
    add_test(NAME conformance
      COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/conformance/run.sh ${PROTOVALIDATE_DIR}
              ${CMAKE_CURRENT_BINARY_DIR}/conformance)
    set_tests_properties(conformance PROPERTIES TIMEOUT 900 ENVIRONMENT
      "PROTOC=${PROTOC};PROTOC_GEN_C=${PROTOC_GEN_C};PLUGIN=$<TARGET_FILE:protoc-gen-c-validate>")
  endif()
endif()
