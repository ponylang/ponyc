#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

// When the expr pass hits a fatal error, it stops checking later declarations;
// non-fatal errors allow checking to continue, and earlier errors remain.
class ExprFatalErrorsTest : public PassTest
{
protected:
  struct SingleErrorCase
  {
    const char* name;
    const char* src;
    bool is_as_error;
    size_t err_line;
  };

  void check_impossible_as(size_t index, size_t line)
  {
    DO(check_error_line(index, line));
    DO(check_info_count(index, 3));
    DO(check_frame_exact(index, "match type: U16 val^"));
    DO(check_frame_exact(index, "pattern type: Array[U8 val] ref"));
    DO(check_frame_exact(index,
      "U16 val^ cannot match Array[U8 val] ref: "
      "Array[U8 val] isn't a subtype of U16"));
  }

  void check_body_result_u8_string(size_t index, size_t line,
    const char* source_sub = NULL)
  {
    if(source_sub != NULL)
      DO(check_error_source(index, line, source_sub));
    else
      DO(check_error_line(index, line));
    DO(check_info_count(index, 3));
    DO(check_frame_exact(index, "function return type: U8 val"));
    DO(check_frame_exact(index, "function body type: String val"));
    DO(check_frame_exact(index, "String val is not a subtype of U8 val"));
  }

  template<size_t N>
  void run_single_error_cases(const SingleErrorCase (&cases)[N])
  {
    for(const SingleErrorCase& c : cases)
    {
      SCOPED_TRACE(c.name);
      TearDown();
      SetUp();
      if(c.is_as_error)
      {
        const char* errs[] = {"this pattern can never match", NULL};
        DO(test_expected_errors(c.src, "expr", errs));
        DO(check_impossible_as(0, c.err_line));
      } else {
        const char* errs[] = {"function body isn't the result type", NULL};
        DO(test_expected_errors(c.src, "expr", errs));
        DO(check_body_result_u8_string(0, c.err_line));
      }
    }
  }
};

