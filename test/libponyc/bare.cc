#include <gtest/gtest.h>
#include <platform.h>

#include <type/subtype.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERROR(src, err) \
  { const char* errs[] = {err, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define BARE_IN_UNION \
  "@{(U32): U32} val is a bare type, so it can't be a member of a union type"
#define BARE_IN_ISECT \
  "@{(U32): U32} val is a bare type, so it can't be a member of an " \
  "intersection type"


class BareTest : public PassTest
{};


TEST_F(BareTest, BareMethod_Simple)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  fun @foo() =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareMethod_ConstructorCantBeBare)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  new @foo() =>\n"
    "    None";

  TEST_ERROR(src, "actor constructor cannot specify bareness");
}


TEST_F(BareTest, BareMethod_BehaviourCantBeBare)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  be @foo() =>\n"
    "    None";

  TEST_ERROR(src, "actor behaviour cannot specify bareness");
}


TEST_F(BareTest, BareMethod_ThisReference)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  fun @foo() =>\n"
    "    this";

  TEST_ERROR(src, "can't reference 'this' in a bare method");
}


TEST_F(BareTest, BareMethod_Subtyping)
{
  const char* src =
    "interface I1\n"
    "  fun @foo()\n"

    "interface I2\n"
    "  fun bar()\n"

    "interface I3\n"
    "  fun foo()\n"

    "interface I4\n"
    "  fun @bar()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t = this\n"
    "    let o = object ref\n"
    "      fun foo() => None\n"
    "      fun @bar() => None\n"
    "    end\n"

    "    let i1: I1 = t\n"
    "    let i2: I2 = t\n"
    "    let i3: I3 = o\n"
    "    let i4: I4 = o\n"

    "  fun @foo() =>\n"
    "    None\n"

    "  fun bar() =>\n"
    "    None";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("t"), type_of("i3"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t"), type_of("i4"), NULL, &opt));
}


TEST_F(BareTest, BareMethod_AbstractCall)
{
  const char* src =
    "interface I\n"
    "  fun @foo()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    I.foo()";

  TEST_ERROR(src, "a bare method cannot be called on an abstract type "
    "reference");
}


TEST_F(BareTest, BareMethod_PartialApplicationYieldsBareLambda)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = this~foo()\n"

    "  fun @foo() => None";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareMethod_PartialApplicationArguments)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = this~foo(42)\n"

    "  fun @foo(x: U8) => None";

  TEST_ERROR(src, "the partial application of a bare method cannot take "
    "arguments");
}


TEST_F(BareTest, BareMethod_PartialApplicationTypeArguments)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = this~foo()\n"

    "  fun @foo[A](x: U8) => None";

  TEST_ERROR(src, "not enough type arguments");
}


TEST_F(BareTest, BareLambda_Simple)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{() => None}";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareLambda_IsVal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} val = @{() => None}";

  TEST_COMPILE(src);
}

TEST_F(BareTest, BareLambda_CantChangeCap)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{() => None} ref";

  TEST_ERROR(src, "a bare lambda can only have a 'val' capability");
}


TEST_F(BareTest, BareLambda_TypeCantChangeCap)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} ref = @{() => None}";

  TEST_ERROR(src, "a bare lambda can only have a 'val' capability");
}


TEST_F(BareTest, BareLambda_Captures)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{()(env) => None}";

  TEST_ERROR(src, "a bare lambda cannot specify captures");
}


TEST_F(BareTest, BareLambda_ThisReference)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{() => this}";

  TEST_ERROR(src, "can't reference 'this' in a bare method");
}


TEST_F(BareTest, BareLambda_ReceiverCap)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: @{()} = @{ref() => None}";

  TEST_ERROR(src, "a bare lambda cannot specify a receiver capability");
}


TEST_F(BareTest, BareLambda_TypeParameters)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = @{[A]() => None}";

  TEST_ERROR(src, "a bare lambda cannot specify type parameters");
}


