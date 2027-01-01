#include <gtest/gtest.h>
#include <utility>
#include <platform.h>
#include <codegen/gendesc.h>
#include <codegen/gentype.h>
#include <reach/reach.h>
#include "../../src/libponyrt/gc/embedflags.h"
#include "util.h"
#include "trace_holder_util.h"
#include <set>
#include <llvm-c/Core.h>
#include "llvm_config_begin.h"
#include <llvm/IR/Constants.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/Module.h>
#include "llvm_config_end.h"

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

// A trace that can reach a type whose objects can share an address with an
// object of another type goes to the runtime's routed entry points.

class CodegenEmbedTest : public PassTest
{
protected:
  // Calls to the named function, in functions whose name starts with prefix
  // and in the holder trace functions those call, counting each function once.
  // With mutability at 0 or more, only calls whose last argument is that
  // constant.
  size_t calls_to(const char* name, const char* prefix = "",
    int mutability = -1)
  {
    auto module = llvm::unwrap(compile->module);
    std::set<llvm::Function*> functions;

    for(auto& function : *module)
    {
      if(!function.getName().starts_with(prefix))
        continue;

      for(auto* f : with_holder_traces(&function))
        functions.insert(f);
    }

    size_t count = 0;

    for(auto* function : functions)
    {
      for(auto& block : *function)
      {
        for(auto& inst : block)
        {
          auto call = llvm::dyn_cast<llvm::CallBase>(&inst);
          if(call == nullptr)
            continue;

          auto callee = call->getCalledFunction();
          if((callee == nullptr) || (callee->getName() != name))
            continue;

          if(mutability >= 0)
          {
            auto last = llvm::dyn_cast<llvm::ConstantInt>(
              call->getArgOperand(call->arg_size() - 1));
            if((last == nullptr) || (last->getSExtValue() != mutability))
              continue;
          }

          count++;
        }
      }
    }

    return count;
  }

  uint8_t flags_of(const char* type_name)
  {
    reach_type_t* t = reach_type_name(compile->reach, type_name, &opt);
    if(t == NULL)
    {
      ADD_FAILURE() << "no reachable type " << type_name;
      return 0;
    }

    return ((compile_type_t*)t->c_type)->embed_flags;
  }

  // The size the compiler allocates for an object of the type, and the size
  // of its LLVM structure.
  std::pair<size_t, size_t> sizes_of(const char* type_name)
  {
    reach_type_t* t = reach_type_name(compile->reach, type_name, &opt);
    if(t == NULL)
    {
      ADD_FAILURE() << "no reachable type " << type_name;
      return {0, 0};
    }

    compile_type_t* c_t = (compile_type_t*)t->c_type;
    return {c_t->alloc_size,
      (size_t)LLVMABISizeOfType(compile->target_data, c_t->structure)};
  }
};