TEST_F(ExprFatalErrorsTest, IsoAndUnionArrayStopsCheck)
{
  const SingleErrorCase cases[] = {
    {"as_error_in_iso_array",
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: Array[Any val] iso = [U16(1) as Array[U8]]\n"
      "    let y: U8 = \"later\"\n",
      true, 3},
    {"object_literal_error_in_iso_array",
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: Array[Any val] iso = [object val fun f(): U8 => \"x\" end]\n"
      "    let y: U8 = \"later\"\n",
      false, 3},
    {"lambda_error_in_iso_array",
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: Array[Any val] iso = [{(): U8 => \"x\"} val]\n"
      "    let y: U8 = \"later\"\n",
      false, 3},
    {"object_literal_own_body_error_in_iso_array",
      "class U\n"
      "  fun m(): Array[Any val] iso^ =>\n"
      "    [object val fun t(): U8 => U16(1) as Array[U8] end]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 3},
    {"object_literal_provided_trait_error_in_iso_array",
      "class U\n"
      "  fun m(): Array[Any val] iso^ => [object val is T end]\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 4},
    {"object_literal_provided_trait_error_in_union_array",
      "interface val Showable\n"
      "  fun show(): String\n"
      "class U\n"
      "  fun m(): (Array[T val] | Array[Showable val]) =>\n"
      "    [object val is T end]\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 7},
    {"object_literal_provided_trait_ordinary_error_in_iso_array",
      "class U\n"
      "  fun m(): Array[Any val] iso^ => [object val is T end]\n"
      "trait T\n"
      "  fun t(): U8 => \"x\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      false, 4}
  };

  DO(run_single_error_cases(cases));
}

TEST_F(ExprFatalErrorsTest, TraitLiteralSingleErrorContexts)
{
  const SingleErrorCase cases[] = {
    {"own_body_error_in_iso_array",
      "trait U\n"
      "  fun m(): Array[Any val] iso^ =>\n"
      "    [object val fun t(): U8 => U16(1) as Array[U8] end]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 3},
    {"provided_trait_error_in_addressof",
      "trait U\n"
      "  fun m() => addressof object val is T end\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 4},
    {"provided_trait_error_in_callee_default",
      "trait U\n"
      "  fun m(f: F) => f([\"a\"])\n"
      "class F\n"
      "  fun apply(a: Array[String], "
      "x: Any val = object val is T end): None =>\n"
      "    None\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 7},
    {"provided_trait_error_in_default_argument",
      "trait U\n"
      "  fun m1(): None => m2()\n"
      "  fun m2(x: Any val = object val is T end): None => None\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "class C is U\n"
      "actor Main\n"
      "  new create(env: Env) => C.m1()\n",
      true, 5},
    {"provided_trait_error_in_default_argument_main_first",
      "actor Main\n"
      "  new create(env: Env) => C.m1()\n"
      "class C is U\n"
      "trait U\n"
      "  fun m1(): None => m2()\n"
      "  fun m2(x: Any val = object val is T end): None => None\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n",
      true, 8},
    {"provided_trait_error_in_default_argument_trait_first",
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "trait U\n"
      "  fun m1(): None => m2()\n"
      "  fun m2(x: Any val = object val is T end): None => None\n"
      "class C is U\n"
      "actor Main\n"
      "  new create(env: Env) => C.m1()\n",
      true, 2},
    {"provided_trait_error_in_default_argument_two_callers",
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    C.m1()\n"
      "    C.m3()\n"
      "class C is U\n"
      "trait U\n"
      "  fun m1(): None => m2()\n"
      "  fun m3(): None => m2()\n"
      "  fun m2(x: Any val = object val is T end): None => None\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n",
      true, 11},
    {"provided_trait_error_in_iso_array",
      "trait U\n"
      "  fun m(): Array[Any val] iso^ => [object val is T end]\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 4},
    {"provided_trait_error_in_partial_application",
      "trait U\n"
      "  fun f(x: Any val): None => None\n"
      "  fun m() => this~f(object val is T end)\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 5},
    {"provided_trait_error_in_union_array",
      "interface val Showable\n"
      "  fun show(): String\n"
      "trait U\n"
      "  fun m(): (Array[T val] | Array[Showable val]) =>\n"
      "    [object val is T end]\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 7},
    {"provided_trait_ordinary_error_in_iso_array",
      "trait U\n"
      "  fun m(): Array[Any val] iso^ => [object val is T end]\n"
      "trait T\n"
      "  fun t(): U8 => \"x\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      false, 4}
  };

  DO(run_single_error_cases(cases));
}

TEST_F(ExprFatalErrorsTest, EarlierClassErrorReportedBeforeFatalDefaultLiteral)
{
  const char* src =
    "class E\n"
    "  fun e(): U8 => \"earlier\"\n"
    "trait U\n"
    "  fun m1(): None => m2()\n"
    "  fun m2(x: Any val = object val is T end): None => None\n"
    "trait T\n"
    "  fun t(): U8 => U16(1) as Array[U8]\n"
    "class C is U\n"
    "actor Main\n"
    "  new create(env: Env) => C.m1()\n";

  const char* errs[] = {
    "function body isn't the result type",
    "this pattern can never match",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_body_result_u8_string(0, 2));
  DO(check_impossible_as(1, 7));
}

TEST_F(ExprFatalErrorsTest, DefaultArgumentFatalStopsCheck)
{
  const SingleErrorCase cases[] = {
    {"as_error_reached_by_call",
      "trait U\n"
      "  fun m1(): None => m2()\n"
      "  fun m2(x: Any val = U16(1) as Array[U8]): None => None\n"
      "class D\n"
      "  fun g(): U8 => \"later\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 3},
    {"as_error_then_generic_constructor_error",
      "class G[A]\n"
      "  new create(x: A) => None\n"
      "trait U\n"
      "  fun m1(): None =>\n"
      "    m2(G(1, 2))\n"
      "  fun m2(a: Any val, x: Any val = U16(1) as Array[U8]): None => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 6},
    {"literal_error_reached_by_call",
      "trait U\n"
      "  fun m1(): None => m2()\n"
      "  fun m2(x: Any val = object val fun f(): U8 => \"x\" end): None =>\n"
      "    None\n"
      "class D\n"
      "  fun g(): U8 => \"later\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      false, 3},
    {"provided_trait_error_in_class_callee_default",
      "class U\n"
      "  fun m(f: F) => f([\"a\"])\n"
      "class F\n"
      "  fun apply(a: Array[String], "
      "x: Any val = object val is T end): None =>\n"
      "    None\n"
      "trait T\n"
      "  fun t(): U8 => U16(1) as Array[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 7},
    {"provided_trait_error_in_class_default",
      "class C\n"
      "  fun m1(): None => m2()\n"
      "  fun m2(x: Any val = object val is T end): None => None\n"
      "trait T\n"
      "  fun d(y: Any val = U16(1) as Array[U8]): None => None\n"
      "class D\n"
      "  fun f(t: T) => t.d()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 5},
    {"provided_trait_error_stops_later_checks",
      "class C\n"
      "  fun m1(): None => m2()\n"
      "  fun m2(x: Any val = object val is T end): None => None\n"
      "trait T\n"
      "  fun d(y: Any val = U16(1) as Array[U8]): None => None\n"
      "class D\n"
      "  fun f(): Any val => object val fun g(): U8 => U16(1) as U8 end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      true, 5}
  };

  DO(run_single_error_cases(cases));
}

TEST_F(ExprFatalErrorsTest, OrdinaryDefaultErrorReachedByCallKeepsLaterErrors)
{
  const char* src =
    "trait U\n"
    "  fun m1(): None => m2()\n"
    "  fun m2(x: U8 = \"s\"): None => None\n"
    "class D\n"
    "  fun g(): U8 => \"later\"\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "default argument is not a subtype of the parameter type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 3));
  DO(check_info_count(0, 1));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val^"));
  DO(check_body_result_u8_string(1, 5));
}

TEST_F(ExprFatalErrorsTest, BrokenTraitObjectLiteralStopsCheck)
{
  struct Case
  {
    const char* name;
    const char* lib;
    const char* src;
    size_t err_line;
    const char* source_sub;
  } const cases[] = {
    {"lib_trait_object_literal",
      "trait Foo\n"
      "  fun f(): U8 => \"lib\"\n",
      "use l = \"lib\"\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object is l.Foo end\n"
      "    let x: U8 = \"main\"\n",
      2, "\"lib\""},
    {"lib_trait_intersection_object_literal",
      "trait Foo\n"
      "  fun f(): U8 => \"lib\"\n",
      "use l = \"lib\"\n"
      "trait M\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object is (l.Foo & M) end\n"
      "    let x: U8 = \"main\"\n",
      2, "\"lib\""},
    {"trait_literal_of_broken_trait",
      NULL,
      "trait T\n"
      "  fun m(): T2 => object is T2 end\n"
      "  fun bad(): U8 => \"t-after\"\n"
      "trait T2\n"
      "  fun f(): U8 => \"t2\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      5, "\"t2\""},
    {"trait_literal_intersection_with_broken_trait",
      NULL,
      "trait T\n"
      "  fun m(): T2 => object is (T2 & M) end\n"
      "  fun bad(): U8 => \"t-after\"\n"
      "trait M\n"
      "trait T2\n"
      "  fun f(): U8 => \"t2\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      6, "\"t2\""}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    if(c.lib != NULL)
      add_module("lib", c.lib);

    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(c.src, "expr", errs));
    DO(check_body_result_u8_string(0, c.err_line, c.source_sub));
  }
}

TEST_F(ExprFatalErrorsTest, BrokenLibTraitWithoutObjectLiteralReportsBothErrors)
{
  add_module("lib",
    "trait Foo\n"
    "  fun f(): U8 => \"lib\"\n");

  const char* src =
    "use l = \"lib\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o: (l.Foo | None) = None\n"
    "    let x: U8 = \"main\"\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_source(0, 5, "\"main\""));
  DO(check_info_count(0, 1));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val^"));
  DO(check_body_result_u8_string(1, 2, "\"lib\""));
}

TEST_F(ExprFatalErrorsTest, OverriddenGrandparentErrorKeepsLaterError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object is T2 end\n"
    "    let x: U8 = \"main\"\n"
    "trait T2 is T3\n"
    "  fun bad(): U8 => 2\n"
    "trait T3\n"
    "  fun bad(): U8 => \"t3\"\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 4));
  DO(check_info_count(0, 1));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val^"));
  DO(check_body_result_u8_string(1, 8));
}

TEST_F(ExprFatalErrorsTest, InvalidLiteralProvidesInProviderCheckedFirst)
{
  const char* src =
    "class C is T2\n"
    "  fun g(): U8 => 0\n"
    "trait T1\n"
    "  fun f(): U8 => 1\n"
    "trait T2 is T1\n"
    "  fun g(): U8 =>\n"
    "    let o = object is U8 end\n"
    "    0\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "invalid provides type. Can only be interfaces, traits and intersects of "
    "those.",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 7));
  DO(check_info_count(0, 1));
  DO(check_frame_exact(0, "invalid type here"));
}

TEST_F(ExprFatalErrorsTest, TraitDefaultErrorAndErrorAfterObjectLiteral)
{
  const char* src =
    "trait T\n"
    "  fun f(): U8 =>\n"
    "    let x: U8 = \"s\"\n"
    "    x\n"
    "  fun g(): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object val is T end\n"
    "    let y: U8 = \"t\"\n"
    "    o.g()\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 3));
  DO(check_info_count(0, 1));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val^"));
  DO(check_error_line(1, 9));
  DO(check_info_count(1, 1));
  DO(check_frame_exact(1, "String val is not a subtype of U8 val^"));
}
