#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

#include <string>

static const char* const undecided_trace_err =
  "the compiler can't decide how to trace a value of this type for garbage "
  "collection: a check of its types stopped before it decided";

static const char* const undecided_bare_lambda_err =
  "the compiler can't decide how to trace a value of this type for garbage "
  "collection. The compiled program compares the type of a bare lambda in a "
  "tuple to find which tuple of a union the value matches, and a check of two "
  "bare lambda types stopped before it decided";

class CodegenTraceErrorsTest : public PassTest
{};

// _any can hold Holder's G[Three] ref or Main's G[Two] tag. Comparing G[Three]
// and G[Two] stops at the divergence guard, leaving the trace mode undecided.
TEST_F(CodegenTraceErrorsTest, EquivalentTypesUndecidedTracePastDivergenceGuard)
{
  std::string src =
    "class F\n"
    "  new ref create() => None\n"
    "class G[T]\n"
    "  var f: F ref = F\n"
    "actor Holder\n"
    "  var _any: (G[Two] tag | Any ref) = G[Three]\n"
    "  be hold(x: G[Two] tag) =>\n"
    "    _any = x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mine: G[Three] ref = G[Three]\n"
    "    let one: G[Mid] tag = mine\n"
    "    let two: G[Two] tag = one\n"
    "    Holder.hold(two)\n" +
    std::string(uncompared_types);

  const char* errs[] = {undecided_trace_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 6));
  DO(check_frame_exact(0, "type to trace: (G[Two] tag | Any ref)"));
  DO(check_frame_exact(0,
    "the check that stopped compared this type: G[Two] tag^"));
  DO(check_frame_exact(0, "with this type: G[Three] box"));
  DO(check_frame_contains(0, "To compile this, simplify the types"));
  DO(check_no_frame_contains(0, "with `is`"));
  DO(check_no_frame_contains(0, "add a method"));
}

// Fallback tracing for QQ held as I checks whether QQ can be a LoopI; that
// overlap check stops before deciding.
TEST_F(CodegenTraceErrorsTest, UndecidedOverlapCheck)
{
  std::string src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun o(): U32\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class QQ[X]\n"
    "  fun f(): QQ[W[X]] => QQ[W[X]]\n"
    "  fun o(): U32 => 1\n"
    "class G[X]\n"
    "  new create() => None\n"
    "class Holder\n"
    "  let h: (I ref | LoopI tag)\n"
    "  new create() => h = QQ[P1]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    take(recover iso Holder end)\n"
    "    G[Two]\n"
    "    G[Mid]\n"
    "    G[Three]\n"
    "  be take(x: Holder iso) => None\n" +
    std::string(uncompared_types);

  const char* errs[] = {undecided_trace_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 13));
  DO(check_frame_exact(0, "type to trace: (I ref | LoopI tag)"));
  DO(check_frame_exact(0,
    "the check that stopped compared this type: LoopI tag^"));
  DO(check_frame_exact(0, "with this type: QQ[P1 val] box"));
  DO(check_frame_contains(0,
    "declare that one type provides the other with `is`"));
}

// Even when each branch of the undecided check (I ref vs LoopI box) would
// trace QQ, fallback tracing still reports an error.
TEST_F(CodegenTraceErrorsTest, UndecidedOverlapCheckAccepted)
{
  std::string src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun o(): U32\n"
    "interface Other\n"
    "  fun z(): None\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class QQ[X]\n"
    "  fun f(): QQ[W[X]] => QQ[W[X]]\n"
    "  fun o(): U32 => 1\n"
    "class G[X]\n"
    "  new create() => None\n"
    "class Holder\n"
    "  let h: (I ref | Other tag | LoopI box)\n"
    "  new create() => h = QQ[P1]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    take(recover iso Holder end)\n"
    "    G[Two]\n"
    "    G[Mid]\n"
    "    G[Three]\n"
    "  be take(x: Holder iso) => None\n" +
    std::string(uncompared_types);

  const char* errs[] = {undecided_trace_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 15));
  DO(check_frame_exact(0, "type to trace: (I ref | Other tag | LoopI box)"));
  DO(check_frame_exact(0,
    "the check that stopped compared this type: LoopI box^"));
  DO(check_frame_exact(0, "with this type: QQ[P1 val] box"));
}

