#ifndef OPEN_FFI_ARGS_H
#define OPEN_FFI_ARGS_H

// For tests of an FFI argument whose type is a type parameter that takes a bare
// lambda. No method of the real builtin package has such an argument, so the
// tests add these with PassTest::builtin_with_array_methods.

// Ways for a method of Array to give C a value of its type parameter.
static const char* const open_ffi_arg_methods[] = {
  "plain",
  "alias",
  "viewpoint",
  "sequence",
  "in_tuple",
  "in_if",
  "in_union_if",
  "in_iftype",
  "in_union_iftype",
  "narrowed",
  "union_local",
  "union_alias_local",
  "in_match",
  "in_try",
  "in_while",
  "in_break",
  "in_helper",
  "in_method_helper",
  "in_lambda",
  "in_capture",
  "in_object",
  "outer",
  "outer2",
};

static const char* const open_ffi_arg_method_source =
  "  fun plain(a: A) => @cb(a)\n"
  "  fun alias(a: Same[A]) => @cb(a)\n"
  "  fun viewpoint(a: this->A) => @cb(a)\n"
  "  fun sequence(a: A) => @cb(None; a)\n"
  "  fun in_tuple(a: A) => @cb((a, U8(1))._1)\n"
  "  fun in_if(a: A, b: Bool = true) => @cb(if b then a else a end)\n"
  "  fun in_union_if(a: A, b: Bool = true) => @cb(if b then a else U8(1) end)\n"
  "  fun in_iftype(a: A) => @cb(iftype A <: U8 then a else a end)\n"
  "  fun in_union_iftype(a: A) => @cb(iftype A <: U8 then U8(1) else a end)\n"
  "  fun narrowed(a: A) => iftype A <: @{()} then @cb(a) end\n"
  "  fun union_local(a: A) =>\n"
  "    let u: (A | U8) = consume a\n"
  "    @cb(u)\n"
  "  fun union_alias_local(a: A) =>\n"
  "    let u: OrU8[A] = consume a\n"
  "    @cb(u)\n"
  "  fun in_match(a: A, b: Bool = true) =>\n"
  "    @cb(match b | true => a else a end)\n"
  "  fun in_try(a: A) => @cb(try error else a end)\n"
  "  fun in_while(a: A, b: Bool = true) =>\n"
  "    @cb(while b do a else a end)\n"
  "  fun in_break(a: A, b: Bool = true) =>\n"
  "    @cb(while b do break a else U8(1) end)\n"
  "  fun in_helper(a: A) => Helper[A].to_c(consume a)\n"
  "  fun in_method_helper(a: A) => MethodHelper.to_c[A](consume a)\n"
  "  fun in_lambda(a: A) => {(x: A) => @cb(x) }(consume a)\n"
  "  fun in_capture(a: A) => {()(a = consume a) => @cb(a) }()\n"
  "  fun in_object(a: A) =>\n"
  "    object fun f(x: A) => @cb(x) end.f(consume a)\n"
  "  fun outer(a: A) => plain(consume a)\n"
  "  fun outer2(a: A) => outer(consume a)\n";

static const char* const open_ffi_arg_types =
  "type Same[A] is A\n"
  "type OrU8[A] is (A | U8)\n"
  "class Helper[A]\n"
  "  new create() => None\n"
  "  fun to_c(a: A) => @cb(a)\n"
  "primitive MethodHelper\n"
  "  fun to_c[A](a: A) => @cb(a)\n";

// Ways for a method that a type takes from a trait in builtin to give C a value
// of the method's own type parameter. Call one on an Array as
// `via_<name>[T](T, a)`, where T takes the methods from ToC.
static const char* const provided_ffi_arg_methods[] = {
  "direct",
  "nested",
  "in_lambda",
  "in_object",
  "guarded",
};

static const char* const provided_ffi_arg_method_source =
  "  fun via_direct[T: ToC val](t: T, a: A) => t.direct[A](consume a)\n"
  "  fun via_nested[T: ToC val](t: T, a: A) => t.nested[A](consume a)\n"
  "  fun via_in_lambda[T: ToC val](t: T, a: A) => t.in_lambda[A](consume a)\n"
  "  fun via_in_object[T: ToC val](t: T, a: A) => t.in_object[A](consume a)\n"
  "  fun via_guarded[T: ToC val](t: T, a: A) => t.guarded[A](consume a)\n";

static const char* const provided_ffi_arg_types =
  "trait val ToC\n"
  "  fun direct[B](b: B) => @cb(b)\n"
  "  fun nested[B](b: B) => direct[B](consume b)\n"
  "  fun in_lambda[B](b: B) => {(x: B) => @cb(x) }(consume b)\n"
  "  fun in_object[B](b: B) =>\n"
  "    object fun f(x: B) => @cb(x) end.f(consume b)\n"
  "  fun guarded[B](b: B) iftype B <: @{()} => @cb(b)\n"
  "  fun guarded[B](b: B) => None\n";

// Types outside of builtin that take the methods of ToC.
static const char* const provided_ffi_arg_users =
  "primitive Direct is ToC\n"
  "trait val Between is ToC\n"
  "primitive Indirect is Between\n";

static const char* const provided_ffi_arg_user_names[] = {
  "Direct",
  "Indirect",
};

#endif
