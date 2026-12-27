#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

class ProvidedMethodErrorsTest : public PassTest
{
protected:
  void check_two_sets_frames(size_t index, const char* from1, size_t line1,
    const char* from2, size_t line2, const char* resolve, size_t method_line,
    size_t extra_frames = 0)
  {
    DO(check_info_count(index, 3 + extra_frames));
    DO(check_frame_at_line(index, line1, from1));
    DO(check_frame_at_line(index, line2, from2));
    DO(check_frame_at_line(index, method_line, resolve));
  }

  void check_struct_this_frames(size_t index, const char* method_name,
    size_t struct_line)
  {
    std::string inherited =
      std::string("in method '") + method_name + "' inherited by S from T";
    std::string resolve =
      std::string("giving S its own '") + method_name + "' resolves this";
    DO(check_info_count(index, 2));
    DO(check_frame_at_line(index, struct_line, inherited.c_str()));
    DO(check_frame_at_line(index, struct_line, resolve.c_str()));
  }

  void check_body_and_no_body(size_t index, size_t class_line,
    size_t body_line, size_t decl_line)
  {
    DO(check_error_line(index, class_line));
    DO(check_info_count(index, 2));
    DO(check_frame_at_line(index, body_line, "it has a body here"));
    DO(check_frame_at_line(index, decl_line, "and it has none here"));
  }
};

TEST_F(ProvidedMethodErrorsTest, ExprErrorHidesTwoSetsConflict)
{
  const char* src =
    "primitive Name\n"
    "  fun apply[X](): String =>\n"
    "    iftype X <: U8 then \"u8\" else \"other\" end\n"
    "trait T[A: Any val]\n"
    "  fun label(): String => Name[A]()\n"
    "trait S1 is T[U8]\n"
    "trait S2 is T[String]\n"
    "class C is (S1 & S2)\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U8 = \"not a number\"\n"
    "    C.label()\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "flow", errs));
  DO(check_error_line(0, 12));
  DO(check_info_count(0, 1));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val^"));
}