// Tracing a behaviour argument triggers the same undecided overlap error even
// with no match expression in the program.
TEST_F(CodegenTraceErrorsTest, UndecidedOverlapCheckBehaviourArgument)
{
  std::string src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "class G[X]\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    take(GrowBare[P1])\n"
    "    G[Two]\n"
    "    G[Mid]\n"
    "    G[Three]\n"
    "  be take(x: (GrowBare[P1] tag | LoopI val)) => None\n" +
    std::string(uncompared_types);

  const char* errs[] = {undecided_trace_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 15));
  DO(check_frame_exact(0,
    "type to trace: (GrowBare[P1 val] tag | LoopI val)"));
  DO(check_frame_exact(0,
    "the check that stopped compared this type: LoopI val^"));
  DO(check_frame_exact(0, "with this type: GrowBare[P1 val] tag"));
}

// When QQ[P1]..QQ[P4] all trigger the undecided trace check on Holder.h, the
// error is reported once and deterministically names QQ[P1 val] box.
TEST_F(CodegenTraceErrorsTest, UndecidedSubtypesReportedOnce)
{
  std::string src =
    "class W[X]\n"
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "primitive P4\n"
    "interface I\n"
    "  fun o(): U32\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class QQ[X]\n"
    "  fun f(): QQ[W[X]] => QQ[W[X]]\n"
    "  fun o(): U32 => 1\n"
    "class G[X]\n"
    "  new create() => None\n"
    "class Holder\n"
    "  let h: (I ref | LoopI tag)\n"
    "  new create(h': (I ref | LoopI tag)) => h = h'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    take(recover iso Holder(QQ[P1]) end)\n"
    "    take(recover iso Holder(QQ[P2]) end)\n"
    "    take(recover iso Holder(QQ[P3]) end)\n"
    "    take(recover iso Holder(QQ[P4]) end)\n"
    "    G[Two]\n"
    "    G[Mid]\n"
    "    G[Three]\n"
    "  be take(x: Holder iso) => None\n" +
    std::string(uncompared_types);

  const char* errs[] = {undecided_trace_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 16));
  DO(check_frame_exact(0, "with this type: QQ[P1 val] box"));
}

// The class of a literal has copies of the type of its field. Each instantiation
// of the method around it has another type to trace, with an error of its own.
TEST_F(CodegenTraceErrorsTest, UndecidedInLiteralFieldReportedForEachType)
{
  std::string src =
    "class W[X]\n"
    "primitive P1\n"
    "interface I\n"
    "  fun o(): U32\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class QQ[X]\n"
    "  fun f(): QQ[W[X]] => QQ[W[X]]\n"
    "  fun o(): U32 => 1\n"
    "class G[X]\n"
    "  new create() => None\n"
    "interface Held\n"
    "  fun ref get(): Any tag\n"
    "primitive Make\n"
    "  fun apply[X: Any val](x: X): Held iso^ =>\n"
    "    recover iso\n"
    "      object\n"
    "        let h: (I ref | LoopI tag | X) = QQ[P1]\n"
    "        fun ref get(): Any tag => h\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    take(Make[U8](1))\n"
    "    take(Make[String](\"s\"))\n"
    "    G[Two]\n"
    "    G[Mid]\n"
    "    G[Three]\n"
    "  be take(x: Held iso) => None\n" +
    std::string(uncompared_types);

  const char* errs[] = {undecided_trace_err, undecided_trace_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_frame_exact(0, "type to trace: (I ref | LoopI tag | String val)"));
  DO(check_frame_exact(1, "type to trace: (I ref | LoopI tag | U8 val)"));
}

