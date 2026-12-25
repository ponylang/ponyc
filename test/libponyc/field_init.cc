#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

#include "util.h"

// The sugar pass copies the initialiser of a field into each constructor. The
// initialiser isn't nested in a constructor: it can't use the constructor's
// parameters or type parameters, and an error in it is one error, however many
// constructors there are.

class FieldInitTest : public PassTest
{
protected:
  // Reset the fixture, so that one test can check more than one program.
  void restart()
  {
    TearDown();
    SetUp();
  }

  void accepts(const std::string& src)
  {
    SCOPED_TRACE(src);
    restart();
    test_compile(src.c_str(), "verify");
  }

  void rejects(const std::string& src, std::vector<const char*> errors)
  {
    SCOPED_TRACE(src);
    restart();
    errors.push_back(NULL);
    test_expected_errors(src.c_str(), "verify", errors.data());
  }
};

TEST_F(FieldInitTest, CantUseAConstructorsTypeParameter)
{
  const char* no_bar = "can't find definition of 'Bar'";

  // In a type, in a lambda's text, in an object literal's text, and in a call.
  for(const char* init : {
    "let x: Any = Array[Bar]",
    "let x: Any = {(b: Bar) => None}",
    "let x: Any = object fun g(b: Bar) => None end",
    "let x: Any = D[Bar]"})
  {
    std::string src = std::string("class D[A]\nclass C\n  ") + init + "\n";
    DO(rejects(src + "  new create[Bar]() => None\n", {no_bar}));
    DO(rejects(src + "  new create[Bar]() => None\n"
      "  new make[Bar]() => None\n", {no_bar}));
    DO(rejects(src + "  new create[Bar]() => None\n"
      "  new make() => None\n", {no_bar}));
  }
}

TEST_F(FieldInitTest, CantUseAConstructorsTypeParameterInAnExpression)
{
  DO(rejects(
    "class C\n"
    "  let x: U64 = iftype B <: U64 then 1 else 2 end\n"
    "  new create[B: Any val]() => None\n",
    {"the subtype in an iftype condition must be a type parameter"}));
  DO(rejects(
    "interface val Maker\n"
    "  new val create()\n"
    "class C\n"
    "  let x: Any = Y\n"
    "  new create[Y: Maker]() => None\n",
    {"can't find declaration of 'Y'"}));
}

TEST_F(FieldInitTest, CantUseAConstructorsParameterOrLocal)
{
  DO(rejects(
    "class C\n"
    "  let x: U64 = y\n"
    "  new create(y: U64) => None\n",
    {"can't find declaration of 'y'"}));
  DO(rejects(
    "class C\n"
    "  let x: {(): U64} val = {(): U64 => y}\n"
    "  new create(y: U64) => None\n",
    {"cannot capture \"y\", variable not defined"}));
  DO(rejects(
    "class C\n"
    "  let x: U64 = y\n"
    "  new create() =>\n"
    "    let y: U64 = 1\n",
    {"can't find declaration of 'y'"}));
}

TEST_F(FieldInitTest, CanReuseAConstructorsNames)
{
  for(const char* init : {
    "let x: Any = object fun g[Bar]() => None end",
    "let x: Any = object fun g[BAR]() => None end",
    "let x: Any = {[Bar](b: Bar) => None}",
    "let x: Any = {(y: U64) => None}",
    "let x: U64 = (let y = U64(1); y)",
    "let x: Any = object fun g(y: U64) => None end"})
  {
    DO(accepts(std::string("class C\n  ") + init + "\n"
      "  new create[Bar](y: U64) => None\n"
      "  new make() => None\n"));
  }
}

TEST_F(FieldInitTest, SeesTheTypesOwnNames)
{
  // The class's type parameter, a field and a method of the class, and the
  // types of the package.
  DO(accepts(
    "class D[A]\n"
    "class C[A]\n"
    "  let a: D[A] = D[A]\n"
    "  let b: U64 = 1\n"
    "  let c: U64 = b\n"
    "  let d: Any = {(x: A) => None}\n"
    "  let e: Any = object fun g(x: D[A]) => None end\n"
    "  new create[B]() => None\n"
    "  new make(x: U64) => None\n"));
}

TEST_F(FieldInitTest, SeesWhichFieldsHaveAValue)
{
  DO(rejects(
    "class C\n"
    "  let b: U64 = c\n"
    "  let c: U64 = 1\n"
    "  new create(x: U64) => None\n"
    "  new make[A]() => None\n",
    {"can't use an undefined variable in an expression"}));
}

TEST_F(FieldInitTest, FieldWithoutAValueMakesThisIncomplete)
{
  // `z` gets its value after `r`, so `this` is a tag in the initialiser of `r`.
  DO(rejects(
    "class R\n"
    "  new create(c: C ref) => None\n"
    "class C\n"
    "  let r: R = R(this)\n"
    "  let z: U64 = 1\n"
    "  new create() => None\n",
    {"argument not assignable to parameter"}));
}

TEST_F(FieldInitTest, ConstructorsOwnCodeSeesItsTypeParameters)
{
  DO(accepts(
    "class D[A]\n"
    "class C\n"
    "  let x: U64 = 1\n"
    "  new create[Bar](b: Bar) =>\n"
    "    let d = D[Bar]\n"
    "    let l = {(c: Bar) => None}\n"));

  // As in every other method, also when nothing uses the type parameter.
  for(const char* method : {"new create", "fun f"})
  {
    DO(rejects(std::string("class C\n  ") + method +
      "[Bar]() =>\n    {() => {[BAR]() => None}}\n",
      {"can't reuse name 'BAR'"}));
    DO(rejects(std::string("class C\n  ") + method +
      "[Bar]() =>\n    let x: ({[Bar]()} | None) = None\n",
      {"can't reuse name 'Bar'"}));
  }
}