// Each class C has a finaliser. `flagged` is whether it has
// PONY_FINAL_NEEDS_NO_REFS.
TEST_F(CodegenEmbedTest, FinaliserThatNeedsNoRefsIsFlagged)
{
  struct
  {
    const char* name;
    const char* source;
    bool flagged;
  } cases[] = {
    {"reads no field",
      "class C\n"
      "  let a: Array[U8] = Array[U8]\n"
      "  fun _final() => @use_number(1)\n", true},
    {"reads a number",
      "class C\n"
      "  let n: U64 = 1\n"
      "  let a: Array[U8] = Array[U8]\n"
      "  fun _final() => @use_number(n)\n", true},
    {"reads a union of one primitive",
      "class C\n"
      "  let n: (U64 ref | U64 val) = 1\n"
      "  let a: Array[U8] = Array[U8]\n"
      "  fun _final() => let m = n\n", true},
    {"doesn't read its Pointer",
      "class C\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  let n: U64 = 1\n"
      "  fun _final() => @use_number(n)\n", true},
    {"embeds an Array, whose Pointer it can't read",
      "class C\n"
      "  embed a: Array[U8] = Array[U8]\n"
      "  let n: U64 = 1\n"
      "  fun _final() => @use_number(n)\n", true},
    {"reads a number of an embedded object",
      "class Inner\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  let n: U64 = 1\n"
      "class C\n"
      "  embed e: Inner = Inner\n"
      "  fun _final() => @use_number(e.n)\n", true},
    {"inherits it from a trait",
      "trait T\n"
      "  fun _final() => @use_number(1)\n"
      "class C is T\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  new create() => None\n", true},
    {"has only that of an embedded object, which reads a number",
      "class Inner\n"
      "  let n: U64 = 1\n"
      "  fun _final() => @use_number(n)\n"
      "class C\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  embed e: Inner = Inner\n"
      "  new create() => None\n", true},

    {"reads a Pointer only in an ifdef branch that isn't compiled",
      "class C\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  let n: U64 = 1\n"
      "  fun _final() =>\n"
      "    ifdef \"no_such_flag\" then @use_pointer(p)\n"
      "    else @use_number(n) end\n", true},
    {"reads a field of another object",
      "class Other\n"
      "  let a: Array[U8] = Array[U8]\n"
      "class C\n"
      "  let n: U64 = 1\n"
      "  fun _final() => let a = Other.a\n", true},

    {"reads a Pointer",
      "class C\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  fun _final() => @use_pointer(p)\n", false},
    {"reads a Pointer after a number, in a branch",
      "class C\n"
      "  var n: U64 = 1\n"
      "  var p: Pointer[U8] = Pointer[U8]\n"
      "  fun _final() => if n > 0 then @use_pointer(p) end\n", false},
    {"reads a Pointer through an alias",
      "type Raw is Pointer[U8]\n"
      "class C\n"
      "  let p: Raw = Pointer[U8]\n"
      "  fun _final() => @use_pointer(p)\n", false},
    {"takes the address of a Pointer",
      "use @use_address[None](p: Pointer[Pointer[U8] tag] tag)\n"
      "class C\n"
      "  var p: Pointer[U8] = Pointer[U8]\n"
      "  fun _final() => @use_address(addressof p)\n", false},
    {"gives the address in a Pointer as a number",
      "class C\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  fun _final() => @use_size(digestof p)\n", false},
    {"reads the Pointer of an embedded object without a finaliser",
      "class Inner\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  new create() => None\n"
      "class C\n"
      "  embed e: Inner = Inner\n"
      "  fun _final() => @use_pointer(e.p)\n", false},
    {"reads the Pointer of an embedded struct",
      "struct Inner\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  new create() => None\n"
      "class C\n"
      "  embed e: Inner = Inner\n"
      "  fun _final() => @use_pointer(e.p)\n", false},
    {"reads the Pointer of an object embedded in an embedded one",
      "class Inmost\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  new create() => None\n"
      "class Inner\n"
      "  embed i: Inmost = Inmost\n"
      "  new create() => None\n"
      "class C\n"
      "  embed e: Inner = Inner\n"
      "  fun _final() => @use_pointer(e.i.p)\n", false},
    {"reads no Pointer, but that of an embedded object does",
      "class Inner\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  fun _final() => @use_pointer(p)\n"
      "class C\n"
      "  embed e: Inner = Inner\n"
      "  fun _final() => @use_number(1)\n", false},
    {"has only that of an object two levels down, which reads a Pointer",
      "class Inmost\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  fun _final() => @use_pointer(p)\n"
      "class Inner\n"
      "  embed i: Inmost = Inmost\n"
      "  new create() => None\n"
      "class C\n"
      "  embed e: Inner = Inner\n"
      "  new create() => None\n", false},
    {"takes the address of a number",
      "use @use_address[None](p: Pointer[U64] tag)\n"
      "class C\n"
      "  var n: U64 = 1\n"
      "  let a: Array[U8] = Array[U8]\n"
      "  fun _final() => @use_address(addressof n)\n", false},
    {"takes the address of a number in an embedded struct",
      "use @use_address[None](p: Pointer[U64] tag)\n"
      "struct Inner\n"
      "  var n: U64 = 1\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  new create() => None\n"
      "class C\n"
      "  embed e: Inner = Inner\n"
      "  fun _final() => @use_address(addressof e.n)\n", false},
    {"gives the object to C",
      "use @use_object[None](o: C tag)\n"
      "class C\n"
      "  let a: Array[U8] = Array[U8]\n"
      "  fun _final() => @use_object(this)\n", false},
    {"gives the object to C in another method",
      "use @use_object[None](o: C tag)\n"
      "class C\n"
      "  let a: Array[U8] = Array[U8]\n"
      "  fun _final() => give()\n"
      "  fun tag give() => @use_object(this)\n", false},
    {"captures a Pointer in a lambda",
      "class C\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  fun _final() => {()(p) => @use_pointer(p) }()\n", false},
    {"captures a Pointer in an object literal",
      "class C\n"
      "  let p: Pointer[U8] = Pointer[U8]\n"
      "  fun _final() =>\n"
      "    object\n"
      "      let q: Pointer[U8] tag = p\n"
      "      fun apply() => @use_pointer(q)\n"
      "    end.apply()\n", false}
  };

  for(auto& test : cases)
  {
    SCOPED_TRACE(test.name);
    std::string src = std::string(
      "use @use_number[None](n: U64)\n"
      "use @use_size[None](n: USize)\n"
      "use @use_pointer[None](p: Pointer[U8] tag)\n") + test.source +
      "actor Main\n"
      "  new create(env: Env) => C\n";
    TEST_COMPILE(src.c_str());
    reach_type_t* t = reach_type_name(compile->reach, "C", &opt);
    ASSERT_NE(nullptr, t);
    ASSERT_NE(nullptr, ((compile_type_t*)t->c_type)->final_fn);
    EXPECT_EQ(test.flagged,
      (flags_of("C") & PONY_FINAL_NEEDS_NO_REFS) != 0);
  }
}

// Each instantiation of a generic class gets the flag only if its own
// finaliser doesn't need what the object refers to.
TEST_F(CodegenEmbedTest, FinaliserFlagIsPerInstantiation)
{
  const char* src =
    "use @use_number[None](n: U64)\n"
    "use @use_pointer[None](p: Pointer[U8] tag)\n"
    "class C[A]\n"
    "  let p: Pointer[U8] = Pointer[U8]\n"
    "  new create() => None\n"
    "  fun _final() iftype A <: U8 => @use_pointer(p)\n"
    "  fun _final() => @use_number(1)\n"
    "class D[A]\n"
    "  let p: Pointer[A] = Pointer[A]\n"
    "  let n: U64 = 1\n"
    "  new create() => None\n"
    "  fun _final() => @use_number(n)\n"
    "class E[A]\n"
    "  let p: Pointer[U8] = Pointer[U8]\n"
    "  new create() => None\n"
    "  fun _final() =>\n"
    "    iftype A <: U8 then @use_pointer(p) else @use_number(1) end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    E[U8]\n"
    "    E[U16]\n"
    "    C[U8]\n"
    "    C[U16]\n"
    "    D[U8]\n"
    "    D[Array[U8]]\n";
  TEST_COMPILE(src);

  EXPECT_EQ(0, flags_of("C_U8_val") & PONY_FINAL_NEEDS_NO_REFS);
  EXPECT_NE(0, flags_of("C_U16_val") & PONY_FINAL_NEEDS_NO_REFS);
  EXPECT_NE(0, flags_of("D_U8_val") & PONY_FINAL_NEEDS_NO_REFS);
  EXPECT_NE(0, flags_of("D_Array_U8_val_ref") & PONY_FINAL_NEEDS_NO_REFS);
  EXPECT_EQ(0, flags_of("E_U8_val") & PONY_FINAL_NEEDS_NO_REFS);
  EXPECT_NE(0, flags_of("E_U16_val") & PONY_FINAL_NEEDS_NO_REFS);
}