TEST_F(ProvidedMethodErrorsTest, TwoSetsOfTypeArgumentsSingleErrorCases)
{
  struct Case
  {
    const char* name;
    const char* src;
    const char* err;
    size_t err_line;
    const char* from1;
    size_t line1;
    const char* from2;
    size_t line2;
    const char* resolve;
    size_t method_line;
    const char* extra_frame;
  } const cases[] = {
    {"generic_class_provided_with_differing_arguments",
      "trait T[A: Any val]\n"
      "  fun label(): String => \"t\"\n"
      "class C[X: Any val] is (T[X] & T[U8])\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C[U8].label()\n",
      "C can't take T's method 'label' under two sets of type arguments, "
      "T[X val] and T[U8 val]",
      3, "T[X val] comes from here", 3, "T[U8 val] comes from here", 3,
      "the method is here; giving C its own 'label' resolves this", 2, NULL},
    {"interface_provided_with_differing_arguments",
      "interface T[A: Any val]\n"
      "  fun label(): String => \"t\"\n"
      "interface S1 is T[U8]\n"
      "interface S2 is T[String]\n"
      "class C is (S1 & S2)\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.label()\n",
      "C can't take T's method 'label' under two sets of type arguments, "
      "T[U8 val] and T[String val]",
      5, "T[U8 val] comes from here", 5, "T[String val] comes from here", 5,
      "the method is here; giving C its own 'label' resolves this", 2, NULL},
    {"method_group_specialization_differing_arguments",
      "trait U[X: Any val]\n"
      "  fun g[A: Any val](a: A): String => \"u-plain\"\n"
      "  fun g[A: Any val](a: A): String iftype A <: U32 val =>\n"
      "    iftype X <: String then \"X is String\" else \"X is not String\""
      " end\n"
      "trait V is U[String]\n"
      "  fun g[A: Any val](a: A): String => \"v-plain\"\n"
      "class E is (V & U[U8])\n"
      "  new create() => None\n"
      "  fun g[A: Any val](a: A): String => \"e-plain\"\n"
      "actor Main\n"
      "  new create(env: Env) => E.g[U32](1)\n",
      "E can't take U's method 'g' under two sets of type arguments, "
      "U[String val] and U[U8 val]",
      7, "U[String val] comes from here", 7, "U[U8 val] comes from here", 7,
      "the method is here; giving E its own 'g' with this guard resolves this",
      3, NULL},
    {"object_literal_differing_arguments",
      "trait T[A: Any val]\n"
      "  fun label(): String => \"t\"\n"
      "trait S1 is T[U8]\n"
      "trait S2 is T[String]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object is (S1 & S2) end\n"
      "    o.label()\n",
      "an object literal can't take T's method 'label' under two sets of type "
      "arguments, T[U8 val] and T[String val]",
      7, "T[U8 val] comes from here", 7, "T[String val] comes from here", 7,
      "the method is here; giving an object literal its own 'label' resolves "
      "this",
      2, NULL},
    {"provider_before_subtrait_differing_arguments",
      "class C is S\n"
      "  new create() => None\n"
      "trait T[X: Any val]\n"
      "  fun f(): String => iftype X <: U8 then \"u8\" else \"other\" end\n"
      "trait S1 is T[U8]\n"
      "trait S2 is T[String]\n"
      "trait S is (S1 & S2)\n"
      "actor Main\n"
      "  new create(env: Env) => C.f()\n",
      "C can't take T's method 'f', because S provides it under two sets of "
      "type arguments, T[U8 val] and T[String val]",
      1, "T[U8 val] comes from here", 7, "T[String val] comes from here", 7,
      "the method is here; giving C its own 'f' resolves this", 4, NULL},
    {"subtrait_differing_arguments_reported_once",
      "trait T[X: Any val]\n"
      "  fun f(): String => iftype X <: U8 then \"u8\" else \"other\" end\n"
      "trait S1 is T[U8]\n"
      "trait S2 is T[String]\n"
      "trait S is (S1 & S2)\n"
      "class C is S\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.f()\n",
      "C can't take T's method 'f', because S provides it under two sets of "
      "type arguments, T[U8 val] and T[String val]",
      6, "T[U8 val] comes from here", 5, "T[String val] comes from here", 5,
      "the method is here; giving C its own 'f' resolves this", 2, NULL},
    {"class_and_twice_by_subtrait",
      "trait T[A: Any val, B: Any val]\n"
      "  fun m(): String => iftype B <: U32 val then \"u32\" else \"other\""
      " end\n"
      "trait S is (T[U8, U16] & T[U16, U16])\n"
      "class C is (T[U8, U32] & S)\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "C can't take T's method 'm', because S provides it under two sets of "
      "type arguments, T[U8 val, U16 val] and T[U16 val, U16 val]",
      4, "T[U8 val, U16 val] comes from here", 3,
      "T[U16 val, U16 val] comes from here", 3,
      "the method is here; giving C its own 'm' resolves this", 2, NULL},
    {"directly_and_through_subtrait",
      "primitive Name\n"
      "  fun apply[X](): String =>\n"
      "    iftype X <: U8 then \"u8\" else \"other\" end\n"
      "trait T[A: Any val]\n"
      "  fun label(): String => Name[A]()\n"
      "trait S2 is T[String]\n"
      "class C1 is (T[U8] & S2)\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C1.label()\n",
      "C1 can't take T's method 'label' under two sets of type arguments, "
      "T[U8 val] and T[String val]",
      7, "T[U8 val] comes from here", 7, "T[String val] comes from here", 7,
      "the method is here; giving C1 its own 'label' resolves this", 5, NULL},
    {"literal_typed_by_argument",
      "trait T[A: (Real[A] val & Unsigned)]\n"
      "  fun describe(x: A): String\n"
      "  fun m(): String => describe(1)\n"
      "class C is (T[U8] & T[U16])\n"
      "  new create() => None\n"
      "  fun describe(x: (U8 | U16)): String =>\n"
      "    match x\n"
      "    | let _: U8 => \"u8\"\n"
      "    | let _: U16 => \"u16\"\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "C can't take T's method 'm' under two sets of type arguments, "
      "T[U8 val] and T[U16 val]",
      4, "T[U8 val] comes from here", 4, "T[U16 val] comes from here", 4,
      "the method is here; giving C its own 'm' resolves this", 3, NULL},
    {"several_methods_reported_once_with_count_note",
      "trait T[A: Any val]\n"
      "  fun a(): String => \"a\"\n"
      "  fun b(): String => \"b\"\n"
      "  fun c(): String => \"c\"\n"
      "trait S1 is T[U8]\n"
      "trait S2 is T[String]\n"
      "class C is (S1 & S2)\n"
      "  new create() => None\n"
      "  fun b(): String => \"own b\"\n"
      "actor Main\n"
      "  new create(env: Env) => C.a()\n",
      "C can't take T's method 'a' under two sets of type arguments, "
      "T[U8 val] and T[String val]",
      7, "T[U8 val] comes from here", 7, "T[String val] comes from here", 7,
      "the method is here; giving C its own 'a' resolves this", 2,
      "C takes 1 more of T's methods this way, and needs its own definition "
      "of each"},
    {"method_not_using_type_arguments",
      "trait T[A: Any val]\n"
      "  fun name(): String => \"n\"\n"
      "trait TA is T[U8]\n"
      "trait TB is T[U16]\n"
      "class C is (TA & TB)\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.name()\n",
      "C can't take T's method 'name' under two sets of type arguments, "
      "T[U8 val] and T[U16 val]",
      5, "T[U8 val] comes from here", 5, "T[U16 val] comes from here", 5,
      "the method is here; giving C its own 'name' resolves this", 2, NULL}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(c.src, "flow", errs));
    DO(check_error_line(0, c.err_line));
    DO(check_two_sets_frames(0, c.from1, c.line1, c.from2, c.line2,
      c.resolve, c.method_line, c.extra_frame != NULL ? 1 : 0));
    if(c.extra_frame != NULL)
      DO(check_frame_at_line(0, c.err_line, c.extra_frame));
  }
}