TEST_F(BareTest, BareLambda_TypeTypeParameters)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: @{[A]()}";

  TEST_ERROR(src, "a bare lambda cannot specify type parameters");
}


TEST_F(BareTest, BareMethod_CantBePartial)
{
  const char* src =
    "primitive P\n"
    "  fun @foo() ? => error\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR(src, "a bare method cannot be partial");
}


TEST_F(BareTest, BareMethod_CantBePartialInInterface)
{
  const char* src =
    "interface I\n"
    "  fun @foo() ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR(src, "a bare method cannot be partial");
}


TEST_F(BareTest, BareMethod_CantBePartialInTrait)
{
  const char* src =
    "trait T\n"
    "  fun @foo() ?\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR(src, "a bare method cannot be partial");
}


TEST_F(BareTest, BareMethod_CantBePartialInObjectLiteral)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    object\n"
    "      fun @foo() ? => error\n"
    "    end";

  TEST_ERROR(src, "a bare method cannot be partial");
}


TEST_F(BareTest, BareMethod_HandlesErrorInBody)
{
  const char* src =
    "primitive H\n"
    "  fun apply(fail: Bool): I32 ? => if fail then error end; 1\n"

    "primitive P\n"
    "  fun @foo(fail: Bool): I32 =>\n"
    "    try H(fail)? else -1 end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.foo(true)";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareLambda_HandlesErrorInBody)
{
  const char* src =
    "primitive H\n"
    "  fun apply(fail: Bool): I32 ? => if fail then error end; 1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = @{(fail: Bool): I32 => try H(fail)? else -1 end}\n"
    "    x(true)";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareLambda_CantBePartial)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = @{() ? => error}";

  TEST_ERROR(src, "a bare lambda cannot be partial");
}


TEST_F(BareTest, BareLambda_TypeCantBePartial)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"

    "  fun foo(x: @{() ?}) => None";

  TEST_ERROR(src, "a bare lambda type cannot be partial");
}


TEST_F(BareTest, BareLambda_TypeCantBePartialInFFIDeclaration)
{
  const char* src =
    "use @foo[None](x: @{() ?})\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR(src, "a bare lambda type cannot be partial");
}


TEST_F(BareTest, BareLambda_Subtyping)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let concrete_bare = @{() => None}\n"
    "    let concrete_nonbare = {() => None}\n"
    "    let interface_bare: @{()} = concrete_bare\n"
    "    let interface_nonbare: {()} val = concrete_nonbare";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("concrete_bare"),
    type_of("interface_nonbare"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("concrete_nonbare"),
    type_of("interface_bare"), NULL, &opt));
}


TEST_F(BareTest, BareType_Union)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (U8 | @{()}) = @{() => None}";

  TEST_ERROR(src,
    "@{()} val is a bare type, so it can't be a member of a union type");
}


TEST_F(BareTest, BareType_Match)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (U8, @{()}) = (42, @{() => None})\n"
    "    match a\n"
    "    | (let _: U8, _) => None\n"
    "    end";

  TEST_ERROR(src, "a match operand cannot have a bare type");
}


TEST_F(BareTest, BareType_TypeArgument)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[@{()}]()\n"

    "  fun foo[A]() => None";

  TEST_ERROR(src, "a bare type cannot be used as a type argument");
}