// The _final of an actor or a primitive can read anything. Only an object in a
// heap needs the flag, and only if it has a finaliser.
TEST_F(CodegenEmbedTest, OnlyAClassWithAFinaliserGetsTheFinaliserFlag)
{
  const char* src =
    "use @use_number[None](n: U64)\n"
    "primitive P\n"
    "  fun _final() => @use_number(1)\n"
    "class C\n"
    "  let n: U64 = 1\n"
    "actor Main\n"
    "  let a: Array[U8] = Array[U8]\n"
    "  new create(env: Env) =>\n"
    "    C\n"
    "    P\n"
    "  fun _final() => @use_number(1)\n";
  TEST_COMPILE(src);

  for(const char* name : {"P", "C", "Main"})
  {
    SCOPED_TRACE(name);
    EXPECT_EQ(0, flags_of(name) & PONY_FINAL_NEEDS_NO_REFS);
  }
}

TEST_F(CodegenEmbedTest, ProgramWithoutEmbedUsesPlainTraces)
{
  const char* src =
    "interface Thing\n"
    "  fun value(): U64\n"

    "class A is Thing\n"
    "  let s: String = \"a\"\n"
    "  fun value(): U64 => 1\n"

    "actor Keeper\n"
    "  var _t: (Thing | None) = None\n"
    "  be take(t: Thing iso) => _t = consume t\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Keeper.take(recover A end)";

  TEST_COMPILE(src);

  ASSERT_GT(calls_to("pony_traceknown") + calls_to("pony_traceunknown"), 0u);
  ASSERT_EQ(0u, calls_to("pony_traceknown_routed"));
  ASSERT_EQ(0u, calls_to("pony_traceunknown_routed"));
}

// A union of a tuple and a routed class (embedded at a struct's start): the
// trace that checks for a boxed tuple can also receive a C, so it must be
// routed.
TEST_F(CodegenEmbedTest, UnionWithTupleAndEmbeddedTypeIsRouted)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 7\n"

    "struct A\n"
    "  embed c: C = C\n"
    "  new create() => None\n"

    "actor Keeper\n"
    "  var _v: ((String, String) | C val) = (\"a\", \"b\")\n"
    "  be take(v: ((String, String) | C val)) => _v = v\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A val = recover A end\n"
    "    Keeper.take(a.c)";

  TEST_COMPILE(src);

  // Keeper traces the union when it receives it and when it collects.
  ASSERT_GT(calls_to("pony_traceunknown_routed", "Keeper$"), 0u);
  ASSERT_EQ(0u, calls_to("pony_traceunknown", "Keeper$"));
}

// A union that names a type alias, where no type is routed: the alias is
// unfolded, so the union's trace takes the plain path.
TEST_F(CodegenEmbedTest, UnionWithAnAliasOfPlainTypesIsNotRouted)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 7\n"

    "type Plain is (String | C val)\n"

    "actor Keeper\n"
    "  var _v: (Plain | Env) = \"a\"\n"
    "  be take(v: (Plain | Env)) => _v = v\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Keeper.take(recover val C end)";

  TEST_COMPILE(src);

  ASSERT_GT(calls_to("pony_traceunknown", "Keeper$"), 0u);
  ASSERT_EQ(0u, calls_to("pony_traceunknown_routed", "Keeper$"));
}

// A union that names an alias of an alias whose members include a routed
// class: the union's trace is routed.
TEST_F(CodegenEmbedTest, UnionWithAnAliasOfARoutedTypeIsRouted)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 7\n"

    "struct A\n"
    "  embed c: C = C\n"
    "  new create() => None\n"

    "type Inner is (String | C val)\n"
    "type Outer is (Inner | Env)\n"

    "actor Keeper\n"
    "  var _v: (Outer | None) = None\n"
    "  be take(v: (Outer | None)) => _v = v\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A val = recover A end\n"
    "    Keeper.take(a.c)";

  TEST_COMPILE(src);

  ASSERT_GT(calls_to("pony_traceunknown_routed", "Keeper$"), 0u);
  ASSERT_EQ(0u, calls_to("pony_traceunknown", "Keeper$"));
}

// A boxed tuple whose element can be a routed class: the element's trace
// falls back to the whole union, so it is routed.
TEST_F(CodegenEmbedTest, BoxedTupleWithARoutedElementIsRouted)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 1\n"

    "class D\n"
    "  var y: U64 = 2\n"

    "struct S\n"
    "  embed c: C = C\n"
    "  new create() => None\n"

    "actor Receiver\n"
    "  be take(v: (None | (U64, (C tag | D tag)))) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = S\n"
    "    let c: C tag = C\n"
    "    Receiver.take((U64(7), c))";

  TEST_COMPILE(src);

  ASSERT_GT(calls_to("pony_traceunknown_routed", "Receiver$"), 0u);
  ASSERT_EQ(0u, calls_to("pony_traceunknown", "Receiver$"));
}