TEST_F(FieldInitTest, LiteralsInAnActorsAndALiteralsInitialisers)
{
  DO(accepts(
    "actor A\n"
    "  let x: Any = {[Bar](b: Bar) => None}\n"
    "  new create[Bar]() => None\n"
    "class C\n"
    "  let x: Any =\n"
    "    object\n"
    "      let y: Any = {[Bar](b: Bar) => {(c: Bar) => None}}\n"
    "      be go() => None\n"
    "    end\n"
    "  new create[Bar]() => None\n"));
}

TEST_F(FieldInitTest, GuardedConstructorKeepsTheInitialiserValid)
{
  // The guard narrows the type's own parameter for the whole constructor, so
  // the type of the field and the types in the initialiser agree.
  for(const char* init : {
    "let x: Array[A] = Array[A]",
    "let x: (Array[A] | None) = Array[A]",
    "let x: Any = {(x: Array[A]): Array[A] => x}",
    "let x: Any = object fun g(x: Array[A]): Array[A] => x end",
    "let x: U64 = iftype A <: U64 then 1 else 2 end"})
  {
    DO(accepts(std::string("class C[A: Any #any]\n  ") + init + "\n"
      "  new create() => None\n"
      "  new create() iftype A <: U64 => None\n"));
  }

  // The guard can narrow the type's parameter to the constructor's own one,
  // which the initialiser can't name but can have in the type of `A`.
  for(const char* guard : {"A <: B", "A <: D[B]"})
  {
    DO(accepts(std::string(
      "class val D[X]\n"
      "class C[A: Any val]\n"
      "  let x: Any = {[B: U8](b: B, a: A): (A | B) => {(c: A): A => c}; a}\n"
      "  new create[B: Any val]() iftype ") + guard + " => None\n"
      "  new create[B: Any val]() => None\n"));
  }

  // A constructor's own type parameter stays hidden when its guard narrows it.
  DO(rejects(
    "class C\n"
    "  let x: Any = Array[B]\n"
    "  new create[B: (U64 | U32)]() => None\n"
    "  new create[B: (U64 | U32)]() iftype B <: U64 => None\n",
    {"can't find definition of 'B'"}));
}

TEST_F(FieldInitTest, ActorLiteralUsesTheVariablesItCaptures)
{
  // The second field consumes the variable, so the compiler passes it to the
  // literal's constructor as a parameter.
  DO(accepts(
    "primitive P\n"
    "  fun apply(buf: String iso, other: String) =>\n"
    "    object\n"
    "      let n: String tag = buf\n"
    "      let b: String iso = consume buf\n"
    "      let c: String = other\n"
    "      be go() => None\n"
    "    end\n"));
}

TEST_F(FieldInitTest, OneErrorForAllConstructors)
{
  // The message, and an initialiser that has it once.
  const char* cases[][2] = {
    {"can't find declaration of 'nope'", "let x: U64 = nope"},
    {"cannot capture \"nope\", variable not defined",
      "let x: {(): U64} val = {(): U64 => nope}"},
    {"can't find definition of 'Nope'", "let x: Any = Array[Nope]"},
    {"can't use an undefined variable in an expression",
      "let x: {(): U32} val = {(): U32 => var y: U32; y}"},
    {"right side must be a subtype of left side", "let x: U64 = true"},
    {"argument not assignable to parameter", "let x: U64 = D.f(true)"}
  };

  for(auto& c : cases)
  {
    std::string src = std::string(
      "primitive D\n"
      "  fun f(x: U64): U64 => x\n"
      "class C\n  ") + c[1] + "\n"
      "  new create() => None\n";

    DO(rejects(src, {c[0]}));
    size_t frames = 0;

    for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
      f = f->frame)
      frames++;

    // The lines that continue the error aren't repeated either.
    DO(rejects(src + "  new other() => None\n  new third(y: U64) => None\n",
      {c[0]}));

    for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
      f = f->frame)
      frames--;

    ASSERT_EQ(0U, frames) << c[1];
  }
}

TEST_F(FieldInitTest, OneErrorWithAGuardThatNarrowsATypeParameter)
{
  // The guard gives `A` another constraint in the second copy, so the lines
  // after the first differ.
  DO(rejects(
    "interface val I1\n"
    "  fun one(): U8\n"
    "class C[A: Any val]\n"
    "  let x: String = C[A].f()\n"
    "  fun tag f(): (A | None) => None\n"
    "  new create() => None\n"
    "  new create() iftype A <: I1 => None\n",
    {"right side must be a subtype of left side"}));

  // The initialiser has code that is copied too.
  DO(rejects(
    "interface val I1\n"
    "  fun one(): U8\n"
    "class C[A: Any val]\n"
    "  let x: U8 =\n"
    "    match U8(1)\n"
    "    | 1 | 2 => let y: String = C[A].f(); 1\n"
    "    else 2\n"
    "    end\n"
    "  fun tag f(): (A | None) => None\n"
    "  new create() => None\n"
    "  new create() iftype A <: I1 => None\n",
    {"right side must be a subtype of left side"}));
}

TEST_F(FieldInitTest, DifferentErrorsStay)
{
  // Two errors in one initialiser, one with the same text in the next field,
  // and one in each constructor's own code.
  DO(rejects(
    "class C\n"
    "  let x: U64 = nope + nope\n"
    "  let y: U64 = nope\n"
    "  new create() => nope\n"
    "  new other() => nope\n",
    {
      "can't find declaration of 'nope'", "can't find declaration of 'nope'",
      "can't find declaration of 'nope'", "can't find declaration of 'nope'",
      "can't find declaration of 'nope'"
    }));
}