TEST_F(ProvidedMethodErrorsTest, GenericSubtraitTwoSetsRejectedWhenUnified)
{
  const char* src =
    "trait Gen[A: Any val]\n"
    "  fun label(): String => \"gen\"\n"
    "trait Pair[A: Any val, B: Any val] is (Gen[A] & Gen[B])\n"
    "trait Same is Pair[U8, U8]\n"
    "class Direct is Pair[U8, U8]\n"
    "  new create() => None\n"
    "primitive Through is Same\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Direct.label()\n"
    "    Through.label()\n";

  const char* errs[] = {
    "Direct can't take Gen's method 'label', because Pair provides it under "
    "two sets of type arguments, Gen[A val] and Gen[B val]",
    "Through can't take Gen's method 'label', because Pair provides it under "
    "two sets of type arguments, Gen[A val] and Gen[B val]",
    NULL
  };
  DO(test_expected_errors(src, "flow", errs));
  DO(check_error_line(0, 5));
  DO(check_two_sets_frames(0, "Gen[A val] comes from here", 3,
    "Gen[B val] comes from here", 3,
    "the method is here; giving Direct its own 'label' resolves this", 2));
  DO(check_error_line(1, 7));
  DO(check_two_sets_frames(1, "Gen[A val] comes from here", 3,
    "Gen[B val] comes from here", 3,
    "the method is here; giving Through its own 'label' resolves this", 2));
}

TEST_F(ProvidedMethodErrorsTest, TwoSetsReportedInProvidesListOrder)
{
  const char* src =
    "primitive Name\n"
    "  fun apply[X](): String =>\n"
    "    iftype X <: U8 then \"u8\" else \"other\" end\n"
    "trait T[A: Any val]\n"
    "  fun label(): String => Name[A]()\n"
    "trait S1 is T[U8]\n"
    "trait S2 is T[String]\n"
    "class C1 is (S1 & S2)\n"
    "  new create() => None\n"
    "class C2 is (S2 & S1)\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C1.label()\n"
    "    C2.label()\n";

  const char* errs[] = {
    "C1 can't take T's method 'label' under two sets of type arguments, "
    "T[U8 val] and T[String val]",
    "C2 can't take T's method 'label' under two sets of type arguments, "
    "T[String val] and T[U8 val]",
    NULL
  };
  DO(test_expected_errors(src, "flow", errs));
  DO(check_error_line(0, 8));
  DO(check_two_sets_frames(0, "T[U8 val] comes from here", 8,
    "T[String val] comes from here", 8,
    "the method is here; giving C1 its own 'label' resolves this", 5));
  DO(check_error_line(1, 10));
  DO(check_two_sets_frames(1, "T[String val] comes from here", 10,
    "T[U8 val] comes from here", 10,
    "the method is here; giving C2 its own 'label' resolves this", 5));
}

TEST_F(ProvidedMethodErrorsTest, StructInheritingThisAsValueRejected)
{
  struct Case
  {
    const char* name;
    const char* src;
    size_t err_line;
    size_t err_pos;
    const char* method_name;
    size_t struct_line;
  } const cases[] = {
    {"chain_on_this",
      "trait T\n"
      "  fun name(): String => \"t\"\n"
      "  fun touch() => None\n"
      "  fun me(): T box => this.>touch()\n"
      "struct S is T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => S.me().name()\n",
      4, 0, "me", 5},
    {"let_bound_to_let_bound_to_this",
      "trait T\n"
      "  fun n(): String => \"n\"\n"
      "  fun f(): String =>\n"
      "    let x = this\n"
      "    let y = x\n"
      "    y.n()\n"
      "struct S is T\n"
      "  new create() => None\n"
      "  fun n(): String => \"s\"\n"
      "actor Main\n"
      "  new create(env: Env) => S.f()\n",
      4, 0, "f", 7},
    {"let_with_written_type_bound_to_chain",
      "trait T\n"
      "  fun n(): String => \"n\"\n"
      "  fun f(): String =>\n"
      "    let x: T box = this.>n()\n"
      "    x.n()\n"
      "struct S is T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => S.f()\n",
      4, 0, "f", 6},
    {"let_with_written_type_bound_to_this",
      "trait T\n"
      "  fun n(): String => \"n\"\n"
      "  fun f(): String =>\n"
      "    let x: T box = this\n"
      "    x.n()\n"
      "struct S is T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => S.f()\n",
      4, 0, "f", 6},
    {"let_with_written_type_compared_with_is",
      "trait T\n"
      "  fun f(): Bool =>\n"
      "    let x: T box = this\n"
      "    x is this\n"
      "struct S is T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => S.f()\n",
      3, 0, "f", 5},
    {"this_passed_as_value",
      "primitive P\n"
      "  fun apply(t: T box): String => t.n()\n"
      "trait T\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): String =>\n"
      "    P(this)\n"
      "struct S is T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => S.n()\n",
      6, 0, "m", 7},
    {"this_returned_as_value",
      "trait T\n"
      "  fun name(): String => \"t\"\n"
      "  fun me(): T box => this\n"
      "struct S is T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => S.me().name()\n",
      3, 0, "me", 4},
    {"this_used_twice_reported_once_at_first",
      "trait T\n"
      "  fun twice(): (T box, T box) => (this, this)\n"
      "struct S is T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => S.twice()\n",
      2, 35, "twice", 3}
  };

  const char* errs[] = {
    "a struct can't inherit a method that uses 'this' as a value",
    NULL
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    DO(test_expected_errors(c.src, "flow", errs));
    if(c.err_pos != 0)
      DO(check_error_at(0, c.err_line, c.err_pos));
    else
      DO(check_error_line(0, c.err_line));
    DO(check_struct_this_frames(0, c.method_name, c.struct_line));
  }
}