// GrowTwo and GrowThree grow their type arguments on each step, so the
// compiler cannot decide whether Two and Three are related. Each union uses
// distinct classes so errors do not cross between unions.
TEST_F(CodegenTraceErrorsTest, UndecidedBareLambda)
{
  const char* src =
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is @{(GrowTwo[U8]): None}\n"
    "type Three is @{(GrowThree[U8]): None}\n"
    "class C1\n"
    "class C2\n"
    "class C3\n"
    "class C4\n"
    "class C5\n"
    "class C6\n"
    "class C8\n"
    "class C9\n"
    "class C11\n"
    "class C13\n"
    "class C14\n"
    "class C15\n"
    "class C16\n"
    "class C17\n"
    "class C18\n"
    "class C19\n"
    "class C20\n"
    "class C21\n"
    "class C22\n"
    "struct S1\n"
    "struct S2\n"
    "struct S3\n"
    "interface GrowFour[A]\n"
    "  fun f(): GrowFour[W[A]]\n"
    "type Four is @{(GrowFour[U8]): None}\n"
    "interface I\n"
    "  fun o(): U8 => 1\n"
    "interface J\n"
    "  fun p(): U8 => 1\n"
    "class Both1 is (I & J)\n"
    "class Both2 is (I & J)\n"
    "class Both3 is (I & J)\n"
    "class Both4 is (I & J)\n"
    "class Both5 is (I & J)\n"
    "class Both6 is (I & J)\n"
    "class Both7 is (I & J)\n"
    "class Both8 is (I & J)\n"
    "class Both9 is (I & J)\n"
    "interface Gives1\n"
    "  fun g(): GrowTwo[U8]\n"
    "interface Gives2\n"
    "  fun g(): GrowTwo[U8]\n"
    "interface GivesOther\n"
    "  fun g(): GrowThree[U8]\n"
    "class OnlyI1 is I\n"
    "class OnlyI2 is I\n"
    "class OnlyJ1 is J\n"
    "class OnlyJ2 is J\n"
    "actor Main\n"
    "  var _ref_or_tag: ((Two, C1 ref) | (Three, C1 tag) | None) = None\n"
    "  var _ref_or_val: ((Two, C2 ref) | (Three, C2 val) | None) = None\n"
    "  var _bare_in_nested:\n"
    "    (((Two, U8), C3 ref) | ((Three, U8), C3 tag) | None) = None\n"
    "  var _object_in_nested:\n"
    "    ((Two, (C4 ref, U8)) | (Three, (C4 tag, U8)) | None) = None\n"
    "  var _struct: ((Two, S1 ref) | (Three, S1 tag) | None) = None\n"
    "  var _nullable:\n"
    "    ((Two, NullablePointer[S2] ref) | (Three, NullablePointer[S2] tag)\n"
    "      | None) = None\n"
    "  var _struct_in_nested:\n"
    "    ((Two, (S3 ref, U8)) | (Three, (S3 tag, U8)) | None) = None\n"
    "  var _number_tuple:\n"
    "    ((Two, C13 ref) | (Three, C13 val) | (U8, C13 tag) | None) = None\n"
    "  var _interface:\n"
    "    ((Two, (String | U8), I ref) | (Three, (String | U8), J tag)\n"
    "      | None) = None\n"
    "  var _union_element:\n"
    "    ((Two, (C5 ref | String)) | (Three, (C5 tag | String)) | None)\n"
    "      = None\n"
    "  var _union_in_tuple:\n"
    "    ((U8, ((Two, C6 ref) | (Three, C6 tag) | None)) | None) = None\n"
    // This one gives no error, because a pointer isn't a bare lambda.
    "  var _pointer_beside_bare:\n"
    "    ( (Pointer[None] tag, Two, C9 ref)\n"
    "    | (@{(): None}, Three, C9 tag)\n"
    "    | None ) = None\n"
    "  var _third_tuple:\n"
    "    ((Three, C11 ref) | (Two, C11 tag) | (Four, (C11 ref | None))"
    " | None)\n"
    "      = None\n"
    "  var _two_members:\n"
    "    ( (Two, ((Any ref, U8) | (C14 tag, U8) | None))\n"
    "    | (Three, ((Any ref, U8) | None))\n"
    "    | None ) = None\n"
    "  var _member: ((C14, U8) | None) = None\n"
    "  var _second_class:\n"
    "    ( (Two, (C15 ref | String), (C16 ref | C17 ref))\n"
    "    | (Three, (C15 ref | String), C16 ref)\n"
    "    | (Three, (C15 tag | String), C17 ref)\n"
    "    | None ) = None\n"
    "  var _own_type1:\n"
    "    ((@{(Gives1): None}, C18 ref) | (@{(GivesOther): None}, C18 tag)\n"
    "      | None) = None\n"
    "  var _own_type2:\n"
    "    ((@{(Gives2): None}, C19 ref) | (@{(GivesOther): None}, C19 tag)\n"
    "      | None) = None\n"
    // The first tuple includes the second one, so the union is stored in place.
    "  let _in_place:\n"
    "    ( (Any tag, C20 ref, ((Two, C21 ref) | (Three, C21 tag) | None))\n"
    "    | (String tag, C20 tag, ((Two, C21 ref) | (Three, C21 tag) | None))\n"
    "    ) =\n"
    "      (\"\", C20, None)\n"
    "  let _array: Array[((Two, C22 ref) | (Three, C22 tag) | None)] =\n"
    "    Array[((Two, C22 ref) | (Three, C22 tag) | None)]\n"
    "  var _with_string:\n"
    "    ((Two, (String | I32)) | (Three, String) | None) = None\n"
    "  new create(env: Env) =>\n"
    "    _array.push(None)\n"
    "    OnlyI1; OnlyI2; OnlyJ1; OnlyJ2\n"
    "    Both1; Both2; Both3; Both4; Both5; Both6; Both7; Both8; Both9\n"
    "    C5; C15; C16; C17\n"
    "    receive(\"\")\n"
    "  be receive(x: ((Two, C8 val) | (Three, C8 tag) | String)) =>\n"
    "    None\n";

  const char* errs[20];
  for(size_t i = 0; i < 19; i++)
    errs[i] = undecided_bare_lambda_err;
  errs[19] = NULL;

  DO(test_expected_errors(src, "ir", errs));

  const size_t expected_lines[19] = {
    57, 58, 59, 61, 63, 64, 67, 69, 71, 74,
    77, 83, 86, 91, 96, 99, 104, 107, 117
  };
  for(size_t i = 0; i < 19; i++)
    DO(check_error_line(i, expected_lines[i]));

  DO(check_frame_exact(0,
    "the tuples of the union give different capabilities to the value of this "
    "type in that tuple: C1"));
  DO(check_frame_contains(0, "To compile this, simplify the types"));
  DO(check_frame_exact(1,
    "the tuples of the union give different capabilities to the value of this "
    "type in that tuple: C2"));

  // _interface deterministically names Both1 among Both1..Both9.
  DO(check_frame_exact(8,
    "the tuples of the union give different capabilities to the value of this "
    "type in that tuple: Both1"));

  // _third_tuple must name GrowTwo against GrowFour.
  DO(check_frame_exact(11,
    "the compiler compared this type: @{(GrowFour[U8]): None}"));
  DO(check_frame_exact(11, "with this type: @{(GrowTwo[U8]): None}"));

  DO(check_frame_exact(14,
    "the compiler compared this type: @{(Gives1): None}"));
  DO(check_frame_exact(15,
    "the compiler compared this type: @{(Gives2): None}"));
}