// A boxed tuple of types that aren't routed takes the plain trace.
TEST_F(CodegenEmbedTest, BoxedTupleOfPlainTypesIsNotRouted)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 1\n"

    "class D\n"
    "  var y: U64 = 2\n"

    "struct S\n"
    "  embed c: C = C\n"
    "  new create() => None\n"

    "actor Receiver\n"
    "  be take(v: (None | (U64, D tag))) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = S\n"
    "    let d: D tag = D\n"
    "    Receiver.take((U64(7), d))";

  TEST_COMPILE(src);

  ASSERT_GT(calls_to("pony_traceunknown", "Receiver$"), 0u);
  ASSERT_EQ(0u, calls_to("pony_traceunknown_routed", "Receiver$"));
}

// A Pointer can point at the start of an object of another type and has no
// trace function, so a ref or a val Pointer is traced as opaque and with no
// type.
TEST_F(CodegenEmbedTest, KnownTraceOfAPointerHasNoType)
{
  const char* src =
    "class C\n"
    "  var p: Pointer[U8] = Pointer[U8]\n"
    "  let q: Pointer[U8] val = recover val Pointer[U8] end\n"

    "actor Keeper\n"
    "  be take(c: C iso) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Keeper.take(recover C end)";

  TEST_COMPILE(src);

  ASSERT_GE(calls_to("pony_trace", "C$"), 2u);
  ASSERT_EQ(0u, calls_to("pony_traceknown", "C$"));
  ASSERT_EQ(0u, calls_to("pony_traceknown_routed", "C$"));
  ASSERT_EQ(0u, calls_to("pony_traceunknown", "C$"));
  ASSERT_EQ(0u, calls_to("pony_traceunknown_routed", "C$"));
}

// A union that holds an intersection: a value that matches none of the
// intersection's types is traced by the fallback, which must choose the routed
// call by the whole union, since the value can be the struct's first field.
TEST_F(CodegenEmbedTest, NestedUnionFallbackIsRouted)
{
  const char* src =
    "class C\n"
    "  var v: U64 = 0\n"

    "struct S\n"
    "  embed c: C = C\n"
    "  new create() => None\n"

    "interface I1\n"
    "  fun i1(): U8\n"

    "interface I2\n"
    "  fun i2(): U8\n"

    "actor Main\n"
    "  var _f: (C tag | (I1 val & I2 val))\n"
    "  var _s: S\n"
    "  new create(env: Env) =>\n"
    "    _s = S\n"
    "    _f = _s.c";

  TEST_COMPILE(src);

  // The fallback traces opaque. A value that matched I1 or I2 is traced plain,
  // since no type that can share an address provides them.
  ASSERT_GT(calls_to("pony_traceunknown_routed", "Main$", PONY_TRACE_OPAQUE),
    0u);
  ASSERT_EQ(0u, calls_to("pony_traceunknown", "Main$", PONY_TRACE_OPAQUE));
}

// A field with no size at a struct's start sits at offset 0 with the field
// after it; the one with a non-zero size starts the struct.
TEST_F(CodegenEmbedTest, ZeroSizeFieldBeforeTheFirstRealField)
{
  const char* src =
    "struct Z\n"
    "  new create() => None\n"

    "class T\n"
    "  var x: U64 = 0\n"

    "struct S\n"
    "  embed z: Z = Z\n"
    "  embed t: T = T\n"
    "  var f: U64 = 0\n"
    "  new create() => None\n"

    "actor Main\n"
    "  var _s: S = S\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  reach_type_t* s = reach_type_name(compile->reach, "S", &opt);
  reach_type_t* t = reach_type_name(compile->reach, "T", &opt);
  ASSERT_NE(nullptr, s);
  ASSERT_NE(nullptr, t);
  ASSERT_EQ(t, gentype_first_embed(compile, s));

  ASSERT_NE(0, flags_of("S") & PONY_EMBED_ROUTED);
}

// Each reification is its own type: embedding one at a struct's start doesn't
// route another.
TEST_F(CodegenEmbedTest, OnlyTheEmbeddedReificationIsRouted)
{
  const char* src =
    "struct H\n"
    "  embed a: Array[U8] = Array[U8]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  var _h: H = H\n"
    "  var _b: Array[U16] = Array[U16]\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  ASSERT_NE(0, flags_of("Array_U8_val") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("Array_U16_val") & PONY_EMBED_ROUTED);
}

// A type embedded in an actor can be found inside one, and the actor must be
// findable from the address of that field.
TEST_F(CodegenEmbedTest, EmbeddedInAnActor)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 0\n"

    "class D\n"
    "  var y: U64 = 0\n"

    "class H\n"
    "  embed d: D = D\n"

    "class F\n"
    "  var z: U64 = 0\n"

    "class E\n"
    "  embed f: F = F\n"

    "actor Main\n"
    "  embed c: C = C\n"
    "  embed e: E = E\n"
    "  var _h: H = H\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  ASSERT_NE(0, flags_of("C") & PONY_EMBED_IN_ACTOR);
  // Embedded in an object that is embedded in an actor.
  ASSERT_NE(0, flags_of("F") & PONY_EMBED_IN_ACTOR);
  ASSERT_NE(0, flags_of("Main") & PONY_EMBED_ACTOR_LOOKUP);
  ASSERT_EQ(0, flags_of("D") & PONY_EMBED_IN_ACTOR);
  ASSERT_EQ(0, flags_of("H") & PONY_EMBED_ACTOR_LOOKUP);
}

