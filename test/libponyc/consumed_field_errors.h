#ifndef CONSUMED_FIELD_ERRORS_H
#define CONSUMED_FIELD_ERRORS_H

// The errors for the use of a consumed field, and their Info lines. `field` is
// the consumed field. All arguments are string literals.
//
// CANT_CALL, CANT_TAKE_ADDRESS and CANT_ITERATE are prefixes of their _UNKNOWN
// texts. test_expected_errors compares with strstr, so it also accepts an
// _UNKNOWN error for them. VerifyTest's check_all_errors compares whole texts.

#define CANT_CALL(method, field) \
  "can't call '" method "' while '" field "' is consumed"
#define CANT_CALL_UNKNOWN(method, field) \
  CANT_CALL(method, field) \
  ", because the compiler can't tell which method runs"

#define CANT_TAKE_ADDRESS(method, field) \
  "can't take the address of '" method "' while '" field "' is consumed"
#define CANT_TAKE_ADDRESS_UNKNOWN(method, field) \
  CANT_TAKE_ADDRESS(method, field) \
  ", because the compiler can't tell which method '" method "' is here"

#define CANT_PASS_TO_C(field) \
  "can't pass this bare lambda to C while '" field "' is consumed"

#define CANT_COMPARE(field) \
  "can't compare with the eq method of this pattern while '" field "' is " \
  "consumed"
#define CANT_COMPARE_UNKNOWN(field) \
  CANT_COMPARE(field) ", because the compiler can't tell which method runs"

#define CANT_ITERATE(field) \
  "can't iterate here while '" field "' is consumed"
#define CANT_ITERATE_UNKNOWN(field) \
  CANT_ITERATE(field) \
  ", because the compiler can't tell which methods this loop calls"

#define CANT_ASSIGN(field) \
  "can't assign to '" field "' while it's consumed"

// `path` is what the program uses, and `name` is the last field in it. The
// _NO_PATH errors are for an object that isn't reached from a local, a
// parameter or `this`. The _SAME_NAME errors are for two paths with the same
// text, whose locals are different.
#define CANT_USE(path, field) \
  "can't use '" path "' while '" field "' is consumed, because the compiler " \
  "can't tell them apart"
#define CANT_USE_SAME_NAME(path) \
  "can't use this '" path "' while another '" path "' is consumed, because " \
  "the compiler can't tell them apart"
#define CANT_USE_NO_PATH(name, field) \
  "can't use field '" name "' of this expression while '" field "' is " \
  "consumed, because the compiler can't tell them apart"

#define CANT_ASSIGN_PARENT(path, field) \
  "can't assign to '" path "' while '" field "' is consumed, because '" field \
  "' can be reached through it"
#define CANT_ASSIGN_PARENT_SAME_NAME(path) \
  "can't assign to this '" path "' while another '" path "' is consumed, " \
  "because the consumed one can be reached through it"
#define CANT_ASSIGN_PARENT_NO_PATH(name, field) \
  "can't assign to field '" name "' of this expression while '" field "' is " \
  "consumed, because '" field "' can be reached through it"
#define CANT_CONSUME_PARENT(path, field) \
  "can't consume '" path "' while '" field "' is consumed, because '" field \
  "' can be reached through it"
#define CANT_CONSUME_PARENT_SAME_NAME(path) \
  "can't consume this '" path "' while another '" path "' is consumed, " \
  "because the consumed one can be reached through it"

#define INFO_USES_FIELD(name) \
  "this uses field '" name "', which the compiler can't tell apart " \
  "from the consumed field"
#define INFO_ASSIGNS_PARENT(field) \
  "this can assign to a field that '" field "' was consumed through"
#define INFO_CONSUMES_PARENT(field) \
  "this can consume a field that '" field "' was consumed through"
#define INFO_UNKNOWN_METHOD(method) \
  "the compiler can't tell which method '" method "' is here"
#define INFO_UNKNOWN_LOOP_METHODS \
  "the compiler can't tell which methods this loop calls"

#endif