// With a K2, the value of User can match each tuple of the union. The tuples
// need two different answers, about Two and Three and about Two and Four, so
// the value can match only one of them. With Three in both tuples there is only
// one answer, and it doesn't matter.
TEST_F(CodegenTraceErrorsTest, UndecidedBareLambdaWithTwoAnswers)
{
  auto program = [](const char* second)
  {
    return std::string(
      "use @get_grow_fn[Two]()\n"
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "interface GrowFour[A]\n"
      "  fun f(): GrowFour[W[A]]\n"
      "type Two is @{(GrowTwo[U8]): None}\n"
      "type Three is @{(GrowThree[U8]): None}\n"
      "type Four is @{(GrowFour[U8]): None}\n"
      "class C\n"
      "class K2\n"
      "class K3\n"
      "actor User\n"
      "  new create(x: (Two, Any val, C val)) => None\n"
      "actor Main\n"
      "  let _held:\n"
      "    ( (Three, K2 val, C ref)\n"
      "    | (") + second + ", (K2 val | K3 tag), C tag)\n"
      "    | None ) = None\n"
      "  new create(env: Env) =>\n"
      "    let k2: Any val = recover val K2 end\n"
      "    K3\n"
      "    User((@get_grow_fn(), k2, recover C end))\n";
  };

  const char* errs[] = {undecided_bare_lambda_err, NULL};
  DO(test_expected_errors(program("Four").c_str(), "ir", errs));
  DO(check_error_line(0, 18));
  DO(check_frame_exact(0,
    "the tuples of the union give different capabilities to the value of this "
    "type in that tuple: C"));

  TearDown();
  SetUp();
  DO(test_compile(program("Three").c_str(), "ir"));
}

