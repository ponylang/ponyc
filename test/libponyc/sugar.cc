#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

#include <string>

#define TEST_COMPILE(src) DO(test_compile(src, "sugar"))
#define TEST_ERROR(src) DO(test_error(src, "sugar"))
#define TEST_EQUIV(src, expect) DO(test_equiv(src, "sugar", expect, "parse"))


class SugarTest: public PassTest
{};


TEST_F(SugarTest, DataType)
{
  const char* short_form =
    "primitive Foo";

  const char* full_form =
    "use \"builtin\"\n"
    "primitive val Foo\n"
    "  new val create(): Foo val^ => true";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ClassWithoutCreate)
{
  // Create constructor should be added if there isn't a create
  const char* short_form =
    "class iso Foo\n"
    "  let m:U32 = 3";

  const char* full_form =
    "use \"builtin\"\n"
    "class iso Foo\n"
    "  let m:U32\n"
    "  new iso create(): Foo iso^ =>\n"
    "    m = (3)\n"
    "    true";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ClassWithCreateConstructor)
{
  // Create constructor should not be added if it's already there
  const char* short_form =
    "class iso Foo\n"
    "  new create() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "class iso Foo\n"
    "  new ref create(): Foo ref^ => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ClassWithConstructor)
{
  // Create constructor should not be added if there's already a constructor
  const char* short_form =
    "class iso Foo\n"
    "  new make() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "class iso Foo\n"
    "  new ref make(): Foo ref^ => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ClassWithCreateFunction)
{
  // Create function doesn't clash with create constructor
  const char* short_form =
    "class Foo\n"
    "  fun ref create():U32 => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  fun ref create():U32 => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ClassWithoutFieldOrCreate)
{
  const char* short_form =
    "class iso Foo";

  const char* full_form =
    "use \"builtin\"\n"
    "class iso Foo\n"
    "  new iso create(): Foo iso^ => true";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ClassWithoutDefCap)
{
  const char* short_form =
    "class Foo";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  new iso create(): Foo iso^ => true";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ClassWithInitializedField)
{
  const char* short_form =
    "class Foo\n"
    "  let x: U8 = 1\n";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  let x: U8\n"
    "  new iso create(): Foo iso^ =>\n"
    "    x = (1)\n"
    "    true\n";
  TEST_EQUIV(short_form, full_form);
}

TEST_F(SugarTest, ClassWithInitializedFieldAndManyConstructors)
{
  const char* short_form =
    "class Foo\n"
    "  let x: U8 = 1\n"
    "  \n"
    "  new create1() => 1\n"
    "  new create2() => 2\n";
  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  let x: U8\n"
    "  \n"
    "  new ref create1(): Foo ref^ =>\n"
    "    x = (1)\n"
    "    1\n"
    "  \n"
    "  new ref create2(): Foo ref^ =>\n"
    "    x = (1)\n"
    "    2\n";

  TEST_EQUIV(short_form, full_form);
}

TEST_F(SugarTest, ClassWithInitializedFieldsAndDocString)
{
  const char* short_form =
    "class Foo\n"
    "  let x: U8 = 1\n"
    "  \n"
    "  new create() =>\n"
    "    \"\"\"\n"
    "    constructor docstring\n"
    "    \"\"\"\n"
    "    None\n";

  TEST_COMPILE(short_form);
  ast_t* foo = ast_childlast(file);
  ASSERT_NE(ast_id(foo), TK_NONE);

  AST_GET_CHILDREN(foo, id, typeparams, defcap, traits, members);

  ast_t* member = ast_child(members);
  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_NEW:
      {
        AST_GET_CHILDREN(member, cap, id, type_params, params, return_type,
          guard, error, body, docstring);

        ASSERT_EQ(ast_id(docstring), TK_STRING) <<
          "docstring has not been extracted from the constructor body";
        ASSERT_STREQ(ast_name(docstring), "constructor docstring\n") <<
          "docstring has not been extracted correctly";

        ASSERT_EQ(ast_childcount(body), 2) <<
          "docstring has not been purged from the iconstructor body";
        return;
      }
      default:
      {}
    }
    member = ast_sibling(member);
  }
  FAIL() << "no constructor found";
}


TEST_F(SugarTest, ActorWithInitializedField)
{
  // initializer should be added to every constructor
  const char* short_form =
    "actor Foo\n"
    "  let x: U8 = 1\n";

  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  let x: U8\n"
    "  new tag create(): Foo tag^ =>\n"
    "    x = (1)\n"
    "    true\n";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ActorWithInitializedFieldAndManyConstructors)
{
  const char* short_form =
    "actor Foo\n"
    "  let x: U8 = 1\n"
    "  \n"
    "  new create1() => 1\n"
    "  new create2() => 2\n";
  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  let x: U8\n"
    "  \n"
    "  new tag create1(): Foo tag^ =>\n"
    "    x = (1)\n"
    "    1\n"
    "  \n"
    "  new tag create2(): Foo tag^ =>\n"
    "    x = (1)\n"
    "    2\n";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ActorWithInitializedFieldsAndDocString)
{
  const char* short_form =
    "actor Foo\n"
    "  let x: U8 = 1\n"
    "  \n"
    "  new create() =>\n"
    "    \"\"\"\n"
    "    constructor docstring\n"
    "    \"\"\"\n"
    "    None\n";

  TEST_COMPILE(short_form);
  ast_t* foo = ast_childlast(file);
  ASSERT_NE(ast_id(foo), TK_NONE);

  AST_GET_CHILDREN(foo, id, typeparams, defcap, traits, members);

  ast_t* member = ast_child(members);
  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_NEW:
      {
        AST_GET_CHILDREN(member, cap, id, type_params, params, return_type,
          guard, error, body, docstring);

        ASSERT_EQ(ast_id(docstring), TK_STRING) <<
          "docstring has not been extracted from the constructor body";
        ASSERT_STREQ(ast_name(docstring), "constructor docstring\n") <<
          "docstring has not been extracted correctly";

        ASSERT_EQ(ast_childcount(body), 2) <<
          "docstring has not been purged from the iconstructor body";
        return;
      }
      default:
      {}
    }
    member = ast_sibling(member);
  }
  FAIL() << "no constructor found";
}