TEST_F(ProvidedMethodErrorsTest, StructDigestofThisInExpressionRejected)
{
  const char* src =
    "trait T\n"
    "  fun in_tuple(): USize => digestof (this, U8(1))\n"
    "  fun in_branch(): USize => digestof if true then this else this end\n"
    "struct S is T\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = S\n"
    "    s.in_tuple()\n"
    "    s.in_branch()\n";

  const char* errs[] = {
    "a struct can't inherit a method that uses 'this' as a value",
    "a struct can't inherit a method that uses 'this' as a value",
    NULL
  };
  DO(test_expected_errors(src, "flow", errs));
  DO(check_error_at(0, 2, 38));
  DO(check_struct_this_frames(0, "in_tuple", 4));
  DO(check_error_at(1, 3, 51));
  DO(check_struct_this_frames(1, "in_branch", 4));
}

TEST_F(ProvidedMethodErrorsTest, ProvidedWithAndWithoutBodyRejected)
{
  struct Case
  {
    const char* name;
    const char* pass;
    const char* src;
    const char* err;
    size_t class_line;
    size_t body_line;
    size_t decl_line;
  } const cases[] = {
    {"interface_declaring_method_beside_trait_body", "traits",
      "trait T[A: Any val]\n"
      "  fun m(): String => \"t\"\n"
      "interface S is (T[U8] & T[U16])\n"
      "  fun m(): String\n"
      "class C is (S & T[U8])\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "method 'm' is provided both with and without a body, "
      "local disambiguation required",
      5, 2, 4},
    {"subtrait_declaring_method_beside_other_type_args", "traits",
      "trait T[A: Any val]\n"
      "  fun m(): String => iftype A <: U8 then \"u8\" else \"other\" end\n"
      "trait S is T[U16]\n"
      "  fun m(): String\n"
      "class C is (S & T[U8])\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "method 'm' is provided both with and without a body, "
      "local disambiguation required",
      5, 2, 4},
    {"subtrait_declaring_method_leaves_two_sets", "flow",
      "trait T[A: Any val]\n"
      "  fun m(): String => \"t\"\n"
      "trait S is T[U16]\n"
      "  fun m(): String\n"
      "class C is (S & T[U8] & T[U32])\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "method 'm' is provided both with and without a body, "
      "local disambiguation required",
      5, 2, 4},
    {"subtrait_declaring_method_two_levels_down", "traits",
      "trait T[A: Any val]\n"
      "  fun m(): String => iftype A <: U8 then \"u8\" else \"other\" end\n"
      "trait S1 is T[U16]\n"
      "  fun m(): String\n"
      "trait S2 is S1\n"
      "class C is (S2 & T[U8])\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "method 'm' is provided both with and without a body, "
      "local disambiguation required",
      6, 2, 4},
    {"differing_defaults_through_two_subtraits", "traits",
      "trait T\n"
      "  fun f(x: U8 = 1): U8\n"
      "trait S1 is T\n"
      "  fun f(x: U8 = 1): U8 => x\n"
      "trait S2 is T\n"
      "  fun f(x: U8 = 2): U8\n"
      "class C is (S1 & S2)\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.f()\n",
      "method 'f' is provided both with and without a body, "
      "local disambiguation required",
      7, 4, 6}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(c.src, c.pass, errs));
    DO(check_body_and_no_body(0, c.class_line, c.body_line, c.decl_line));
  }
}

TEST_F(ProvidedMethodErrorsTest,
  SubtraitDeclaringMethodBesideTraitBodyTwoClasses)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun m(): String => \"t\"\n"
    "trait S is (T[U8] & T[U16])\n"
    "  fun m(): String\n"
    "trait U is T[U8]\n"
    "class C1 is (S & T[U32])\n"
    "  new create() => None\n"
    "class C2 is (S & U)\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C1.m()\n"
    "    C2.m()\n";

  const char* err =
    "method 'm' is provided both with and without a body, "
    "local disambiguation required";
  const char* errs[] = {err, err, NULL};
  DO(test_expected_errors(src, "traits", errs));
  DO(check_body_and_no_body(0, 6, 2, 4));
  DO(check_body_and_no_body(1, 8, 2, 4));
}