TEST_F(BareTest, BareType_SubUnion)
{
  const char* src =
    "type BareFn is @{(U32): U32}\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let bare = @{(x: U32): U32 => x}\n"
    "    let bare_alias: BareFn = bare\n"
    "    let none: None = None\n"
    "    let nonbare = {(x: U32): U32 => x}\n"
    "    let nonbare_union: ({(U32): U32} val | None) = None";

  TEST_COMPILE(src);

  // A program can't write a union with a bare member, but a method guard
  // with `or` can narrow a type parameter's bound to one.
  ast_t* bare = type_of("bare");
  ast_t* bare_alias = type_of("bare_alias");
  ast_t* union_val = typeexpr_of(TK_UNIONTYPE, {"bare", "none"});
  ast_t* alias_union_val = typeexpr_of(TK_UNIONTYPE, {"bare_alias", "none"});
  ast_t* nonbare = type_of("nonbare");
  ast_t* nonbare_union = type_of("nonbare_union");

  ASSERT_ID(TK_NOMINAL, bare);
  ASSERT_ID(TK_TYPEALIASREF, bare_alias);
  ASSERT_ID(TK_NOMINAL, nonbare);
  ASSERT_ID(TK_UNIONTYPE, nonbare_union);

  EXPECT_FALSE(is_subtype(bare, union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype_constraint(bare, union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype_ignore_cap(bare, union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype(bare_alias, alias_union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype_constraint(bare_alias, alias_union_val, NULL, &opt));
  EXPECT_FALSE(is_subtype_ignore_cap(bare_alias, alias_union_val, NULL, &opt));

  EXPECT_TRUE(is_subtype(nonbare, nonbare_union, NULL, &opt));
  EXPECT_TRUE(is_subtype_constraint(nonbare, nonbare_union, NULL, &opt));
  EXPECT_TRUE(is_subtype_ignore_cap(nonbare, nonbare_union, NULL, &opt));

  errorframe_t frame = NULL;
  EXPECT_FALSE(is_subtype(bare, union_val, &frame, &opt));
  ASSERT_NE(frame, (errorframe_t)NULL);
  EXPECT_STREQ("a bare type cannot be in a union type", frame->msg);
  errorframe_discard(&frame);
}


TEST_F(BareTest, BareType_SubIsect)
{
  const char* src =
    "type BareFn is @{(U32): U32}\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let bare = @{(x: U32): U32 => x}\n"
    "    let bare_alias: BareFn = bare\n"
    "    let nonbare = {(x: U32): U32 => x}\n"
    "    let nonbare_isect: ({(U32): U32} val & {(U32): U32} val) = nonbare";

  TEST_COMPILE(src);

  // A program can't write an intersection with a bare member, but an iftype
  // condition can narrow a type parameter's bound to one.
  ast_t* bare = type_of("bare");
  ast_t* bare_alias = type_of("bare_alias");
  ast_t* isect_param = typeexpr_of(TK_ISECTTYPE, {"bare", "bare"});
  ast_t* alias_isect_param =
    typeexpr_of(TK_ISECTTYPE, {"bare_alias", "bare_alias"});
  ast_t* nonbare = type_of("nonbare");
  ast_t* nonbare_isect = type_of("nonbare_isect");

  ASSERT_ID(TK_NOMINAL, bare);
  ASSERT_ID(TK_TYPEALIASREF, bare_alias);
  ASSERT_ID(TK_NOMINAL, nonbare);
  ASSERT_ID(TK_ISECTTYPE, nonbare_isect);

  EXPECT_FALSE(is_subtype(bare, isect_param, NULL, &opt));
  EXPECT_FALSE(is_subtype_constraint(bare, isect_param, NULL, &opt));
  EXPECT_FALSE(is_subtype_ignore_cap(bare, isect_param, NULL, &opt));
  EXPECT_FALSE(is_subtype(bare_alias, alias_isect_param, NULL, &opt));
  EXPECT_FALSE(
    is_subtype_constraint(bare_alias, alias_isect_param, NULL, &opt));
  EXPECT_FALSE(
    is_subtype_ignore_cap(bare_alias, alias_isect_param, NULL, &opt));

  EXPECT_TRUE(is_subtype(nonbare, nonbare_isect, NULL, &opt));
  EXPECT_TRUE(is_subtype_constraint(nonbare, nonbare_isect, NULL, &opt));
  EXPECT_TRUE(is_subtype_ignore_cap(nonbare, nonbare_isect, NULL, &opt));

  errorframe_t frame = NULL;
  EXPECT_FALSE(is_subtype(bare, isect_param, &frame, &opt));
  ASSERT_NE(frame, (errorframe_t)NULL);
  EXPECT_STREQ("a bare type cannot be in an intersection type", frame->msg);
  errorframe_discard(&frame);
}


TEST_F(BareTest, BareType_IftypeReturnUnion)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](a: A): (@{(U32): U32} | A) =>\n"
    "    iftype A <: U32 then\n"
    "      @{(x: U32): U32 => x}\n"
    "    else\n"
    "      a\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.g[U32](1)\n"
    "    P.g[String](\"hi\")";

  TEST_ERROR(src, BARE_IN_UNION);
}


TEST_F(BareTest, BareType_IftypeExplicitReturnUnion)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](a: A): (@{(U32): U32} | A) =>\n"
    "    iftype A <: U32 then\n"
    "      return @{(x: U32): U32 => x}\n"
    "    else\n"
    "      a\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.g[U32](1)\n"
    "    P.g[String](\"hi\")";

  TEST_ERROR(src, BARE_IN_UNION);
}