TEST_F(SugarTest, ActorWithCreateConstructor)
{
  // Create constructor should not be added if it's already there
  const char* short_form =
    "actor Foo\n"
    " new create() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  new tag create(): Foo tag^ => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ActorWithConstructor)
{
  // Create constructor should not be added if there's already a constructor
  const char* short_form =
    "actor Foo\n"
    " new make() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  new tag make(): Foo tag^ => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ActorWithCreateFunction)
{
  // Create function doesn't clash with create constructor
  const char* short_form =
    "actor Foo\n"
    "  fun ref create():U32 => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  fun ref create():U32 => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ActorWithCreateBehaviour)
{
  // Create behaviour doesn't clash with create constructor
  const char* short_form =
    "actor Foo\n"
    "  be create() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  be tag create():None => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ActorWithoutFieldOrCreate)
{
  const char* short_form =
    "actor Foo";

  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  new tag create(): Foo tag^ => true";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ActorWithoutDefCap)
{
  const char* short_form =
    "actor Foo";

  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  new tag create(): Foo tag^ => true";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, TraitWithCap)
{
  const char* short_form = "trait box Foo";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, TraitWithoutCap)
{
  const char* short_form =
    "trait Foo";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, TypeParamWithConstraint)
{
  const char* short_form =
    "class ref Foo[A: U32]\n"
    "  var create: U32";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, TypeParamWithoutConstraint)
{
  const char* short_form =
    "class ref Foo[A]\n"
  "  var create: U32";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo[A: A]\n"
    "  var create: U32";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ConstructorNoReturnType)
{
  const char* short_form =
    "class ref Foo\n"
    "  new create() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  new ref create(): Foo ref^ => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ConstructorInActor)
{
  const char* short_form =
    "actor Foo\n"
    "  new create() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  new tag create(): Foo tag^ => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ConstructorInDataType)
{
  const char* short_form =
    "primitive Foo\n"
    "  new create() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "primitive val Foo\n"
    "  new val create(): Foo val^ => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ConstructorInGenericClass)
{
  const char* short_form =
    "class Foo[A: B, C]\n"
    "  new bar() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo[A: B, C: C]\n"
    "  new ref bar(): Foo[A, C] ref^ => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, BehaviourReturnType)
{
  const char* short_form =
    "actor Foo\n"
    "  var create: U32\n"
    "  be foo() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "actor tag Foo\n"
    "  var create: U32\n"
    "  be tag foo():None => 3";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, FunctionComplete)
{
  const char* short_form =
    "class Foo\n"
    "  fun box foo(): U32 val => 3";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, FunctionNoReturnNoBody)
{
  const char* short_form =
    "trait Foo\n"
    "  fun foo()";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box foo(): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, FunctionNoReturnBody)
{
  const char* short_form =
    "trait Foo\n"
    "  fun foo() => 3";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box foo(): None => 3\n"
    "  None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, MethodParamMustBeId)
{
  const char* good1 =
    "trait Foo\n"
    "  fun foo(x: U64) => 3";

  TEST_COMPILE(good1);

  const char* good1_be =
    "trait Foo\n"
    "  be foo(x: U64) => 3";

  TEST_COMPILE(good1_be);

  const char* good1_new =
    "class Foo\n"
    "  new create(x: U64) => 3";

  TEST_COMPILE(good1_new);

  const char* bad1 =
    "trait Foo\n"
    "  fun foo(x.y(): U64) => 3";

  TEST_ERROR(bad1);

  const char* bad1_be =
    "trait Foo\n"
    "  be foo(x.y(): U64) => 3";

  TEST_ERROR(bad1_be);

  const char* bad1_new =
    "class Foo\n"
    "  new create(x.y(): U64) => 3";

  TEST_ERROR(bad1_new);

  const char* bad2 =
    "trait Foo\n"
    "  fun foo($: U64) => 3";

  TEST_ERROR(bad2);

  const char* bad2_be =
    "trait Foo\n"
    "  be foo($: U64) => 3";

  TEST_ERROR(bad2_be);

  const char* bad2_new =
    "class Foo\n"
    "  new create($: U64) => 3";

  TEST_ERROR(bad2_new);

  const char* bad3 =
    "trait Foo\n"
    "  fun foo(__: U64) => 3";

  TEST_ERROR(bad3);

  const char* bad3_be =
    "trait Foo\n"
    "  be foo(__: U64) => 3";

  TEST_ERROR(bad3_be);

  const char* bad3_new =
    "class Foo\n"
    "  new create(__: U64) => 3";

  TEST_ERROR(bad3_new);

  const char* bad4 =
    "trait Foo\n"
    "  fun foo(_x: U64) => 3";

  TEST_ERROR(bad4);

  const char* bad4_be =
    "trait Foo\n"
    "  be foo(_x: U64) => 3";

  TEST_ERROR(bad4_be);

  const char* bad4_new =
    "class Foo\n"
    "  new create(_x: U64) => 3";

  TEST_ERROR(bad4_new);

  const char* bad5 =
    "trait Foo\n"
    "  fun foo(_x: U64) => 3";

  TEST_ERROR(bad5);

  const char* bad5_be =
    "trait Foo\n"
    "  be foo(_x: U64) => 3";

  TEST_ERROR(bad5_be);

  const char* bad5_new =
    "class Foo\n"
    "  new create(_x: U64) => 3";

  TEST_ERROR(bad5_new);
}


TEST_F(SugarTest, FunctionParamTypeRequired)
{
  const char* good =
    "trait Foo\n"
    "  fun foo(x: U64) => 3";

  TEST_COMPILE(good);

  const char* bad =
    "trait Foo\n"
    "  fun foo(x) => 3";

  TEST_ERROR(bad);
}


TEST_F(SugarTest, FunctionGuardsNotAllowed)
{
  const char* good =
    "trait Foo\n"
    "  fun foo(x: U64) => 3";

  TEST_COMPILE(good);

  const char* bad =
    "trait Foo\n"
    "  fun foo(x: U64 where x > 0) => 3";

  TEST_ERROR(bad);
}


TEST_F(SugarTest, IfWithoutElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    if 1 then 2 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    if 1 then 2 else None end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, IfWithElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    if 1 then 2 else 3 end";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, NotIf)
{
  const char* short_form =
    "class Foo\n"
    "  fun f() =>\n"
    "    let a = true\n"
    "    if not if a then not a else a end then a end";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, WhileWithoutElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    while 1 do 2 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    while 1 do 2 else None end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, WhileWithElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    while 1 do 2 else 3 end";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, NotWhileWithElse)
{
  const char* short_form =
    "class Foo\n"
    "  fun f(): U32 val =>\n"
    "    let a = true\n"
    "    not while a do true else false end";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, TryWithElseAndThen)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    try 1 else 2 then 3 end";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, TryWithoutElseOrThen)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    try 1 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    try 1 else None then None end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, TryWithoutElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    try 1 then 2 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    $try_no_check 1 else None then 2 end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, TryWithoutThen)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    try 1 else 2 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    try 1 else 2 then None end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ForWithoutElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    for i in 1 do 2 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "  (\n"
    "    let $1 = (1)\n"
    "    while $1.has_next() do\n"
    "      let i = $try_no_check\n"
    "        $1.next()?\n"
    "      else\n"
    "        break\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      (2)\n"
    "    else None end\n"
    "  )";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ForWithElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    for i in 1 do 2 else 3 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "  (\n"
    "    let $1 = (1)\n"
    "    while $1.has_next() do\n"
    "      let i = $try_no_check\n"
    "        $1.next()?\n"
    "      else\n"
    "        break\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      (2)\n"
    "    else 3 end\n"
    "  )";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, NotForWithElse)
{
  const char* short_form =
    "class Foo\n"
    "  fun f()=>\n"
    "    not for i in 1 do true else false end";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, DestructuredFor)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    for (i, j) in 1 do 2 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "  (\n"
    "    let $1 = (1)\n"
    "    while $1.has_next() do\n"
    "      (let i, let j) = $try_no_check\n"
    "        $1.next()?\n"
    "      else\n"
    "        break\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      (2)\n"
    "    else None end\n"
    "  )";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, MultiIteratorForTwoIterators)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    for (i, j) in (1, 2) do 3 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "  (\n"
    "    let $1 = (1)\n"
    "    let $2 = (2)\n"
    "    while\n"
    "      if $1.has_next() then\n"
    "        if $2.has_next() then true else false end\n"
    "      else false end\n"
    "    do\n"
    "      (let i, let j) = $try_no_check\n"
    "        ($1.next()?, $2.next()?)\n"
    "      else\n"
    "        break\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      (3)\n"
    "    else None end\n"
    "  )";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, MultiIteratorForSingleName)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    for x in (1, 2) do 3 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "  (\n"
    "    let $1 = (1)\n"
    "    let $2 = (2)\n"
    "    while\n"
    "      if $1.has_next() then\n"
    "        if $2.has_next() then true else false end\n"
    "      else false end\n"
    "    do\n"
    "      let x = $try_no_check\n"
    "        ($1.next()?, $2.next()?)\n"
    "      else\n"
    "        break\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      (3)\n"
    "    else None end\n"
    "  )";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, MultiIteratorForThreeIterators)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    for (a, b, c) in (1, 2, 3) do 4 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "  (\n"
    "    let $1 = (1)\n"
    "    let $2 = (2)\n"
    "    let $3 = (3)\n"
    "    while\n"
    "      if $1.has_next() then\n"
    "        if $2.has_next() then\n"
    "          if $3.has_next() then true else false end\n"
    "        else false end\n"
    "      else false end\n"
    "    do\n"
    "      (let a, let b, let c) = $try_no_check\n"
    "        ($1.next()?, $2.next()?, $3.next()?)\n"
    "      else\n"
    "        break\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      (4)\n"
    "    else None end\n"
    "  )";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, MultiIteratorForWithElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    for (i, j) in (1, 2) do 3 else 4 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "  (\n"
    "    let $1 = (1)\n"
    "    let $2 = (2)\n"
    "    while\n"
    "      if $1.has_next() then\n"
    "        if $2.has_next() then true else false end\n"
    "      else false end\n"
    "    do\n"
    "      (let i, let j) = $try_no_check\n"
    "        ($1.next()?, $2.next()?)\n"
    "      else\n"
    "        break\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      (3)\n"
    "    else 4 end\n"
    "  )";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, MultiIteratorForNestedDestructure)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    for (a, (b, c)) in (1, 2) do 3 end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "  (\n"
    "    let $1 = (1)\n"
    "    let $2 = (2)\n"
    "    while\n"
    "      if $1.has_next() then\n"
    "        if $2.has_next() then true else false end\n"
    "      else false end\n"
    "    do\n"
    "      (let a, (let b, let c)) = $try_no_check\n"
    "        ($1.next()?, $2.next()?)\n"
    "      else\n"
    "        break\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      (3)\n"
    "    else None end\n"
    "  )";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, CaseWithBody)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(x)\n"
    "    |1 => 2\n"
    "    else\n"
    "      3\n"
    "    end";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, CaseWithBodyAndFollowingCase)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(x)\n"
    "    |1 => 2\n"
    "    |3 => 4\n"
    "    else\n"
    "      5\n"
    "    end";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, CaseWithNoBody)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(x)\n"
    "    |1\n"
    "    |2 => 3\n"
    "    else\n"
    "      4\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    match(x)\n"
    "    |1 => 3\n"
    "    |2 => 3\n"
    "    else\n"
    "      4\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, CaseWithNoBodyMultiple)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(x)\n"
    "    |1\n"
    "    |2\n"
    "    |3\n"
    "    |4 => 5\n"
    "    else\n"
    "      6\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    match(x)\n"
    "    |1 => 5\n"
    "    |2 => 5\n"
    "    |3 => 5\n"
    "    |4 => 5\n"
    "    else\n"
    "      6\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, CasePatternCapture)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(a)\n"
    "    | let x: U32 => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    match(a)\n"
    "    | $let x: U32 => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, CasePatternCaptureVar)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(a)\n"
    "    | var x: U32 => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_ERROR(short_form);
}


TEST_F(SugarTest, CasePatternCaptureInTuple)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(a)\n"
    "    | (let x: U32, let y: U16) => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    match(a)\n"
    "    | ($let x: U32, $let y: U16) => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, CasePatternCaptureInNestedTuple)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(a)\n"
    "    | (4, (let y: U16, _)) => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    match(a)\n"
    "    | (4, ($let y: U16, _)) => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, CasePatternCaptureNoType)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(a)\n"
    "    | let x => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_ERROR(short_form);
}


TEST_F(SugarTest, CasePatternCaptureTupleType)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(a)\n"
    "    | let x: (U32, U16) => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_ERROR(short_form);
}


TEST_F(SugarTest, CasePatternNotCaptureInSequence)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(a)\n"
    "    | (4\n"
    "       let x: U32) => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    match(a)\n"
    "    | (4\n"
    "       let x: U32) => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, MatchWithNoElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    match(x)\n"
    "    |1 => 2\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    match(x)\n"
    "    |1 => 2\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, UpdateLhsNotCall)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    foo = 1";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, UpdateNoArgs)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    foo() = 1";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    foo.update(where value $updatearg = 1)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, UpdateWithArgs)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    foo(2, 3 where bar = 4) = 1";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    foo.update(2, 3 where bar = 4, value $updatearg = 1)";

  TEST_EQUIV(short_form, full_form);
}


// Operator subsituation

TEST_F(SugarTest, Add)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 + 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.add(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Sub)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 - 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.sub(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Multiply)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 * 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.mul(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Divide)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 / 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.div(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Rem)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 % 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.rem(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, UnaryMinus)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    -1";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.neg()";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ShiftLeft)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 << 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.shl(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, ShiftRight)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 >> 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.shr(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, And)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 and 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.op_and(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Or)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 or 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.op_or(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Xor)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 xor 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.op_xor(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Not)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    not 1";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.op_not()";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Eq)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 == 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.eq(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Ne)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 != 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.ne(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Lt)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 < 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.lt(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Le)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 <= 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.le(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Gt)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 > 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.gt(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, Ge)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): U32 val =>\n"
    "    1 >= 2";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): U32 val =>\n"
    "    1.ge(2)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeSimple)
{
  const char* short_form =
    "trait Foo\n"
    "  fun f(x: {()})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box f(x: $T): None\n"

    "interface ref $T\n"
    "  fun box apply(): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeNamed)
{
  const char* short_form =
    "trait Foo\n"
    "  fun f(x: {bar ()})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box f(x: $T): None\n"

    "interface ref $T\n"
    "  fun box bar(): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeParamsAndReturn)
{
  const char* short_form =
    "trait Foo\n"
    "  fun f(x: {(U32, U16): Bool})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box f(x: $T): None\n"

    "interface ref $T\n"
    "  fun box apply($p1: U32, $p2: U16): Bool";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeFunTypeParams)
{
  const char* short_form =
    "trait Foo\n"
    "  fun f(x: {[A: F64, B: F32](A, U16): B})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box f(x: $T): None\n"

    "interface ref $T\n"
    "  fun box apply[A: F64, B: F32]($p1: A, $p2: U16): B";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeCapAndError)
{
  const char* short_form =
    "trait Foo\n"
    "  fun f(x: {ref (U32, U16): Bool ?})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box f(x: $T): None\n"

    "interface ref $T\n"
    "  fun ref apply($p1: U32, $p2: U16): Bool ?";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeScopeTypeParams)
{
  const char* short_form =
    "trait Foo[A: F64, B: F32]\n"
    "  fun f(x: {(A, U16): B})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: F64, B: F32]\n"
    "  fun box f(x: $T[A, B]): None\n"

    "interface ref $T[A: F64, B: F32]\n"
    "  fun box apply($p1: A, $p2: U16): B";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeScopeTypeParamsInFlet)
{
  const char* short_form =
    "class Foo[A: F64, B: F32]\n"
    "  let f: {(A, U16): B}";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo[A: F64, B: F32]\n"
    "  let f: $T[A, B]\n"
    "  new iso create(): Foo[A, B] iso^ =>\n"
    "    true\n"

    "interface ref $T[A: F64, B: F32]\n"
    "  fun box apply($p1: A, $p2: U16): B";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeSimpleAliased)
{
  const char* short_form =
    "type Foo is {()}";

  const char* full_form =
    "use \"builtin\"\n"
    "type Foo is $T\n"

    "interface ref $T\n"
    "  fun box apply(): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpoint)
{
  const char* short_form =
    "trait Foo[A: Any #read]\n"
    "  fun f(x: {(this->A)})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: Any #read]\n"
    "  fun box f(x: $T[A, this->String ref]): None\n"

    "interface ref $T[A: Any #read, $This: String #read]\n"
    "  fun box apply($p1: $This->A): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointInReturnType)
{
  const char* short_form =
    "trait Foo[A: Any #read]\n"
    "  fun f(x: {(): this->A})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: Any #read]\n"
    "  fun box f(x: $T[A, this->String ref]): None\n"

    "interface ref $T[A: Any #read, $This: String #read]\n"
    "  fun box apply(): $This->A";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointNoEntityTypeParams)
{
  const char* short_form =
    "trait Foo\n"
    "  fun f[A: Any #read](x: {(this->A)})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box f[A: Any #read](x: $T[A, this->String ref]): None\n"

    "interface ref $T[A: Any #read, $This: String #read]\n"
    "  fun box apply($p1: $This->A): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointInParamAndReturnType)
{
  const char* short_form =
    "trait Foo[A: Any #read]\n"
    "  fun f(x: {(this->A): this->A})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: Any #read]\n"
    "  fun box f(x: $T[A, this->String ref]): None\n"

    "interface ref $T[A: Any #read, $This: String #read]\n"
    "  fun box apply($p1: $This->A): $This->A";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointEntityAndMethodTypeParams)
{
  const char* short_form =
    "trait Foo[A: Any #read]\n"
    "  fun f[B: Any #read](x: {(this->A, B)})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: Any #read]\n"
    "  fun box f[B: Any #read](x: $T[A, B, this->String ref]): None\n"

    "interface ref $T[A: Any #read, B: Any #read, $This: String #read]\n"
    "  fun box apply($p1: $This->A, $p2: B): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointInTypeParamDefault)
{
  const char* short_form =
    "trait Foo[A: Any #read]\n"
    "  fun f(x: {[B = this->A](): B})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: Any #read]\n"
    "  fun box f(x: $T[A, this->String ref]): None\n"

    "interface ref $T[A: Any #read, $This: String #read]\n"
    "  fun box apply[B: B = $This->A](): B";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointNestedInTypeParam)
{
  const char* short_form =
    "trait Foo[A: Any #read]\n"
    "  fun f(x: {[B: {(): this->A} val](B): this->A})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: Any #read]\n"
    "  fun box f(x: $T1[A, this->String ref]): None\n"

    "interface ref $T1[A: Any #read, $This: String #read]\n"
    "  fun box apply[B: $T2[A, $This] val]($p1: B): $This->A\n"

    "interface ref $T2[A: Any #read, $This: String #read]\n"
    "  fun box apply(): $This->A";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointInRetainedConstraint)
{
  const char* short_form =
    "interface Boxed[X]\n"
    "trait Foo\n"
    "  fun f[A: Boxed[this->String ref] #read](x: {(A)})";

  const char* full_form =
    "use \"builtin\"\n"
    "interface ref Boxed[X: X]\n"
    "trait ref Foo\n"
    "  fun box f[A: Boxed[this->String ref] #read](\n"
    "    x: $T[A, this->String ref]): None\n"

    "interface ref $T[A: Boxed[$This->String ref] #read, $This: String #read]\n"
    "  fun box apply($p1: A): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointDropsUnusedEntityTypeParam)
{
  const char* short_form =
    "trait Foo[Unused, A: Any #read]\n"
    "  fun f(x: {(this->A)})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[Unused: Unused, A: Any #read]\n"
    "  fun box f(x: $T[A, this->String ref]): None\n"

    "interface ref $T[A: Any #read, $This: String #read]\n"
    "  fun box apply($p1: $This->A): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointInRecursiveConstraint)
{
  const char* short_form =
    "trait Foo\n"
    "  fun f[B: {(B): this->String ref} val](b: B)";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box f[B: $T[B, this->String ref] val](b: B): None\n"

    "interface ref $T[B: $T[B, $This->String ref] val, $This: String #read]\n"
    "  fun box apply($p1: B): $This->String ref";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointInTransitiveConstraint)
{
  const char* short_form =
    "interface Boxed[X]\n"
    "trait Foo\n"
    "  fun f[B: Boxed[A] #read, A: Boxed[this->String ref] #read](x: {(B)})";

  const char* full_form =
    "use \"builtin\"\n"
    "interface ref Boxed[X: X]\n"
    "trait ref Foo\n"
    "  fun box f[B: Boxed[A] #read, A: Boxed[this->String ref] #read](\n"
    "    x: $T[B, A, this->String ref]): None\n"

    "interface ref $T[B: Boxed[A] #read, A: Boxed[$This->String ref] #read,\n"
    "  $This: String #read]\n"
    "  fun box apply($p1: B): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeDropsUnusedTypeParamWithThisViewpoint)
{
  const char* short_form =
    "interface Boxed[X]\n"
    "trait Foo\n"
    "  fun f[Unused: Boxed[this->String ref] #read](x: {(): None})";

  const char* full_form =
    "use \"builtin\"\n"
    "interface ref Boxed[X: X]\n"
    "trait ref Foo\n"
    "  fun box f[Unused: Boxed[this->String ref] #read](x: $T): None\n"

    "interface ref $T\n"
    "  fun box apply(): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointDropsAllEnclosingTypeParams)
{
  const char* short_form =
    "trait Foo[Unused]\n"
    "  fun f(x: {(this->String ref)})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[Unused: Unused]\n"
    "  fun box f(x: $T[this->String ref]): None\n"

    "interface ref $T[$This: String #read]\n"
    "  fun box apply($p1: $This->String ref): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, BareLambdaTypeWithThisViewpoint)
{
  const char* short_form =
    "trait Foo[A: Any #read]\n"
    "  fun f(x: @{(): this->A})";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: Any #read]\n"
    "  fun box f(x: $T[A, this->String ref] val): None\n"

    "interface \\ponyint_bare\\ ref $T[A: Any #read, $This: String #read]\n"
    "  fun @apply(): $This->A";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypeWithThisViewpointInTypeParamConstraint)
{
  const char* short_form =
    "interface Boxed[X]\n"
    "trait Foo[A: Any #read]\n"
    "  fun f(x: {[B: Boxed[this->A] #read](B)})";

  const char* full_form =
    "use \"builtin\"\n"
    "interface ref Boxed[X: X]\n"
    "trait ref Foo[A: Any #read]\n"
    "  fun box f(x: $T[A, this->String ref]): None\n"

    "interface ref $T[A: Any #read, $This: String #read]\n"
    "  fun box apply[B: Boxed[$This->A] #read]($p1: B): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypesInTypeParamConstraint)
{
  const char* short_form =
    "trait Foo[A: ({(A): U8} | {(A): U16})]";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: ($T1[A] | $T2[A])]\n"

    "interface ref $T1[A: ($T1[A] | $T2[A])]\n"
    "  fun box apply($p1: A): U8\n"

    "interface ref $T2[A: ($T1[A] | $T2[A])]\n"
    "  fun box apply($p1: A): U16";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypesInTypeParamConstraintInOtherOrder)
{
  const char* short_form =
    "trait Foo[A: ({(A): U16} | {(A): U8})]";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: ($T2[A] | $T1[A])]\n"

    "interface ref $T2[A: ($T2[A] | $T1[A])]\n"
    "  fun box apply($p1: A): U16\n"

    "interface ref $T1[A: ($T2[A] | $T1[A])]\n"
    "  fun box apply($p1: A): U8";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypesInTypeParamConstraintOfAlias)
{
  const char* short_form =
    "trait Bar[X]\n"
    "type Foo[A: ({(A): U8} | {(A): U16})] is Bar[A]";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Bar[X: X]\n"
    "type Foo[A: ($T1[A] | $T2[A])] is Bar[A]\n"

    "interface ref $T1[A: ($T1[A] | $T2[A])]\n"
    "  fun box apply($p1: A): U8\n"

    "interface ref $T2[A: ($T1[A] | $T2[A])]\n"
    "  fun box apply($p1: A): U16";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypesInConstraintsOfTwoTypeParams)
{
  const char* short_form =
    "trait Foo[A: {(B): U8}, B: Bar[{(A): U16}], C: Any = {(B): U32}]\n"
    "trait Bar[X]";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: $T1[A, B], B: Bar[$T2[A, B]],\n"
    "  C: Any = $T3[A, B]]\n"
    "trait ref Bar[X: X]\n"

    "interface ref $T1[A: $T1[A, B], B: Bar[$T2[A, B]]]\n"
    "  fun box apply($p1: B): U8\n"

    "interface ref $T2[A: $T1[A, B], B: Bar[$T2[A, B]]]\n"
    "  fun box apply($p1: A): U16\n"

    "interface ref $T3[A: $T1[A, B], B: Bar[$T2[A, B]]]\n"
    "  fun box apply($p1: B): U32";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, LambdaTypesWithThisViewpointInTypeParamConstraint)
{
  // Each interface gets a $This, also the one whose lambda type has no this->,
  // because the constraint of its type parameter has one.
  const char* short_form =
    "trait Foo\n"
    "  fun f[A: ({(A): U8} | {(this->A): U16})](a: A)";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo\n"
    "  fun box f[A: ($T1[A, this->String ref] | $T2[A, this->String ref])](\n"
    "    a: A): None\n"

    "interface ref $T1[A: ($T1[A, $This->String ref] | $T2[A, $This->String ref]),\n"
    "  $This: String #read]\n"
    "  fun box apply($p1: A): U8\n"

    "interface ref $T2[A: ($T1[A, $This->String ref] | $T2[A, $This->String ref]),\n"
    "  $This: String #read]\n"
    "  fun box apply($p1: $This->A): U16";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, BareLambdaTypesInConstraintsOfTwoTypeParams)
{
  const char* short_form =
    "trait Foo[A: @{(B): U8}, B: @{(A): U16}]";

  const char* full_form =
    "use \"builtin\"\n"
    "trait ref Foo[A: $T1[A, B] val, B: $T2[A, B] val]\n"

    "interface \\ponyint_bare\\ ref $T1[A: $T1[A, B] val, B: $T2[A, B] val]\n"
    "  fun @apply($p1: B): U8\n"

    "interface \\ponyint_bare\\ ref $T2[A: $T1[A, B] val, B: $T2[A, B] val]\n"
    "  fun @apply($p1: A): U16";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, OneInterfaceForEachLambdaTypeInTypeParamConstraint)
{
  // If each copy of the constraint had lambda types of its own, these would
  // need 2^10 - 1 interfaces.
  std::string src = "trait Foo[A: (U8";

  for(int i = 0; i < 10; i++)
    src += " | {(A): U8}";

  src += ")]";
  TEST_COMPILE(src.c_str());

  size_t count = 0;

  for(ast_t* p = ast_child(ast_child(module)); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_INTERFACE)
      count++;
  }

  ASSERT_EQ((size_t)10, count);
}


TEST_F(SugarTest, LambdaTypeRetainedConstraintWithDroppedEntityTypeParam)
{
  const char* short_form =
    "interface Boxed[X]\n"
    "trait Foo[Unused]\n"
    "  fun f[A: Boxed[this->String ref] #read](x: {(A)})";

  const char* full_form =
    "use \"builtin\"\n"
    "interface ref Boxed[X: X]\n"
    "trait ref Foo[Unused: Unused]\n"
    "  fun box f[A: Boxed[this->String ref] #read](\n"
    "    x: $T[A, this->String ref]): None\n"

    "interface ref $T[A: Boxed[$This->String ref] #read, $This: String #read]\n"
    "  fun box apply($p1: A): None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, UseGuardNormalises)
{
  const char* short_form =
    "use \"test:Foo\" if (windows or linux) and not debug";

  const char* full_form =
    "use \"builtin\"\n"
    "use \"test:Foo\" if\n"
    "  $flag windows $ifdefor $flag linux\n"
    "  $ifdefand $ifdefnot $flag debug";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, UseGuardNeverTrue)
{
  const char* short_form =
    "use \"test:Foo\" if (debug and not debug)";

  TEST_ERROR(short_form);
}


TEST_F(SugarTest, UseGuardAlwaysTrue)
{
  const char* short_form =
    "use \"test:Foo\" if (debug or not debug)";

  TEST_COMPILE(short_form);
}


TEST_F(SugarTest, UseGuardUserFlagNormalises)
{
  const char* short_form =
    "use \"test:Foo\" if \"foo\"";

  const char* full_form =
    "use \"builtin\"\n"
    "use \"test:Foo\" if $flag foo";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, IfdefElseCondition)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f() =>\n"
    "    ifdef windows then\n"
    "      3\n"
    "    else\n"
    "      4\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): None =>\n"
    "    ifdef $flag windows $extra $ifdefnot $flag windows then\n"
    "      3\n"
    "    else\n"
    "      4\n"
    "    end\n"
    "    None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, IfdefSugarElse)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f() =>\n"
    "    ifdef windows then\n"
    "      3\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): None =>\n"
    "    ifdef $flag windows $extra $ifdefnot $flag windows then\n"
    "      3\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, NestedIfdefCondition)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f() =>\n"
    "    ifdef windows then\n"
    "      ifdef debug then\n"
    "        1\n"
    "      else\n"
    "        2\n"
    "      end\n"
    "    else\n"
    "      ifdef \"foo\" then\n"
    "        3\n"
    "      else\n"
    "        4\n"
    "      end\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): None =>\n"
    "    ifdef $flag windows\n"
    "    $extra $ifdefnot $flag windows then\n"
    "      ifdef $flag windows $ifdefand $flag debug\n"
    "      $extra $flag windows $ifdefand $ifdefnot $flag debug then\n"
    "        1\n"
    "      else\n"
    "        2\n"
    "      end\n"
    "    else\n"
    "      ifdef $ifdefnot $flag windows $ifdefand $flag foo\n"
    "      $extra $ifdefnot $flag windows $ifdefand $ifdefnot $flag foo then\n"
    "        3\n"
    "      else\n"
    "        4\n"
    "      end\n"
    "    end\n"
    "    None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, IfdefElseConditionNeverTrue)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f() =>\n"
    "    ifdef debug and not debug then\n"
    "      3\n"
    "    end";

  TEST_ERROR(short_form);
}


TEST_F(SugarTest, IfdefElseConditionAlwaysTrue)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f() =>\n"
    "    ifdef debug or not debug then\n"
    "      3\n"
    "    end";

  TEST_ERROR(short_form);
}


TEST_F(SugarTest, IfdefRiscvAndX86NeverTrue)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f() =>\n"
    "    ifdef riscv and x86 then\n"
    "      3\n"
    "    end";

  const char* errs[] = {"ifdef condition will never be true", NULL};
  DO(test_expected_errors(short_form, "sugar", errs));
}


// The expr pass turns an ifdef into an if whose condition is true or false.
// Return the id of that condition for the first if in the tree.
static token_id resolved_ifdef_condition(ast_t* ast)
{
  if(ast_id(ast) == TK_IF)
    return ast_id(ast_child(ast_child(ast)));

  for(ast_t* child = ast_child(ast); child != NULL;
    child = ast_sibling(child))
  {
    token_id id = resolved_ifdef_condition(child);

    if(id != TK_NONE)
      return id;
  }

  return TK_NONE;
}


TEST_F(SugarTest, IfdefRiscvOnRiscvTarget)
{
  // TearDown disposes opt.triple, which LLVM allocates.
  LLVMDisposeMessage(opt.triple);
  opt.triple = LLVMCreateMessage("riscv64-unknown-linux-gnu");

  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef riscv then None end";

  DO(test_compile(src, "expr"));
  ASSERT_EQ(TK_TRUE, resolved_ifdef_condition(module));
}


TEST_F(SugarTest, IfdefRiscvOnOtherTarget)
{
  LLVMDisposeMessage(opt.triple);
  opt.triple = LLVMCreateMessage("x86_64-unknown-linux-gnu");

  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef riscv then None end";

  DO(test_compile(src, "expr"));
  ASSERT_EQ(TK_FALSE, resolved_ifdef_condition(module));
}


TEST_F(SugarTest, NestedIfdefElseConditionNeverTrue)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f() =>\n"
    "    ifdef windows then\n"
    "      ifdef linux then\n"
    "        3\n"
    "      end\n"
    "    end";

  TEST_ERROR(short_form);
}


TEST_F(SugarTest, NestedIfdefElseConditionAlwaysTrue)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f() =>\n"
    "    ifdef windows then\n"
    "      ifdef windows then\n"
    "        3\n"
    "      end\n"
    "    end";

  TEST_ERROR(short_form);
}


TEST_F(SugarTest, IfdefPosix)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f() =>\n"
    "    ifdef posix then\n"
    "      3\n"
    "    else\n"
    "      4\n"
    "    end";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): None =>\n"
    "    ifdef $flag linux $ifdefor $flag osx $ifdefor $flag bsd\n"
    "    $extra $ifdefnot $noseq($flag linux $ifdefor $flag osx $ifdefor\n"
    "      $flag bsd) then\n"
    "      3\n"
    "    else\n"
    "      4\n"
    "    end\n"
    "    None";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, AsOperatorWithLambdaType)
{
  const char* short_form =
    "class Foo\n"
      "new create() =>\n"
        "let x = {():U32 => 0 }\n"
        "try x as {():U32} val end";

  TEST_COMPILE(short_form);
}


// Compile-time string literal concatenation

TEST_F(SugarTest, StringConcatBasic)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): String val =>\n"
    "    \"abc\" + \"def\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): String val =>\n"
    "    \"abcdef\"";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatChain)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): String val =>\n"
    "    \"a\" + \"b\" + \"c\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): String val =>\n"
    "    \"abc\"";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatEmptyLeft)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): String val =>\n"
    "    \"\" + \"abc\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): String val =>\n"
    "    \"abc\"";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatBothEmpty)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): String val =>\n"
    "    \"\" + \"\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): String val =>\n"
    "    \"\"";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatNoFoldRight)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(x: String): String val =>\n"
    "    \"abc\" + x";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(x: String): String val =>\n"
    "    \"abc\".add(x)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatNoFoldLeft)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(x: String): String val =>\n"
    "    x + \"abc\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(x: String): String val =>\n"
    "    x.add(\"abc\")";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatChainLiteralsBeforeVar)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(x: String): String val =>\n"
    "    \"a\" + \"b\" + x";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(x: String): String val =>\n"
    "    \"ab\".add(x)";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatChainLiteralsAfterVar)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(x: String): String val =>\n"
    "    x + \"a\" + \"b\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(x: String): String val =>\n"
    "    x.add(\"a\").add(\"b\")";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatChainVarBetweenLiterals)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(x: String): String val =>\n"
    "    \"a\" + x + \"b\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(x: String): String val =>\n"
    "    \"a\".add(x).add(\"b\")";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatChainLiteralsBothEnds)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(x: String): String val =>\n"
    "    \"a\" + \"b\" + x + \"c\" + \"d\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(x: String): String val =>\n"
    "    \"ab\".add(x).add(\"c\").add(\"d\")";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatChainMultipleVars)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(x: String): String val =>\n"
    "    \"a\" + \"b\" + x + \"c\" + \"d\" + x + \"e\" + \"f\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(x: String): String val =>\n"
    "    \"ab\".add(x).add(\"c\").add(\"d\").add(x).add(\"e\").add(\"f\")";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatPartialNoFold)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): String val ? =>\n"
    "    \"a\" +? \"b\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): String val ? =>\n"
    "    \"a\".add_partial(\"b\")?";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatChainThenPartial)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): String val ? =>\n"
    "    \"a\" + \"b\" +? \"c\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): String val ? =>\n"
    "    \"ab\".add_partial(\"c\")?";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatEmbeddedNull)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): String val =>\n"
    "    \"ab\\x00cd\" + \"ef\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): String val =>\n"
    "    \"ab\\x00cdef\"";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, StringConcatTrailingNull)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun f(): String val =>\n"
    "    \"ab\\x00\" + \"cd\"";

  const char* full_form =
    "use \"builtin\"\n"
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(): String val =>\n"
    "    \"ab\\x00cd\"";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarTest, RuntimeOverrideDefaultsParamDoesNotClashWithMember)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun rTo(): U8 => 1";

  DO(test_compile(src, "expr"));
}