TEST_F(ProvidedMethodErrorsTest,
  LambdaCaptureMismatchInTraitDefaultReportedOnce)
{
  struct Case
  {
    const char* name;
    const char* lib;
    const char* src;
    size_t err_line;
    const char* frame_msg;
    const char* source_sub;
  } const cases[] = {
    {"class_before_trait", NULL,
      "class C is Foo\n"
      "  new create() => None\n"
      "  fun g(): U8 => 7\n"
      "trait Foo\n"
      "  fun g(): U8 ?\n"
      "  fun f(): U8 =>\n"
      "    let me = this\n"
      "    let h = {()(m: U8 = me, me): U8 ? => me.g()?}\n"
      "    try h()? else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) => C.f()\n",
      8, "Foo ref is not a subtype of U8 val^", NULL},
    {"no_inheritor", NULL,
      "trait Foo\n"
      "  fun g(): U8 ?\n"
      "  fun f(): U8 =>\n"
      "    let me = this\n"
      "    let h = {()(m: U8 = me, me): U8 ? => me.g()?}\n"
      "    try h()? else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      5, "Foo ref is not a subtype of U8 val^", NULL},
    {"one_inheritor", NULL,
      "trait Foo\n"
      "  fun g(): U8 ?\n"
      "  fun f(): U8 =>\n"
      "    let me = this\n"
      "    let h = {()(m: U8 = me, me): U8 ? => me.g()?}\n"
      "    try h()? else 0 end\n"
      "class C is Foo\n"
      "  new create() => None\n"
      "  fun g(): U8 => 7\n"
      "actor Main\n"
      "  new create(env: Env) => C.f()\n",
      5, "Foo ref is not a subtype of U8 val^", NULL},
    {"two_inheritors", NULL,
      "trait Foo\n"
      "  fun g(): U8 ?\n"
      "  fun f(): U8 =>\n"
      "    let me = this\n"
      "    let h = {()(m: U8 = me, me): U8 ? => me.g()?}\n"
      "    try h()? else 0 end\n"
      "class C1 is Foo\n"
      "  new create() => None\n"
      "  fun g(): U8 => 7\n"
      "class C2 is Foo\n"
      "  new create() => None\n"
      "  fun g(): U8 => 8\n"
      "actor Main\n"
      "  new create(env: Env) => C1.f(); C2.f()\n",
      5, "Foo ref is not a subtype of U8 val^", NULL},
    {"cross_package_private_type",
      "primitive _L\n"
      "  fun x(): String => \"lib._L\"\n"
      "trait T\n"
      "  fun foo(): _L => _L\n"
      "  fun bar(): String =>\n"
      "    let me = this\n"
      "    let f = {()(m: U8 = me, me): String => me.foo().x()}\n"
      "    f()\n",
      "use l = \"lib\"\n"
      "class C is l.T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.bar()\n",
      7, "T ref is not a subtype of U8 val^", "me.foo().x()"},
    {"cross_package_public_type",
      "primitive L\n"
      "  fun x(): String => \"lib.L\"\n"
      "trait T\n"
      "  fun foo(): L => L\n"
      "  fun bar(): String =>\n"
      "    let me = this\n"
      "    let f = {()(m: U8 = me, me): String => me.foo().x()}\n"
      "    f()\n",
      "use l = \"lib\"\n"
      "class C is l.T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.bar()\n",
      7, "T ref is not a subtype of U8 val^", "me.foo().x()"},
    {"cross_package_unused_trait",
      "primitive L\n"
      "  fun x(): String => \"lib.L\"\n"
      "trait T\n"
      "  fun foo(): L => L\n"
      "  fun bar(): String =>\n"
      "    let me = this\n"
      "    let f = {()(m: U8 = me, me): String => me.foo().x()}\n"
      "    f()\n",
      "use l = \"lib\"\n"
      "actor Main\n"
      "  new create(env: Env) => l.L.x()\n",
      7, "T ref is not a subtype of U8 val^", "me.foo().x()"}
  };

  const char* errs[] = {"right side must be a subtype of left side", NULL};

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    if(c.lib != NULL)
      add_module("lib", c.lib);

    DO(test_expected_errors(c.src, "expr", errs));
    if(c.source_sub != NULL)
      DO(check_error_source(0, c.err_line, c.source_sub));
    else
      DO(check_error_line(0, c.err_line));
    DO(check_info_count(0, 1));
    DO(check_frame_exact(0, c.frame_msg));
    DO(check_no_frame_contains(0, "inherited by"));
  }
}