// If (Two, (C, D)) also matches a trn interface or trn intersection of empty
// interfaces, C becomes mutable instead of immutable.
TEST_F(CodegenTraceErrorsTest, UndecidedBareLambdaBelowUniqueInterfaceOrIsect)
{
  struct UniqueCase
  {
    const char* name;
    const char* extra_decl;
    const char* first_arm;
    size_t field_line;
  } const cases[] = {
    {"interface", "", "(Three, Any trn)", 12},
    {"intersection", "interface Empty\n",
      "(Three, (Any trn & Empty trn))", 13}
  };

  for(const UniqueCase& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    std::string src =
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "type Two is @{(GrowTwo[U8]): None}\n"
      "type Three is @{(GrowThree[U8]): None}\n" +
      std::string(c.extra_decl) +
      "class C\n"
      "class D\n"
      "class E\n"
      "actor Main\n"
      "  var _held:\n"
      "    ( " + std::string(c.first_arm) + "\n"
      "    | (Three, (C val, D ref))\n"
      "    | (Two, (C val, (D ref | E ref)))\n"
      "    | None ) = None\n"
      "  new create(env: Env) => None\n";

    const char* errs[] = {undecided_bare_lambda_err, NULL};
    DO(test_expected_errors(src.c_str(), "ir", errs));
    DO(check_error_line(0, c.field_line));
    DO(check_frame_exact(0,
      "the tuples of the union give different capabilities to the value of "
      "this type in that tuple: C"));
  }
}