// A trace through an interface or trait reaches every class that provides it,
// so it is routed when one of them is embedded at a struct's start.
TEST_F(CodegenEmbedTest, InterfaceAndTraitReachingAnEmbeddedClassAreRouted)
{
  const char* src =
    "interface I\n"
    "  fun i(): U64\n"

    "trait T\n"
    "  fun t(): U64\n"

    "class C is (I & T)\n"
    "  var x: U64 = 7\n"
    "  fun i(): U64 => x\n"
    "  fun t(): U64 => x\n"

    "struct A\n"
    "  embed c: C = C\n"
    "  new create() => None\n"

    "actor Keeper\n"
    "  var _i: (I val | None) = None\n"
    "  var _t: (T val | None) = None\n"
    "  be take_i(i: I val) => _i = i\n"
    "  be take_t(t: T val) => _t = t\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A val = recover A end\n"
    "    let k = Keeper\n"
    "    k.take_i(a.c)\n"
    "    k.take_t(a.c)";

  TEST_COMPILE(src);

  ASSERT_GT(calls_to("pony_traceunknown_routed", "Keeper$"), 0u);
  ASSERT_EQ(0u, calls_to("pony_traceunknown", "Keeper$"));
}

// A struct whose first field with a non-zero size isn't embedded doesn't share
// its address with an embedded object.
TEST_F(CodegenEmbedTest, StructStartingWithAPlainFieldIsNotRouted)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 0\n"

    "struct S\n"
    "  var a: U64 = 0\n"
    "  embed c: C = C\n"
    "  new create() => None\n"

    "actor Main\n"
    "  var _s: S = S\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  reach_type_t* s = reach_type_name(compile->reach, "S", &opt);
  ASSERT_NE(nullptr, s);
  ASSERT_EQ(nullptr, gentype_first_embed(compile, s));
  ASSERT_EQ(0, flags_of("S") & PONY_EMBED_ROUTED);
}

// A struct that starts with an embedded field is allocated with the
// shared-start allocator; a struct that starts with a plain field isn't.
TEST_F(CodegenEmbedTest, StructStartingWithEmbedUsesSharedStartAllocator)
{
  const char* src =
    "class E\n"
    "  var x: U64 = 0\n"

    "struct Shared\n"
    "  embed e: E = E\n"
    "  var y: U64 = 0\n"
    "  new create() => None\n"

    "struct Plain\n"
    "  var y: U64 = 0\n"
    "  embed e: E = E\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    make_shared()\n"
    "    make_plain()\n"
    "  fun make_shared(): Shared => Shared\n"
    "  fun make_plain(): Plain => Plain";

  TEST_COMPILE(src);

  ASSERT_GT(calls_to("pony_alloc_small_shared_start", "Main$ref_make_shared"),
    0u);
  ASSERT_EQ(0u,
    calls_to("pony_alloc_small_shared_start", "Main$ref_make_plain"));
  ASSERT_GT(calls_to("pony_alloc_small", "Main$ref_make_plain"), 0u);
}

// A trace of a field whose type is embedded at a struct's start is routed.
TEST_F(CodegenEmbedTest, KnownTraceOfAnEmbeddedTypeIsRouted)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 7\n"

    "struct A\n"
    "  embed c: C = C\n"
    "  new create() => None\n"

    "actor Keeper\n"
    "  var _c: C val = recover C end\n"
    "  be take(c: C val) => _c = c\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A val = recover A end\n"
    "    Keeper.take(a.c)";

  TEST_COMPILE(src);

  ASSERT_GT(calls_to("pony_traceknown_routed", "Keeper$"), 0u);
}

// A field with no size has its holder's address plus its offset, so it shares
// its address with whatever starts at that offset. These types are routed: the
// type with no size, a struct whose field with no size is at offset 0, and the
// type of a field with a size that starts where a field with no size is,
// directly or through the end of an embedded struct.
TEST_F(CodegenEmbedTest, TypesSharingTheAddressOfAFieldWithNoSizeAreRouted)
{
  const char* src =
    "struct Z\n"
    "  new create() => None\n"

    "class E\n"
    "  var x: U64 = 0\n"

    "class F\n"
    "  var x: U64 = 0\n"

    "class G\n"
    "  var x: U64 = 0\n"

    "class D\n"
    "  embed z: Z = Z\n"
    "  var x: U64 = 0\n"

    "class K\n"
    "  var x: U64 = 0\n"
    "  embed z: Z = Z\n"
    "  embed e: E = E\n"

    "struct EndsInZ\n"
    "  var y: U64 = 0\n"
    "  embed z: Z = Z\n"
    "  new create() => None\n"

    "class N\n"
    "  embed s: EndsInZ = EndsInZ\n"
    "  embed f: F = F\n"
    "  embed g: G = G\n"

    "struct AtStart\n"
    "  embed z: Z = Z\n"
    "  var x: U64 = 0\n"
    "  new create() => None\n"

    "struct InMiddle\n"
    "  var x: U64 = 0\n"
    "  embed z: Z = Z\n"
    "  var y: U64 = 0\n"
    "  new create() => None\n"

    "actor Main\n"
    "  var _d: D = D\n"
    "  var _k: K = K\n"
    "  var _n: N = N\n"
    "  var _a: AtStart = AtStart\n"
    "  var _m: InMiddle = InMiddle\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  ASSERT_NE(0, flags_of("Z") & PONY_EMBED_ROUTED);

  // An embedded class starts at the offset of the field with no size before
  // it, and so does the class after a struct that ends in one.
  ASSERT_NE(0, flags_of("E") & PONY_EMBED_ROUTED);
  ASSERT_NE(0, flags_of("F") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("G") & PONY_EMBED_ROUTED);

  // A struct shares its address with a field with no size at offset 0.
  ASSERT_NE(0, flags_of("AtStart") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("InMiddle") & PONY_EMBED_ROUTED);

  // A class starts with its descriptor, so no field of it is at its address.
  ASSERT_EQ(0, flags_of("D") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("K") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("N") & PONY_EMBED_ROUTED);
}