TEST_F(ProvidedMethodErrorsTest, TraitLiteralErrorReportedOnce)
{
  struct Case
  {
    const char* name;
    const char* src;
    const char* err;
    size_t err_line;
    size_t info_count;
    const char* frame_msg;
  } const cases[] = {
    {"capturing_one_inheritor",
      "trait T\n"
      "  fun m(): Any val =>\n"
      "    let v: U8 = 1\n"
      "    object val fun k(): String => v.add(1) end\n"
      "class C is T\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "function body isn't the result type", 4, 3,
      "function return type: String val"},
    {"capturing_two_inheritors",
      "trait T\n"
      "  fun m(): Any val =>\n"
      "    let v: U8 = 1\n"
      "    object val fun k(): String => v.add(1) end\n"
      "class C1 is T\n"
      "class C2 is T\n"
      "actor Main\n"
      "  new create(env: Env) => C1.m(); C2.m()\n",
      "function body isn't the result type", 4, 3,
      "function return type: String val"},
    {"non_capturing_class_first",
      "class C is T\n"
      "trait T\n"
      "  fun m(): Any val => object val fun k(): U8 => \"x\" end\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "function body isn't the result type", 3, 3,
      "function return type: U8 val"},
    {"non_capturing_trait_first",
      "trait T\n"
      "  fun m(): Any val => object val fun k(): U8 => \"x\" end\n"
      "class C is T\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "function body isn't the result type", 2, 3,
      "function return type: U8 val"},
    {"non_capturing_two_inheritors",
      "trait T\n"
      "  fun m(): Any val => object val fun k(): U8 => \"x\" end\n"
      "class C1 is T\n"
      "class C2 is T\n"
      "actor Main\n"
      "  new create(env: Env) => C1.m(); C2.m()\n",
      "function body isn't the result type", 2, 3,
      "function return type: U8 val"},
    {"unreachable_case_class_first",
      "class G[A: Any val] is T[A]\n"
      "  new create() => None\n"
      "trait T[A: Any val]\n"
      "  fun m(x: (A | None)): T[A] ref =>\n"
      "    object ref is T[A]\n"
      "      fun k(y: U8): String =>\n"
      "        match y\n"
      "        | let u: U8 => \"u\"\n"
      "        | let v: U8 => \"v\"\n"
      "        end\n"
      "    end\n"
      "  fun k(y: U8): String => \"t\"\n"
      "actor Main\n"
      "  new create(env: Env) => G[U8].m(None).k(1)\n",
      "match contains unreachable cases", 7, 1,
      "first unreachable case expression"},
    {"unreachable_case_trait_first",
      "trait T[A: Any val]\n"
      "  fun m(x: (A | None)): T[A] ref =>\n"
      "    object ref is T[A]\n"
      "      fun k(y: U8): String =>\n"
      "        match y\n"
      "        | let u: U8 => \"u\"\n"
      "        | let v: U8 => \"v\"\n"
      "        end\n"
      "    end\n"
      "  fun k(y: U8): String => \"t\"\n"
      "class G[A: Any val] is T[A]\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => G[U8].m(None).k(1)\n",
      "match contains unreachable cases", 5, 1,
      "first unreachable case expression"}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(c.src, "expr", errs));
    DO(check_error_line(0, c.err_line));
    DO(check_info_count(0, c.info_count));
    DO(check_frame_exact(0, c.frame_msg));
    DO(check_no_frame_contains(0, "inherited by"));
  }
}

TEST_F(ProvidedMethodErrorsTest, TraitLiteralOverrideAndExhaustiveMatchErrors)
{
  {
    SCOPED_TRACE("growing_trait_with_wrong_type_literal_override");
    const char* src =
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "trait T2 is T[U8]\n"
      "  fun m(): T[Array[U8] val] val\n"
      "class val G is T2\n"
      "  new val create() => None\n"
      "  fun m(): T[Array[U8] val] val => H\n"
      "  fun n(): String => \"G\"\n"
      "class val H is T[Array[U8] val]\n"
      "  new val create() => None\n"
      "  fun m(): T[Array[Array[U8] val] val] val =>\n"
      "    object val is T[Array[Array[U8] val] val]\n"
      "      fun n(): String => \"x\"\n"
      "      fun m(): T[Array[Array[Array[U8] val] val] val] val => this\n"
      "    end\n"
      "  fun n(): String => \"H\"\n"
      "actor Main\n"
      "  new create(env: Env) => G.m().n()\n";

    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(src, "expr", errs));
    DO(check_error_line(0, 15));
    DO(check_info_count(0, 3));
    DO(check_frame_exact(0,
      "function return type: T[Array[Array[Array[U8 val] val] val] val] val"));
    DO(check_frame_exact(0, "function body type: object literal val"));
    DO(check_frame_exact(0,
      "object literal val does not implement trait "
      "T[Array[Array[Array[U8 val] val] val] val] val"));
  }

  {
    SCOPED_TRACE("subtrait_literal_with_wrong_type_override");
    TearDown();
    SetUp();
    const char* src =
      "trait T[A: Any val]\n"
      "  fun n(): String => \"T\"\n"
      "  fun m(): T[Array[A] val] val => object val is S[Array[A] val] end\n"
      "trait S[A: Any val] is T[A]\n"
      "class val C is T[U8]\n"
      "  new val create() => None\n"
      "  fun m(): T[Array[U8] val] val => C\n"
      "actor Main\n"
      "  new create(env: Env) => C.m().m().n()\n";

    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(src, "expr", errs));
    DO(check_error_line(0, 7));
    DO(check_info_count(0, 3));
    DO(check_frame_exact(0, "function return type: T[Array[U8 val] val] val"));
    DO(check_frame_exact(0, "function body type: C val^"));
    DO(check_frame_exact(0,
      "C val^ does not implement trait T[Array[U8 val] val] val"));
  }

  {
    SCOPED_TRACE("exhaustive_match_in_trait_literal_uses_trait_types");
    TearDown();
    SetUp();
    const char* src =
      "interface Runner\n"
      "  fun apply(): None\n"
      "trait T\n"
      "  fun v(): (U8 | String)\n"
      "  fun mk(): Runner val =>\n"
      "    let x = v()\n"
      "    object val is Runner\n"
      "      fun apply(): None =>\n"
      "        match \\exhaustive\\ x\n"
      "        | let u: U8 => None\n"
      "        end\n"
      "    end\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun v(): U8 => 1\n"
      "actor Main\n"
      "  new create(env: Env) => C.mk()()\n";

    const char* errs[] = {
      "match marked \\exhaustive\\ is not exhaustive", NULL};
    DO(test_expected_errors(src, "expr", errs));
    DO(check_error_line(0, 9));
    DO(check_info_count(0, 0));
  }
}