// An iso or trn empty interface makes a val object mutable only if the same
// tuple can have a mutable object.
TEST_F(CodegenTraceErrorsTest, UndecidedBareLambdaBesideUniqueInterface)
{
  struct { const char* arms; bool ok; } tests[] = {
    {"(Three, Any iso) | (Three, (C val, D val))"
      " | (Two, (C val, (D val | E val)))",
      true},
    {"(Three, Any trn) | (Three, (C val, D tag))"
      " | (Two, (C val, (D tag | E tag)))",
      true},
    {"(Three, (U8, Any iso)) | (Three, (U8, (C val, D val)))"
      " | (Two, (U8, (C val, (D val | E val))))", true},
    // The D is mutable, but it isn't in the tuple that the interface holds.
    {"(Three, Any iso, D ref) | (Three, (C val, U8), D ref)"
      " | (Two, (C val, U8), (D ref | E ref))", true},
    // The same one level deeper. The first tuple type has an interface for the
    // element with the D, but its last element is a J, so it never holds a
    // value with an I.
    {"(Two, Any iso, J val) | (Three, (Any iso, D ref), I val)"
      " | (Three, ((C val, U8), D ref), I val)"
      " | (Two, ((C val, U8), (D ref | E ref)), I val)", true},
    {"(Three, Any iso) | (Three, (C val, D ref))"
      " | (Two, (C val, (D ref | E ref)))",
      false},
    // The C is in a tuple inside the one that the interface holds, and the D
    // is only in the outer one.
    {"(Three, Any iso) | (Three, ((C val, U8), D ref))"
      " | (Two, ((C val, U8), (D ref | E ref)))", false},
    {"(Three, Any iso) | (Three, (C val, (U8, D ref)))"
      " | (Two, (C val, (U8, (D ref | E ref))))", false},
    {"(Three, (Any iso, U8)) | (Three, ((C val, D ref), U8))"
      " | (Two, ((C val, (D ref | E ref)), U8))", false},
    // Only the interface holds a value with a lambda of the type Three, unless
    // the lambda fits Two as well. Without that, the C is mutable.
    {"(Three, Any iso) | (Two, (Any iso | None)) | (Two, (C val, D val))",
      false},
    {"(Three, (U8, Any iso)) | (Two, (U8, (Any iso | None)))"
      " | (Two, (U8, (C val, D val)))", false},
    // Only the last tuple type may be mutable, so the C is mutable only if the
    // lambda fits Four.
    {"(Two, (C val, (D val | E val))) | (Three, Any iso)"
      " | (Three, (C val, D val))"
      " | (Four, (C val, D iso))", false}};

  for(auto& t : tests)
  {
    SCOPED_TRACE(t.arms);
    TearDown();
    SetUp();
    std::string src = std::string(
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "interface GrowFour[A]\n"
      "  fun f(): GrowFour[W[A]]\n"
      "type Two is @{(GrowTwo[U8]): None}\n"
      "type Three is @{(GrowThree[U8]): None}\n"
      "type Four is @{(GrowFour[U8]): None}\n"
      "class C\n"
      "class D\n"
      "class E\n"
      "trait I\n"
      "trait J\n"
      "class OfI is I\n"
      "class OfJ is J\n"
      "actor Main\n"
      "  var _held: (") + t.arms + " | None) = None\n"
      "  new create(env: Env) =>\n"
      "    C\n"
      "    D\n"
      "    OfI\n"
      "    OfJ\n";

    if(t.ok)
    {
      DO(test_compile(src.c_str(), "ir"));
    } else {
      const char* errs[] = {undecided_bare_lambda_err, NULL};
      DO(test_expected_errors(src.c_str(), "ir", errs));
      DO(check_error_line(0, 19));
      DO(check_frame_exact(0,
        "the tuples of the union give different capabilities to the value of "
        "this type in that tuple: C"));
    }
  }
}

// The same where no tuple type holds the tuple, only two interfaces. The
// message has the tuple type, so that a value of it is reachable.
TEST_F(CodegenTraceErrorsTest, UndecidedBareLambdaBesideTwoInterfaces)
{
  const char* src =
    "use @get_grow_fn[Two]()\n"
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is @{(GrowTwo[U8]): None}\n"
    "type Three is @{(GrowThree[U8]): None}\n"
    "class C\n"
    "class D\n"
    "class E\n"
    "actor Recv\n"
    "  be take(x: (Two, (C val, D val))) => None\n"
    "actor Main\n"
    "  var _held:\n"
    "    ((Three, Any iso) | (Three, Any val) | (Two, (Any val | E tag))\n"
    "      | None) = None\n"
    "  new create(env: Env) =>\n"
    "    Recv.take(recover (@get_grow_fn(), (C, D)) end)\n";

  DO(test_compile(src, "ir"));
}

static std::string undecided_beside_src(const char* arms)
{
  return std::string(
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "interface GrowFour[A]\n"
    "  fun f(): GrowFour[W[A]]\n"
    "type Two is @{(GrowTwo[U8]): None}\n"
    "type Three is @{(GrowThree[U8]): None}\n"
    "type Four is @{(GrowFour[U8]): None}\n"
    "class C\n"
    "class D\n"
    "interface M\n"
    "trait T\n"
    "primitive P is T\n"
    "actor Main\n"
    "  var _held: (") + arms + " | None) = None\n"
    "  new create(env: Env) =>\n"
    "    C\n"
    "    D\n";
}