// A field with no size inside an embedded struct shares its address with the
// next field of that struct, so that field's type is routed. The same holds in
// an actor.
TEST_F(CodegenEmbedTest, TypeAfterAFieldWithNoSizeInsideAnEmbeddedStruct)
{
  const char* src =
    "struct Z\n"
    "  new create() => None\n"

    "class H\n"
    "  var x: U64 = 0\n"

    "class J\n"
    "  var x: U64 = 0\n"

    "struct S2\n"
    "  var x: U64 = 0\n"
    "  embed z: Z = Z\n"
    "  embed h: H = H\n"
    "  embed j: J = J\n"
    "  new create() => None\n"

    "class Holder\n"
    "  var y: U64 = 0\n"
    "  embed s: S2 = S2\n"

    "class K\n"
    "  var x: U64 = 0\n"

    "actor Act\n"
    "  var x: U64 = 0\n"
    "  embed z: Z = Z\n"
    "  embed k: K = K\n"

    "actor Main\n"
    "  var _h: Holder = Holder\n"
    "  new create(env: Env) =>\n"
    "    Act";

  TEST_COMPILE(src);

  ASSERT_NE(0, flags_of("H") & PONY_EMBED_ROUTED);

  // In an actor, the field after a field with no size is routed, and the
  // actor never is.
  ASSERT_NE(0, flags_of("K") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("Act") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("J") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("S2") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("Holder") & PONY_EMBED_ROUTED);
}

// A type gets one more byte of allocation when a field with no size is at its
// end, directly or through an embedded field that ends where the type ends, so
// the field's address is inside the allocation. A type with no size keeps size
// 0. The LLVM structure, and so the layout seen from C, doesn't change.
TEST_F(CodegenEmbedTest, AllocationSizeCoversAFieldWithNoSizeAtTheEnd)
{
  const char* src =
    "struct Z\n"
    "  new create() => None\n"

    "struct B\n"
    "  embed z: Z = Z\n"
    "  new create() => None\n"

    "struct EndsInZ\n"
    "  var y: U64 = 0\n"
    "  embed z: Z = Z\n"
    "  new create() => None\n"

    "class Direct\n"
    "  var x: U64 = 0\n"
    "  embed z: Z = Z\n"

    "class NestedNoSize\n"
    "  var x: U64 = 0\n"
    "  embed b: B = B\n"

    "class NestedSized\n"
    "  var x: U64 = 0\n"
    "  embed s: EndsInZ = EndsInZ\n"

    "class EndsInDirect\n"
    "  var x: U64 = 0\n"
    "  embed d: Direct = Direct\n"

    "class InMiddle\n"
    "  var x: U64 = 0\n"
    "  embed z: Z = Z\n"
    "  var y: U64 = 0\n"

    "class InTailPadding\n"
    "  var x: U64 = 0\n"
    "  var y: U8 = 0\n"
    "  embed z: Z = Z\n"

    "struct Outer\n"
    "  embed s: EndsInZ = EndsInZ\n"
    "  var w: U64 = 0\n"
    "  new create() => None\n"

    "actor A\n"
    "  var x: U64 = 0\n"
    "  embed z: Z = Z\n"

    "actor Main\n"
    "  var _d: Direct = Direct\n"
    "  var _n: NestedNoSize = NestedNoSize\n"
    "  var _s: NestedSized = NestedSized\n"
    "  var _e: EndsInDirect = EndsInDirect\n"
    "  var _m: InMiddle = InMiddle\n"
    "  var _p: InTailPadding = InTailPadding\n"
    "  var _o: Outer = Outer\n"
    "  var _b: B = B\n"
    "  new create(env: Env) =>\n"
    "    A";

  TEST_COMPILE(src);

  for(const char* name : {"Direct", "NestedNoSize", "NestedSized", "EndsInZ",
    "EndsInDirect", "A"})
  {
    auto sizes = sizes_of(name);
    ASSERT_EQ(sizes.second + 1, sizes.first) << name;
  }

  for(const char* name : {"InMiddle", "InTailPadding", "Outer", "B", "Z"})
  {
    auto sizes = sizes_of(name);
    ASSERT_EQ(sizes.second, sizes.first) << name;
  }

  ASSERT_EQ(0u, sizes_of("B").first);

  // EndsInZ is embedded at the start of Outer, and w starts where EndsInZ
  // ends, so EndsInZ's structure has its C size.
  ASSERT_EQ(8u, sizes_of("EndsInZ").second);
  ASSERT_EQ(16u, sizes_of("Outer").second);
}

// A known trace of an embedded field with no size goes to
// pony_traceknown_routed, which traces it as opaque: such a field can share
// its address with whatever starts at its offset.
TEST_F(CodegenEmbedTest, KnownTraceOfATypeWithNoSizeIsRouted)
{
  const char* src =
    "struct Z\n"
    "  new create() => None\n"

    "class D\n"
    "  embed z: Z = Z\n"
    "  var x: U64 = 0\n"

    "actor Keeper\n"
    "  var _z: Z val = recover Z end\n"
    "  be take(z: Z val) => _z = z\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let d: D val = recover D end\n"
    "    Keeper.take(d.z)";

  TEST_COMPILE(src);

  auto module = llvm::unwrap(compile->module);
  auto z_desc = module->getNamedGlobal("Z$Desc");
  ASSERT_NE(nullptr, z_desc);

  size_t routed = 0;
  size_t plain = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        auto call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if((call == nullptr) || (call->getCalledFunction() == nullptr))
          continue;

        llvm::StringRef callee = call->getCalledFunction()->getName();

        if(((callee != "pony_traceknown_routed") &&
          (callee != "pony_traceknown")) ||
          (call->getArgOperand(2)->stripPointerCasts() != z_desc))
          continue;

        if(callee == "pony_traceknown_routed")
          routed++;
        else
          plain++;
      }
    }
  }

  ASSERT_GT(routed, 0u);
  ASSERT_EQ(0u, plain);
}