TEST_F(SugarTest, RuntimeOverrideDefaultsParamDoesNotClashWithUseAlias)
{
  add_module("other", "primitive Q");

  const char* src =
    "use rto = \"other\"\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}


TEST_F(SugarTest, RuntimeOverrideDefaultsParamHasNiceName)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "scope"));

  ast_t* params =
    ast_childidx(lookup_member("Main", "runtime_override_defaults"), 3);
  ASSERT_EQ(1U, ast_childcount(params));
  ast_t* id = ast_child(ast_child(params));
  ASSERT_EQ('$', ast_name(id)[0]);
  ASSERT_STREQ("rto", ast_nice_name(id));
}


TEST_F(SugarTest, LambdaTypeParamDoesNotClashWithUseAlias)
{
  add_module("other", "primitive Q");

  const char* src =
    "use p1 = \"other\"\n"

    "class C\n"
    "  fun f(cb: {(U8): None}) => cb(1)";

  DO(test_compile(src, "expr"));
}


TEST_F(SugarTest, LambdaTypeParamCantBeNamed)
{
  const char* src =
    "class C\n"
    "  fun f(cb: {(U8): None}) => cb(where p1 = 1)";

  const char* errs[] = {
    "'p1' can't be passed by name to this method; pass it by position", NULL};
  DO(test_expected_errors(src, "expr", errs));
}