// A number or another primitive is always a val, and an actor is never a val,
// an iso or a trn. So a tuple with one can't be an Any iso, for example. The
// Any iso only matches it together with the tuple type that holds it.
TEST_F(CodegenTraceErrorsTest, UndecidedBareLambdaBesidePrimitiveOrActor)
{
  struct { const char* arms; bool ok; } tests[] = {
    {"(Three, Any iso) | (Two, (U8, C val))", true},
    {"(Three, Any iso) | (Two, (C val, U8))", true},
    {"(Three, Any trn) | (Two, (None, C val))", true},
    {"(Three, (Any iso & M iso)) | (Two, (U8, C val))", true},
    {"(Three, Any iso) | (Two, ((U8, C val), D val))", true},
    {"(Three, (Any iso, U8)) | (Two, ((U8, C val), U8))", true},
    // The U8 is beside the C, not in a tuple with it.
    {"(Three, Any iso, C ref) | (Two, U8, C val)", false},
    {"(Three, Any iso, C iso) | (Two, U8, C val)", true},
    // A U8 and a tuple with one can be an Any box.
    {"(Three, Any box) | (Two, (U8, C tag))", false},
    {"(Three, (Any box & M box)) | (Two, (U8, C tag))", false},
    {"(Three, (Any box & M box), C box) | (Two, (U8, U8), C tag)", false},
    {"(Three, Any box, C iso) | (Two, U8, C val)", false},
    // The first two types differ only in the element that holds the U8, and
    // only the second can hold a U8.
    {"(Two, Any iso, C iso) | (Two, U8, C iso) | (Three, U8, C val)", false},
    // A U8 or a P can't be a ref, but it can be a box. A tuple with one can't
    // be an Any ref.
    {"(Three, Any ref) | (Two, (U8, C tag))", true},
    {"(Three, Any ref, C iso) | (Two, U8, C val)", true},
    {"(Three, T ref, C iso) | (Two, P, C val)", true},
    {"(Three, T box, C iso) | (Two, P, C val)", false},
    {"(Three, (Any ref & M ref)) | (Two, (U8, C tag))", true},
    {"(Three, (Any ref & M ref), C iso) | (Two, U8, C val)", true},
    {"(Three, (Any box & M box), C iso) | (Two, U8, C val)", false},
    {"(Three, (T ref | P box), C iso) | (Two, P, C val)", false},
    {"(Three, (T ref | T iso), C iso) | (Two, P, C val)", true},
    {"(Three, (Any ref | M ref), C iso) | (Two, U8, C val)", true},
    // Any value can be an Any tag.
    {"(Three, Any tag, C iso) | (Two, U8, C val)", false},
    // If the lambda fits both types, the trace takes the C as a ref too.
    {"(Three, Any ref) | (Two, (U8, C val))", false},
    // A tuple of two classes can be an Any iso.
    {"(Three, Any iso) | (Two, (D val, C val))", false},
    // Main is an actor.
    {"(Three, Any iso) | (Two, (Main, C val))", true},
    {"(Three, Any trn) | (Two, (Main, C val))", true},
    {"(Three, Any val) | (Two, (Main, C tag))", true},
    {"(Three, Any iso, C iso) | (Two, Main, C val)", true},
    {"(Three, Any val, C iso) | (Two, Main, C val)", true},
    // A U8 can be an Any val.
    {"(Three, Any val, C iso) | (Two, U8, C val)", false},
    // An actor can be an Any ref or an Any box in its own methods.
    {"(Three, Any ref) | (Two, (Main, C tag))", false},
    {"(Three, Any ref, C iso) | (Two, Main, C val)", false},
    {"(Three, Any box, C iso) | (Two, Main, C val)", false},
    {"(Three, Any tag, C iso) | (Two, Main, C val)", false}};

  for(auto& t : tests)
  {
    SCOPED_TRACE(t.arms);
    TearDown();
    SetUp();
    std::string src = undecided_beside_src(t.arms);

    if(t.ok)
    {
      DO(test_compile(src.c_str(), "ir"));
    } else {
      const char* errs[] = {undecided_bare_lambda_err, NULL};
      DO(test_expected_errors(src.c_str(), "ir", errs));
      DO(check_error_line(0, 17));
      DO(check_frame_exact(0,
        "the tuples of the union give different capabilities to the value of "
        "this type in that tuple: C"));
    }
  }
}