TEST_F(ProvidedMethodErrorsTest, ProvidedMethodDiagnosticsReportedOnceNoNote)
{
  struct Case
  {
    const char* name;
    const char* pass;
    const char* src;
    const char* err;
    size_t err_line;
    size_t info_count;
    const char* frame_msg;
  } const cases[] = {
    {"assignment_error_in_trait", "expr",
      "trait T\n"
      "  fun m(): Any val => let x: U8 = \"x\"; x\n"
      "class C1 is T\n"
      "class C2 is T\n"
      "actor Main\n"
      "  new create(env: Env) => C1.m(); C2.m()\n",
      "right side must be a subtype of left side", 2, 1,
      "String val is not a subtype of U8 val^"},
    {"default_of_other_class_checked_from_inherited_code", "expr",
      "class C is T\n"
      "  new create() => None\n"
      "trait T\n"
      "  fun f(): U8 => D.g()\n"
      "class D\n"
      "  new create() => None\n"
      "  fun g(x: U8 = \"not a U8\"): U8 => x\n"
      "actor Main\n"
      "  new create(env: Env) => C.f()\n",
      "default argument is not a subtype of the parameter type", 7, 1,
      "String val is not a subtype of U8 val^"},
    {"error_beside_object_literal", "expr",
      "trait T\n"
      "  fun m(): Any val =>\n"
      "    let v: U8 = 1\n"
      "    let w: U8 = \"x\"\n"
      "    object val fun k(): U8 => v end\n"
      "class C is T\n"
      "actor Main\n"
      "  new create(env: Env) => C.m()\n",
      "right side must be a subtype of left side", 4, 1,
      "String val is not a subtype of U8 val^"},
    {"error_in_called_trait_default_argument", "verify",
      "trait Foo[A: Any val]\n"
      "  fun f(s: String = try \"x\" else \"y\" end): String => s\n"
      "class Bar is Foo[String]\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => Bar.f()\n",
      "try expression never results in an error", 2, 0, NULL},
    {"error_in_trait_body_two_primitives", "expr",
      "trait T\n"
      "  fun f(): U8 => \"x\"\n"
      "primitive P1 is T\n"
      "primitive P2 is T\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      "function body isn't the result type", 2, 3,
      "String val is not a subtype of U8 val"},
    {"final_signature_error_in_trait", "verify",
      "trait T\n"
      "  fun ref _final() => None\n"
      "class C1 is T\n"
      "  new create() => None\n"
      "class C2 is T\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      "a _final method must use box as the receiver capability", 2, 0, NULL},
    {"literal_in_trait_guarded_method", "verify",
      "interface Runner\n"
      "  fun apply(): U8\n"
      "trait T[A: Any val]\n"
      "  fun mk(): Runner val => "
      "object val is Runner fun apply(): U8 => 0 end\n"
      "  fun mk(): Runner val iftype A <: U8 val =>\n"
      "    object val is Runner\n"
      "      fun apply(): U8 =>\n"
      "        try 1 else 2 end\n"
      "    end\n"
      "primitive P is T[String]\n"
      "actor Main\n"
      "  new create(env: Env) => P.mk()()\n",
      "try expression never results in an error", 8, 0, NULL},
    {"redundant_try_in_overriding_class_default", "verify",
      "trait T\n"
      "  fun g(x: U8 = 1): U8\n"
      "  fun h(): U8 => g()\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun g(x: U8 = try 3 else 4 end): U8 => x\n"
      "actor Main\n"
      "  new create(env: Env) => C.h()\n",
      "try expression never results in an error", 6, 0, NULL},
    {"shadowed_guard_in_trait", "verify",
      "trait T[A: Any val]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: U8 val => 1\n"
      "  fun f(): U8 iftype A <: U8 val => 2\n"
      "class C1 is T[U8]\n"
      "class C2 is T[U16]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      "specialization is unreachable because a previous guard matches all the "
      "same types",
      4, 1, "this guard shadows the unreachable specialization"},
    {"verify_error_in_trait_method", "verify",
      "trait T\n"
      "  fun f(): U8 => try 1 else 2 end\n"
      "class C1 is T\n"
      "class C2 is T\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      "try expression never results in an error", 2, 0, NULL},
    {"bad_default_at_trait_two_inheritors", "expr",
      "trait T\n"
      "  fun f(x: U8 = \"s\"): U8 => x\n"
      "class C1 is T\n"
      "class C2 is T\n"
      "actor Main\n"
      "  new create(env: Env) => C1.f(); C2.f()\n",
      "default argument is not a subtype of the parameter type", 2, 1,
      "String val is not a subtype of U8 val^"},
    {"default_calling_own_method_at_trait", "expr",
      "trait T\n"
      "  fun name(): String => \"T\"\n"
      "  fun f(x: String = name()): String => x\n"
      "class C is T\n"
      "  fun name(): String => \"C\"\n"
      "actor Main\n"
      "  fun name(): String => \"Main\"\n"
      "  new create(env: Env) => C.f()\n",
      "can't reference 'this' in a default argument", 3, 0, NULL},
    {"impossible_pattern_in_class_default", "expr",
      "trait T\n"
      "  fun g(x: U8 = 1): U8\n"
      "  fun h(): U8 => g()\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun g(x: U8 = match U8(3) | let s: String => 9 else 4 end): U8 => x\n"
      "actor Main\n"
      "  new create(env: Env) => C.h()\n",
      "this pattern can never match", 6, 3,
      "U8 val^ cannot match String val^: String isn't a subtype of U8"}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(c.src, c.pass, errs));
    DO(check_error_line(0, c.err_line));
    DO(check_info_count(0, c.info_count));
    if(c.frame_msg != NULL)
      DO(check_frame_exact(0, c.frame_msg));
    DO(check_no_frame_contains(0, "inherited by"));
  }
}

TEST_F(ProvidedMethodErrorsTest, ProviderNotesForInheritedFinalAndInit)
{
  {
    SCOPED_TRACE("final_provided_to_generic_primitive");
    const char* src =
      "trait val Foo\n"
      "  fun _final() => None\n"
      "primitive P[A] is Foo\n"
      "actor Main\n"
      "  new create(env: Env) => P[U8]\n";

    const char* errs[] = {
      "a primitive with type parameters cannot have a _final method",
      NULL
    };
    DO(test_expected_errors(src, "verify", errs));
    DO(check_error_line(0, 2));
    DO(check_info_count(0, 1));
    DO(check_frame_at_line(0, 3, "in method '_final' inherited by P from Foo"));
  }

  {
    SCOPED_TRACE("final_provided_to_struct");
    TearDown();
    SetUp();
    const char* src =
      "trait Foo\n"
      "  fun _final() => None\n"
      "struct S is Foo\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => S\n";

    const char* errs[] = {"a struct cannot have a _final method", NULL};
    DO(test_expected_errors(src, "verify", errs));
    DO(check_error_line(0, 2));
    DO(check_info_count(0, 1));
    DO(check_frame_at_line(0, 3, "in method '_final' inherited by S from Foo"));
  }

  {
    SCOPED_TRACE("provider_note_points_at_provides_entry");
    TearDown();
    SetUp();
    const char* src =
      "trait Other\n"
      "trait T\n"
      "  fun ref _init() => None\n"
      "trait S is T\n"
      "primitive P is (Other & S)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    const char* errs[] = {
      "a primitive _init method must use box as the receiver capability",
      NULL
    };
    DO(test_expected_errors(src, "verify", errs));
    DO(check_error_line(0, 3));
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0, "in method '_init' inherited by P from T", 5, 25));
  }
}