// A struct's descriptor records the type at its start in the instance slot
// when that type is an embedded field with a non-zero size, and NULL otherwise.
TEST_F(CodegenEmbedTest, StructDescriptorNamesTheTypeAtItsStart)
{
  const char* src =
    "class E\n"
    "  var x: U64 = 0\n"

    "struct Shared\n"
    "  embed e: E = E\n"
    "  var y: U64 = 0\n"
    "  new create() => None\n"

    "struct Plain\n"
    "  var y: U64 = 0\n"
    "  embed e: E = E\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = Shared\n"
    "    let p = Plain";

  TEST_COMPILE(src);

  auto module = llvm::unwrap(compile->module);
  auto e_desc = module->getNamedGlobal("E$Desc");
  ASSERT_NE(nullptr, e_desc);

  for(const char* name : {"Shared$Desc", "Plain$Desc"})
  {
    SCOPED_TRACE(name);
    auto desc = module->getNamedGlobal(name);
    ASSERT_NE(nullptr, desc);
    ASSERT_TRUE(desc->hasInitializer());
    auto instance =
      desc->getInitializer()->getAggregateElement((unsigned)DESC_INSTANCE);
    ASSERT_NE(nullptr, instance);

    if(std::string(name) == "Shared$Desc")
      EXPECT_EQ(e_desc, instance->stripPointerCasts());
    else
      EXPECT_TRUE(instance->isNullValue());
  }
}

// The type of a struct's first embedded field with a non-zero size is flagged
// as possibly at the start of another type's allocation, through every level
// of nesting; a field embedded later in a struct isn't.
TEST_F(CodegenEmbedTest, TypeEmbeddedAtAStructsStartIsFlagged)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 0\n"

    "class L\n"
    "  var x: U64 = 0\n"

    "struct S\n"
    "  embed c: C = C\n"
    "  embed l: L = L\n"
    "  new create() => None\n"

    "struct T\n"
    "  embed s: S = S\n"
    "  var y: U64 = 0\n"
    "  new create() => None\n"

    "class H\n"
    "  var t: T = T\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = H";

  TEST_COMPILE(src);

  ASSERT_NE(0, flags_of("C") & PONY_EMBED_AT_START);
  ASSERT_NE(0, flags_of("S") & PONY_EMBED_AT_START);
  ASSERT_EQ(0, flags_of("L") & PONY_EMBED_AT_START);
  ASSERT_EQ(0, flags_of("T") & PONY_EMBED_AT_START);

  // A struct that starts with an embedded field shares its address with that
  // field, so it is routed too, at every level of the chain.
  ASSERT_NE(0, flags_of("C") & PONY_EMBED_ROUTED);
  ASSERT_NE(0, flags_of("S") & PONY_EMBED_ROUTED);
  ASSERT_NE(0, flags_of("T") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("L") & PONY_EMBED_ROUTED);

  // A field of the outer struct's type is traced through the routed call.
  ASSERT_GT(calls_to("pony_traceknown_routed", "H$"), 0u);
  ASSERT_EQ(0u, calls_to("pony_traceknown", "H$"));
}

// A struct that starts with an embedded field and is larger than the largest
// small allocation is allocated with the large shared-start allocator.
TEST_F(CodegenEmbedTest, LargeStructStartingWithEmbedUsesSharedStartAllocator)
{
  const char* src =
    "class E\n"
    "  var x: U64 = 0\n"

    "struct Pad\n"
    "  var p0: U64 = 0\n  var p1: U64 = 0\n  var p2: U64 = 0\n"
    "  var p3: U64 = 0\n  var p4: U64 = 0\n  var p5: U64 = 0\n"
    "  var p6: U64 = 0\n  var p7: U64 = 0\n"
    "  new create() => None\n"

    "struct Shared\n"
    "  embed e: E = E\n"
    "  embed a: Pad = Pad\n  embed b: Pad = Pad\n  embed c: Pad = Pad\n"
    "  embed d: Pad = Pad\n  embed f: Pad = Pad\n  embed g: Pad = Pad\n"
    "  embed h: Pad = Pad\n  embed i: Pad = Pad\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    make_shared()\n"
    "  fun make_shared(): Shared => Shared";

  TEST_COMPILE(src);

  ASSERT_GT(calls_to("pony_alloc_large_shared_start", "Main$ref_make_shared"),
    0u);
  ASSERT_EQ(0u,
    calls_to("pony_alloc_small_shared_start", "Main$ref_make_shared"));
}