// Only a primitive is a T, so a (P, C) here comes from the last tuple type, and
// its C is immutable. If the lambda fits the first two types too, the C is
// mutable: the first type has the interface, and the second may be mutable. If
// it fits only one of those, the C stays immutable.
TEST_F(CodegenTraceErrorsTest, UndecidedBareLambdaInThreeTuples)
{
  std::string src = undecided_beside_src(
    "(Three, Any iso) | (Two, (T iso, C val)) | (Four, (P, C val))");

  const char* errs[] = {undecided_bare_lambda_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 17));
  // The program uses the first two tuple types too, and they have an error of
  // their own. The error for the last type comes first.
  DO(check_frame_exact(0,
    "the program uses this tuple type, which a value here can have: "
    "(@{(GrowFour[U8]): None}, (P, C))"));
}

// Under fallback tracing (R5 vs R3), _ref_or_tag and _mutable_or_val error
// while _both_ref and _both_mutable compile cleanly. TwoGuard keeps the
// comparison of R5 with R3 from getting an answer, as in uncompared_types.
TEST_F(CodegenTraceErrorsTest, UndecidedBareLambdaInFallback)
{
  const char* src =
    TWO_GUARD_TYPE
    "interface Mid\n"
    "  fun turn(): Mid\n"
    "  fun swap(): Mid\n"
    TWO_GUARD_IN_INTERFACE
    "interface R5[V0, V1, V2, V3, V4]\n"
    "  fun turn(): R5[V1, V2, V3, V4, V0]\n"
    "  fun swap(): R5[V1, V0, V2, V3, V4]\n"
    TWO_GUARD_IN_INTERFACE
    "interface R3[V0, V1, V2]\n"
    "  fun turn(): R3[V1, V2, V0]\n"
    "  fun swap(): R3[V1, V0, V2]\n"
    TWO_GUARD_IN_INTERFACE
    "type OfR5 is R5[U8, U16, U32, U64, U128]\n"
    "type OfR3 is R3[U8, U16, U32]\n"
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is @{(GrowTwo[U8]): None}\n"
    "type Three is @{(GrowThree[U8]): None}\n"
    "class F\n"
    "  new ref create() => None\n"
    "trait T1\n"
    "class C1 is T1\n"
    "  var f: F ref = F\n"
    "trait T2\n"
    "class C2 is T2\n"
    "  var f: F ref = F\n"
    "class G[A]\n"
    "  var f: F ref = F\n"
    "actor Main\n"
    "  var _mid: (G[Mid] | None) = None\n"
    "  var _r5: (G[OfR5] | None) = None\n"
    "  var _ref_or_tag:\n"
    "    ((Two, G[OfR3] ref) | (Three, G[OfR3] tag) | None) = None\n"
    "  var _both_ref:\n"
    "    ((Two, G[OfR3] ref) | (Three, (G[OfR3] ref | F ref)) | None) = None\n"
    "  var _mutable_or_val:\n"
    "    ((Two, (C1 trn | T1 val)) | (Three, C1 val) | None) = None\n"
    "  var _both_mutable:\n"
    "    ((Two, (C2 trn | T2 val)) | (Three, C2 ref) | None) = None\n"
    "  new create(env: Env) =>\n"
    "    G[Mid]; G[OfR5]; G[OfR3]; C1; C2\n";

  const char* errs[] = {
    undecided_bare_lambda_err, undecided_bare_lambda_err, NULL
  };
  DO(test_expected_errors(src, "ir", errs));
  DO(check_error_line(0, 38));
  DO(check_frame_exact(0,
    "the tuples of the union give different capabilities to the value of this "
    "type in that tuple: G[OfR3]"));
  DO(check_error_line(1, 42));
  DO(check_frame_exact(1,
    "the program uses this tuple type, which a value here can have: "
    "(@{(GrowThree[U8]): None}, C1)"));
}