TEST_F(ProvidedMethodErrorsTest, OrderOfOwnAndLibTraitErrors)
{
  add_module("lib",
    "trait Foo\n"
    "  fun f(): U8 => \"lib\"\n");

  const char* src =
    "use l = \"lib\"\n"
    "class Bar is l.Foo\n"
    "  fun g(): U8 => \"main\"\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_source(0, 3, "\"main\""));
  DO(check_info_count(0, 3));
  DO(check_no_frame_contains(0, "inherited by"));
  DO(check_error_source(1, 2, "\"lib\""));
  DO(check_info_count(1, 3));
  DO(check_no_frame_contains(1, "inherited by"));
}

TEST_F(ProvidedMethodErrorsTest, OtherPackagePrivateTypeInTraitLiteralRejected)
{
  add_module("lib",
    "primitive _Hidden\n"
    "  fun s(): String => \"hidden\"\n");

  const char* src =
    "use l = \"lib\"\n"
    "interface val Showable\n"
    "  fun show(): String\n"
    "trait val Foo\n"
    "  fun mk(): Showable val =>\n"
    "    object val is Showable\n"
    "      fun show(): String =>\n"
    "        let h: (l._Hidden | None) = None\n"
    "        \"x\"\n"
    "    end\n"
    "class val C is Foo\n"
    "  new val create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => C.mk().show()\n";

  const char* errs[] = {
    "can't access a private type from another module",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_source(0, 8, "l._Hidden"));
  DO(check_info_count(0, 0));
}