// The descriptor type the compiler emits lays its fields out as the runtime's
// _pony_type_t does, at the indices named by DESC_*.
TEST_F(CodegenEmbedTest, DescriptorLayoutMatchesTheRuntime)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  LLVMTypeRef desc = compile->descriptor_type;
  LLVMTargetDataRef data = compile->target_data;
  auto offset = [&](unsigned index)
  {
    return (size_t)LLVMOffsetOfElement(data, desc, index);
  };

  EXPECT_EQ(offsetof(_pony_type_t, id), offset(DESC_ID));
  EXPECT_EQ(offsetof(_pony_type_t, size), offset(DESC_SIZE));
  EXPECT_EQ(offsetof(_pony_type_t, field_count), offset(DESC_FIELD_COUNT));
  EXPECT_EQ(offsetof(_pony_type_t, field_offset), offset(DESC_FIELD_OFFSET));
  EXPECT_EQ(offsetof(_pony_type_t, instance), offset(DESC_INSTANCE));
  EXPECT_EQ(offsetof(_pony_type_t, name), offset(DESC_NAME));
  EXPECT_EQ(offsetof(_pony_type_t, get_behavior_name),
    offset(DESC_GET_BEHAVIOR_NAME));
  EXPECT_EQ(offsetof(_pony_type_t, trace), offset(DESC_TRACE));
  EXPECT_EQ(offsetof(_pony_type_t, dispatch), offset(DESC_DISPATCH));
  EXPECT_EQ(offsetof(_pony_type_t, final), offset(DESC_FINALISE));
  EXPECT_EQ(offsetof(_pony_type_t, event_notify), offset(DESC_EVENT_NOTIFY));
  EXPECT_EQ(offsetof(_pony_type_t, might_reference_actor),
    offset(DESC_MIGHT_REFERENCE_ACTOR));
  EXPECT_EQ(offsetof(_pony_type_t, embed_flags), offset(DESC_EMBED_FLAGS));
  EXPECT_EQ(offsetof(_pony_type_t, traits), offset(DESC_TRAITS));
  EXPECT_EQ(offsetof(_pony_type_t, fields), offset(DESC_FIELDS));
  EXPECT_EQ(offsetof(_pony_type_t, vtable), offset(DESC_VTABLE));
}

// A type embedded only where it shares no address with another object, inside
// a class or an actor or after a struct's first field, takes the plain trace.
TEST_F(CodegenEmbedTest, TypeEmbeddedWithoutASharedAddressIsNotRouted)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 0\n"

    "class D\n"
    "  var x: U64 = 0\n"

    "class E\n"
    "  var x: U64 = 0\n"

    "class F\n"
    "  var x: U64 = 0\n"

    "class H\n"
    "  embed c: C = C\n"

    "struct S\n"
    "  embed f: F = F\n"
    "  embed e: E = E\n"
    "  new create() => None\n"

    "actor Main\n"
    "  embed d: D = D\n"
    "  var _h: H = H\n"
    "  var _s: S = S\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  ASSERT_EQ(0, flags_of("C") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("D") & PONY_EMBED_ROUTED);
  ASSERT_EQ(0, flags_of("E") & PONY_EMBED_ROUTED);
  ASSERT_NE(0, flags_of("F") & PONY_EMBED_ROUTED);
  ASSERT_NE(0, flags_of("D") & PONY_EMBED_IN_ACTOR);
}

// A value held through tag, in a program that has a tuple type, is traced
// through TraceTagRouted when the holder can reach a routed type, and through
// TraceTag when it can't. A value sent as plain Any val or Any iso is traced
// through TraceTopRouted or TraceTop by the same rule, and the receive traces
// it inline with pony_traceunknown_routed or pony_traceunknown.
TEST_F(CodegenEmbedTest, TagTraceIsRoutedWhenTheHolderCanReachARoutedType)
{
  for(bool routed : {true, false})
  {
    SCOPED_TRACE(routed ? "routed type reached" : "no routed type");
    std::string src =
      "class C\n"
      "  var x: U64 = 7\n";

    if(routed)
      src +=
        "struct A\n"
        "  embed c: C = C\n"
        "  new create() => None\n";

    src +=
      "actor Keeper\n"
      "  be take(x: Any tag) => None\n"
      "  be take_val(x: Any val) => None\n"
      "  be take_iso(x: Any iso) => None\n"

      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let k = Keeper\n"
      "    k.take((U64(1), U8(2)))\n"
      "    k.take_val((recover val C end, U8(2)))\n"
      "    k.take_iso(recover iso let t: Any ref = (C, C); t end)\n";

    if(routed)
      src +=
        "    let a: A val = recover A end\n"
        "    k.take(a.c)\n"
        "    k.take_val(a.c)\n"
        "    k.take_iso(recover iso C end)";
    else
      src +=
        "    k.take(C)\n"
        "    k.take_val(recover val C end)\n"
        "    k.take_iso(recover iso C end)";

    TEST_COMPILE(src.c_str());

    // The program's name prefixes the functions' names.
    auto calls_in = [&](const char* prefix, const char* suffix) -> size_t
    {
      size_t count = 0;

      for(auto& function : *llvm::unwrap(compile->module))
      {
        if(!function.getName().starts_with(prefix))
          continue;

        for(auto& block : function)
        {
          for(auto& inst : block)
          {
            auto call = llvm::dyn_cast<llvm::CallBase>(&inst);
            if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
              call->getCalledFunction()->getName().ends_with(suffix))
              count++;
          }
        }
      }

      return count;
    };

    auto ending = [&](const char* suffix) -> size_t
    {
      return calls_in("Main$", suffix);
    };

    // Both sends to each behaviour trace through the same function.
    EXPECT_EQ(routed ? 2u : 0u, ending("_TraceTagRouted.opaque"));
    EXPECT_EQ(routed ? 0u : 2u, ending("_TraceTag.opaque"));
    EXPECT_EQ(routed ? 2u : 0u, ending("_TraceTopRouted.imm"));
    EXPECT_EQ(routed ? 0u : 2u, ending("_TraceTop.imm"));
    EXPECT_EQ(routed ? 2u : 0u, ending("_TraceTopRouted.mut"));
    EXPECT_EQ(routed ? 0u : 2u, ending("_TraceTop.mut"));

    // Keeper's receives of take_val and take_iso trace an object inline.
    EXPECT_EQ(routed ? 2u : 0u,
      calls_in("Keeper$Dispatch", "pony_traceunknown_routed"));
    EXPECT_EQ(routed ? 0u : 2u,
      calls_in("Keeper$Dispatch", "pony_traceunknown"));
  }
}