TEST_F(BareTest, BareType_IftypeReturnIsect)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): ((@{(U32): U32} & @{(U32): U32}), A) ? =>\n"
    "    iftype A <: U32 then\n"
    "      (@{(x: U32): U32 => x}, U32(1))\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end";

  TEST_ERRORS_2(src, BARE_IN_ISECT, BARE_IN_ISECT);
}


TEST_F(BareTest, BareType_IftypeExplicitReturnIsect)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): ((@{(U32): U32} & @{(U32): U32}), A) ? =>\n"
    "    iftype A <: U32 then\n"
    "      return (@{(x: U32): U32 => x}, U32(1))\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end";

  TEST_ERRORS_2(src, BARE_IN_ISECT, BARE_IN_ISECT);
}


TEST_F(BareTest, BareType_IftypeReturnIsectElseBranch)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): (@{(U32): U32} & @{(U32): U32}) ? =>\n"
    "    iftype A <: U32 then\n"
    "      error\n"
    "    else\n"
    "      @{(n: U32): U32 => n}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end";

  TEST_ERRORS_2(src, BARE_IN_ISECT, BARE_IN_ISECT);
}


TEST_F(BareTest, BareType_TupleInUnionWithBareUnion)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (((@{(U32): U32} | U32), U32) | String) =\n"
    "      (@{(x: U32): U32 => x}, U32(1))";

  TEST_ERROR(src, BARE_IN_UNION);
}


TEST_F(BareTest, BareType_TupleInUnionWithBareIsect)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (((@{(U32): U32} & @{(U32): U32}), U32) | String) =\n"
    "      (@{(x: U32): U32 => x}, U32(1))";

  TEST_ERRORS_2(src, BARE_IN_ISECT, BARE_IN_ISECT);
}


TEST_F(BareTest, BareType_NonBareIftypeReturnUnion)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): (({(U32): U32} val | None), A) ? =>\n"
    "    iftype A <: U32 then\n"
    "      ({(x: U32): U32 => x}, U32(1))\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end\n"
    "    try P.g[String]()? end";

  TEST_COMPILE(src);
}


TEST_F(BareTest, BareType_NonBareIftypeReturnIsect)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](): (({(U32): U32} val & {(U32): U32} val), A) ? =>\n"
    "    iftype A <: U32 then\n"
    "      ({(x: U32): U32 => x}, U32(1))\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.g[U32]()? end\n"
    "    try P.g[String]()? end";

  TEST_COMPILE(src);
}

TEST_F(BareTest, BareLambda_UntypedParameterInferredFromContext)
{
  // The parameter's type comes from the bare lambda type it's assigned to.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: @{(U8): U8} = @{(x) => x}";

  TEST_COMPILE(src);
}
