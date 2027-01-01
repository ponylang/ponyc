#include <gtest/gtest.h>
#include <platform.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <ast/ast.h>
#include <ast/error.h>
#include <pkg/program.h>
#include <type/typealias.h>
#include <type/typeparam.h>
#include <type/written_type.h>

#include "util.h"

#define TEST_COMPILE(src, pass) DO(test_compile(src, pass))

static const char* const tuple_in_constraint = "constraint contains a tuple";
static const char* const arrow_in_constraint =
  "constraint contains an arrow type";
static const char* const hat_in_constraint =
  "can't specify ephemeral (^) in a type parameter constraint";
static const char* const hat_alias_in_constraint =
  "can't use an ephemeral (^) type in a type parameter constraint";
static const char* const cap_on_tuple = "can't apply a capability to a tuple";
static const char* const cap_on_bare =
  "bare types always have 'val' capability";

// A use of the aliases in `aliases`, and the one error it has. A NULL error
// means that it compiles.
typedef struct use_t
{
  const char* type;
  const char* error;
} use_t;

static const char* const aliases =
  "type Id[X] is X\n"
  "type Fn is @{(U8): U8}\n"
  "type Tup is (String, U8)\n"
  "type FnInTuple is ((Fn, U8) | None)\n"
  "type Opt[X] is (X | None)\n"
  "type Drop[X, Y] is Y\n"
  "type View[X] is box->X\n"
  "type ToVal[X] is X val\n"
  "type ToRef[X] is X ref\n"
  "type ToValDefault[X, Y = X val] is Y\n"
  "type ToValDeep[X] is ToVal[Id[X]]\n"
  "type ToValInArray[X] is Array[ToVal[X]]\n"
  "type Hat[X] is X^\n"
  "type Bang[X] is X!\n"
  "type Lam[Z] is {[A: Z](A): None}\n"
  "type LamRead[Z] is {[A: Z #read](A): None}\n"
  "type LamDeep[Z] is Lam[Id[Z]]\n"
  "type LamInLam[Z] is {({[A: Z](A): None}): None}\n"
  "type LamParam[Z] is {(Z val): None}\n"
  "type LamResult[Z] is {(): Z val}\n"
  "type LamParamDefault[Z] is {[A = Z val](A): None}\n"
  "type Far0[X] is Id[X]\n"
  "type Far1[X] is Far0[X]\n"
  "type Far2[X] is Far1[X]\n"
  "type LamDefault[Z, L = Lam[Z]] is L\n"
  "type Rec[Z] is (None | {[A: Z](A): Array[Rec[Z]]})\n"
  "type Swap[X, Y] is (None | {[A: X](A): Array[Swap[Y, X]]})\n";


class WrittenTypeTest : public PassTest
{
protected:
  // The interface of the lambda type that is the body of the alias `name`.
  ast_t* lambda_interface(const char* name)
  {
    ast_t* body = typealias_body(program_written_def(lookup_type(name)));
    return (ast_id(body) == TK_NOMINAL) ? (ast_t*)ast_data(body) : NULL;
  }

  // Check that the errors are at these places, in this order.
  void check_places(const std::vector<std::pair<size_t, size_t>>& places)
  {
    size_t i = 0;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next, i++)
    {
      ASSERT_LT(i, places.size()) << e->msg;
      EXPECT_EQ(places[i].first, e->line) << e->msg;
      EXPECT_EQ(places[i].second, e->pos) << e->msg;
    }

    ASSERT_EQ(places.size(), i);
  }

  // Check that the first error has a note at this place with this text.
  void check_note(size_t line, size_t pos, const char* text)
  {
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    std::string notes;

    for(errormsg_t* note = e->frame; note != NULL; note = note->frame)
    {
      if((note->line == line) && (note->pos == pos) &&
        (strstr(note->msg, text) != NULL))
        return;

      notes += std::to_string(note->line) + ":" + std::to_string(note->pos) +
        ": " + note->msg + "\n";
    }

    ADD_FAILURE() << line << ":" << pos << ": " << text << " isn't in:\n"
      << notes;
  }

  // Compile `before`, the type of each of `uses`, and `after`. An error has to
  // be at a place in that type.
  void check_uses(const char* before, const use_t* uses, size_t count,
    const char* after)
  {
    for(size_t i = 0; i < count; i++)
    {
      SCOPED_TRACE(uses[i].type);
      TearDown();
      SetUp();
      std::string src = std::string(aliases) + before + uses[i].type + after;

      if(uses[i].error == NULL)
      {
        EXPECT_NO_FATAL_FAILURE(test_compile(src.c_str(), "expr"));

        for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
          e = e->next)
          ADD_FAILURE() << e->line << ":" << e->pos << ": " << e->msg;
      } else {
        const char* errors[] = {uses[i].error, NULL};
        EXPECT_NO_FATAL_FAILURE(
          test_expected_errors(src.c_str(), "expr", errors));

        std::string start = std::string(aliases) + before;
        size_t line = 1 + std::count(start.begin(), start.end(), '\n');
        size_t pos = start.size() - start.rfind('\n');
        errormsg_t* e = errors_get_first(opt.check.errors);
        ASSERT_NE((void*)NULL, e);
        EXPECT_EQ(line, e->line);
        EXPECT_GE(e->pos, pos);
        EXPECT_LT(e->pos, pos + strlen(uses[i].type));
      }
    }
  }
};

#define CHECK_USES(before, uses, after) \
  DO(check_uses(before, uses, sizeof(uses) / sizeof(uses[0]), after))


TEST_F(WrittenTypeTest, KeepsViewpointThatFlattenReduces)
{
  const char* src =
    "type Id[X] is X\n"
    "type View is Array[box->String ref]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun f(a: Id[View]) => None";

  TEST_COMPILE(src, "expr");

  ast_t* def = lookup_type("View");
  ast_t* written = program_written_def(def);
  ASSERT_NE((void*)NULL, written);

  ast_t* arg = ast_child(ast_childidx(typealias_body(def), 2));
  ast_t* written_arg = ast_child(ast_childidx(typealias_body(written), 2));

  // Without the first check, the test would pass if flatten changed nothing.
  ASSERT_ID(TK_NOMINAL, arg);
  ASSERT_ID(TK_ARROW, written_arg);
}


TEST_F(WrittenTypeTest, KeepsMembersThatFoldingRemoves)
{
  const char* src =
    "interface I1\n"
    "  fun f(): U8\n"
    "interface I2\n"
    "  fun f(): U8\n"
    "type Two is ((I1, U8) | (I2, U8))\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src, "expr");

  ast_t* def = lookup_type("Two");
  ASSERT_ID(TK_TUPLETYPE, typealias_body(def));
  ast_t* body = typealias_body(program_written_def(def));
  ASSERT_ID(TK_UNIONTYPE, body);
  ASSERT_EQ((size_t)2, ast_childcount(body));
}


TEST_F(WrittenTypeTest, AliasParameterMatchesByRoot)
{
  const char* src =
    "type Pair[X, Y = X] is (X | Array[Y])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun f(a: Pair[String]) => None";

  TEST_COMPILE(src, "expr");

  ast_t* def = lookup_type("Pair");
  ast_t* written = program_written_def(def);
  ast_t* x = ast_child(ast_childidx(def, 1));
  ast_t* ref = ast_child(typealias_body(written));
  ASSERT_ID(TK_TYPEPARAMREF, ref);
  ASSERT_EQ(typeparam_root(x), typeparam_root((ast_t*)ast_data(ref)));

  ast_t* deflt = ast_childidx(ast_childidx(ast_childidx(written, 1), 1), 2);
  ASSERT_ID(TK_TYPEPARAMREF, deflt);
  ASSERT_EQ(typeparam_root(x), typeparam_root((ast_t*)ast_data(deflt)));
}


TEST_F(WrittenTypeTest, LambdaInterfaceParameterMatchesByRoot)
{
  // The sugar pass gives the interface of the lambda type its own copy of Z.
  // The method's constraint must lead to that copy, and the body's type
  // argument to the alias's Z.
  const char* src =
    "type Lam[Z] is {[A: Array[box->Z]](A): None}\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun f(a: Lam[String]) => None";

  TEST_COMPILE(src, "final");

  ast_t* alias = lookup_type("Lam");
  ast_t* body = typealias_body(program_written_def(alias));
  ast_t* arg = ast_child(ast_childidx(body, 2));
  ASSERT_ID(TK_TYPEPARAMREF, arg);
  ast_t* z = ast_child(ast_childidx(alias, 1));
  ASSERT_EQ(typeparam_root(z), typeparam_root((ast_t*)ast_data(arg)));

  ast_t* iface = lambda_interface("Lam");
  ASSERT_NE((void*)NULL, iface);
  ast_t* written = program_written_def(iface);
  ASSERT_NE((void*)NULL, written);

  ast_t* method = ast_child(ast_childidx(written, 4));
  ast_t* a = ast_child(ast_childidx(method, 2));
  ast_t* arrow = ast_child(ast_childidx(ast_childidx(a, 1), 2));
  ASSERT_ID(TK_ARROW, arrow);
  ast_t* ref = ast_childidx(arrow, 1);
  ASSERT_ID(TK_TYPEPARAMREF, ref);

  ast_t* root = typeparam_root((ast_t*)ast_data(ref));
  ASSERT_EQ(ast_child(ast_childidx(iface, 1)), root);
  ASSERT_NE(typeparam_root(z), root);
}


TEST_F(WrittenTypeTest, NestedLambdaInterfaceParameterMatchesByRoot)
{
  const char* src =
    "type Lam[Z] is {({[A: Z](A): None}): None}\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"
    "  fun f(a: Lam[String]) => None";

  TEST_COMPILE(src, "final");

  ast_t* outer = lambda_interface("Lam");
  ast_t* written = program_written_def(outer);
  ASSERT_NE((void*)NULL, written);

  ast_t* method = ast_child(ast_childidx(written, 4));
  ast_t* param = ast_childidx(ast_child(ast_childidx(method, 3)), 1);
  ASSERT_ID(TK_NOMINAL, param);

  ast_t* arg = ast_child(ast_childidx(param, 2));
  ASSERT_ID(TK_TYPEPARAMREF, arg);
  ASSERT_EQ(ast_child(ast_childidx(outer, 1)),
    typeparam_root((ast_t*)ast_data(arg)));

  ast_t* inner = (ast_t*)ast_data(param);
  ast_t* written_inner = program_written_def(inner);
  ASSERT_NE((void*)NULL, written_inner);
  method = ast_child(ast_childidx(written_inner, 4));
  ast_t* ref = ast_childidx(ast_child(ast_childidx(method, 2)), 1);
  ASSERT_ID(TK_TYPEPARAMREF, ref);
  ASSERT_EQ(ast_child(ast_childidx(inner, 1)),
    typeparam_root((ast_t*)ast_data(ref)));
}


TEST_F(WrittenTypeTest, NoCopyOfLambdaInterfaceOutsideAnAlias)
{
  const char* src =
    "class C[Z: Any val]\n"
    "  fun f(a: {(Z): None} val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src, "expr");

  ast_t* members = ast_childidx(lookup_type("C"), 4);
  ast_t* f = NULL;

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if((ast_id(m) == TK_FUN) && !strcmp(ast_name(ast_childidx(m, 1)), "f"))
      f = m;
  }

  ASSERT_NE((void*)NULL, f);
  ast_t* type = ast_childidx(ast_child(ast_childidx(f, 3)), 1);
  ASSERT_ID(TK_NOMINAL, type);
  ASSERT_ID(TK_INTERFACE, (ast_t*)ast_data(type));
  ASSERT_EQ((void*)NULL, program_written_def((ast_t*)ast_data(type)));
}


TEST_F(WrittenTypeTest, Constraint)
{
  use_t uses[] =
  {
    {"String val", NULL},
    {"Id[String val]", NULL},
    {"Array[Id[box->String ref]]", NULL},
    {"Array[Tup]", NULL},
    {"{(): Hat[String iso]} val", NULL},
    {"Drop[Id[String val^], String val]", NULL},
    {"Drop[Id[box->String ref], String val]", NULL},
    {"Drop[Tup, String val]", NULL},

    {"Id[box->String ref]", arrow_in_constraint},
    {"Id[box->String ref] val", arrow_in_constraint},
    {"Id[Id[val->String ref]]", arrow_in_constraint},
    {"(Id[box->String ref] val | None)", arrow_in_constraint},
    {"View[String ref] val", arrow_in_constraint},
    {"ToValDefault[box->String ref]", arrow_in_constraint},

    {"Tup", tuple_in_constraint},
    {"Id[Tup]", tuple_in_constraint},
    {"Opt[Tup]", tuple_in_constraint},
    {"Drop[None, Tup]", tuple_in_constraint},
    {"Far2[Tup]", tuple_in_constraint},

    {"Id[String val^]", hat_alias_in_constraint},
    {"Id[String iso^]", hat_alias_in_constraint},
    {"Id[String val]^", hat_in_constraint},
    {"Id[String iso!]^", hat_in_constraint},
    {"Hat[String val]", hat_alias_in_constraint},
    {"Hat[Bang[String iso]]", hat_alias_in_constraint},
    {"(Id[String val^] | None)", hat_alias_in_constraint},
    {"Id[String val^] val^", hat_in_constraint},
    {"Id[String] #any*^", hat_in_constraint},
    {"(Id[box->String ref] | Id[String val^])", hat_alias_in_constraint},

    {"Id[String val^] val", NULL},
    {"Id[String val^] #any", NULL},
    {"Id[String val^]!", NULL},
    {"Id[Id[String val^] val]", NULL},
    {"Bang[Hat[String val]]", NULL},
    {"ToVal[String iso]", NULL}
  };

  CHECK_USES("primitive P\n  fun f[A: ", uses, "]() => None");
}


TEST_F(WrittenTypeTest, ConstraintOfALambdaTypeInAnAlias)
{
  use_t uses[] =
  {
    {"Lam[String val]", NULL},
    {"Lam[Id[String val^] val]", NULL},
    {"Lam[Array[(String, U8)]]", NULL},
    {"Rec[String val]", NULL},
    {"Swap[String val, U8]", NULL},
    {"LamRead[String]", NULL},

    {"Lam[String val^]", hat_alias_in_constraint},
    {"Lam[Id[String val^]]", hat_alias_in_constraint},
    {"Lam[String val^] val", hat_alias_in_constraint},
    {"Lam[(String, U8)]", tuple_in_constraint},
    {"Lam[(String, U8)] val", tuple_in_constraint},
    {"Lam[(Tup | None)]", tuple_in_constraint},
    {"Lam[box->String ref]", arrow_in_constraint},
    {"Lam[Id[box->String ref] val]", arrow_in_constraint},
    {"LamDeep[Tup]", tuple_in_constraint},
    {"LamInLam[Tup]", tuple_in_constraint},
    {"LamDefault[Tup]", tuple_in_constraint},
    {"Array[Lam[Tup]]", tuple_in_constraint},
    {"(Lam[Tup] | None)", tuple_in_constraint},
    {"Rec[Tup]", tuple_in_constraint},
    {"Swap[String val, Tup]", tuple_in_constraint},
    {"LamRead[box->String ref]", arrow_in_constraint}
  };

  CHECK_USES("primitive P\n  fun f(a: ", uses, ") => None");
}


TEST_F(WrittenTypeTest, CapabilityOnATuple)
{
  use_t uses[] =
  {
    {"ToVal[String]", NULL},
    {"ToVal[Opt[(String ref, U8)]]", NULL},
    {"ToVal[(Tup | None)]", NULL},
    {"Drop[ToVal[String], Tup]", NULL},
    {"ToVal[Array[Tup]]", NULL},
    {"LamParam[Opt[Tup]]", NULL},

    {"Tup val", cap_on_tuple},
    {"Id[Tup] val", cap_on_tuple},
    {"Id[(String ref, U8)] val", cap_on_tuple},
    {"View[Tup] val", cap_on_tuple},
    {"ToVal[(String ref, U8)]", cap_on_tuple},
    {"ToVal[Tup]", cap_on_tuple},
    {"ToVal[box->Tup]", cap_on_tuple},
    {"ToValDeep[Tup]", cap_on_tuple},
    {"ToValDefault[Tup]", cap_on_tuple},
    {"ToValDefault[Tup, String]", NULL},
    {"ToValInArray[Tup]", cap_on_tuple},
    {"Drop[ToVal[Tup], String]", cap_on_tuple},
    {"Array[ToVal[Tup]]", cap_on_tuple},
    {"(ToVal[Tup] | None)", cap_on_tuple},
    {"LamParam[Tup]", cap_on_tuple},
    {"LamResult[Tup]", cap_on_tuple},
    {"LamParamDefault[String]", NULL},
    {"LamParamDefault[Tup]", cap_on_tuple}
  };

  CHECK_USES("primitive P\n  fun f(a: ", uses, ") => None");
}


TEST_F(WrittenTypeTest, CapabilityOnABareType)
{
  use_t uses[] =
  {
    {"Fn", NULL},
    {"Fn val", NULL},
    {"Fn box", NULL},

    {"Fn iso", cap_on_bare},
    {"Id[Fn] ref", cap_on_bare},
    {"ToRef[Fn]", cap_on_bare},
    {"Id[ToRef[Fn]] val", cap_on_bare},
    {"Drop[ToRef[Fn], String]", cap_on_bare},
    {"ToRef[Opt[(Fn, U8)]]", cap_on_bare},
    {"ToRef[box->Fn]", cap_on_bare},
    {"FnInTuple iso", cap_on_bare},
    {"FnInTuple box", NULL}
  };

  CHECK_USES("primitive P\n  fun f(a: ", uses, ") => None");
}


TEST_F(WrittenTypeTest, TypeOfALambdaInABody)
{
  // The names in a lambda are resolved after the aliases are folded.
  use_t uses[] =
  {
    {"ToVal[String]", NULL},
    {"ToVal[Tup]", cap_on_tuple},
    {"Lam[Id[box->String ref] val]", arrow_in_constraint},
    {"Lam[(Any val | Id[String val^])]", hat_alias_in_constraint}
  };

  CHECK_USES("primitive P\n  fun f() => {(a: ", uses, ") => None}");
}


TEST_F(WrittenTypeTest, TypeOfAFieldInAnObjectLiteral)
{
  use_t uses[] =
  {
    {"(None | ToVal[String])", NULL},
    {"(None | ToVal[Tup])", cap_on_tuple},
    {"(None | Lam[Id[box->String ref] val])", arrow_in_constraint}
  };

  CHECK_USES("primitive P\n  fun f() => object var a: ", uses,
    " = None end");
}


TEST_F(WrittenTypeTest, FoldedMemberOfAnAliasInALambda)
{
  // Folding removes the ephemeral member of the alias's union.
  use_t uses[] =
  {
    {"Lam[Folded]", hat_alias_in_constraint},
    {"Lam[Kept]", NULL}
  };

  CHECK_USES("type Folded is (Any val | String val^)\n"
    "type Kept is (Any val | String val)\n"
    "primitive P\n  fun f() => {(a: ", uses, ") => None}");
}


TEST_F(WrittenTypeTest, TypeArgumentsOfAnAliasInAnExpression)
{
  const char* before =
    "class G[X: Any #any]\n  new create() => None\n"
    "primitive Q\n  fun apply[X: Any #any](): None => None\n"
    "type Mk[Z] is G[Lam[Z]]\n"
    "type _Mk[Z] is G[Lam[Z]]\n"
    "type MkVal[Z: Any #any] is G[ToVal[Z]]\n"
    "type NoParams is Q\n"
    "type MkTuple[Z = (U8, U8)] is G[Lam[Z]]\n"
    "type MkHat[Z = String val^] is G[Lam[Z]]\n"
    "type MkArrow[Z = box->String ref] is G[Lam[Z]]\n"
    "type MkGood[Z = String val] is G[Lam[Z]]\n"
    "type MkTwo[X, Y: Any #any, Z: Any #any = ToVal[X]] is G[Y]\n"
    "type MkDefault[X: Any #any, Y: Any #any = ToVal[X]] is G[Y]\n"
    "type MkUnused[X: Any #any, Y: Any #any = ToVal[X]] is G[U8]\n"
    "primitive P\n  fun f() => ";

  use_t uses[] =
  {
    {"Mk[String val].create()", NULL},
    {"Mk[box->String ref].create()", arrow_in_constraint},
    {"Mk[String val^].create()", hat_alias_in_constraint},
    {"Mk[(String, U8)].create()", tuple_in_constraint},
    {"_Mk[(String, U8)].create()", tuple_in_constraint},
    {"MkVal[(String, U8)].create()", cap_on_tuple},
    {"G[ToVal[Tup]].create()", cap_on_tuple},
    // The type arguments are for a method, not for the alias.
    {"NoParams[String]()", NULL},
    {"NoParams[box->String ref]()", NULL},
    // The defaults of an alias without type arguments.
    {"MkTuple.create()", tuple_in_constraint},
    {"MkTuple~create()", tuple_in_constraint},
    {"MkHat.create()", hat_alias_in_constraint},
    {"MkArrow.create()", arrow_in_constraint},
    {"MkGood.create()", NULL},
    // A default that the program left out after a type argument.
    {"MkDefault[Tup].create()", cap_on_tuple},
    {"MkUnused[Tup].create()", cap_on_tuple},
    {"MkDefault[String].create()", NULL},
    // A wrong number of type arguments is the only error.
    {"MkVal[Tup, Tup].create()", "too many type arguments"},
    {"MkTwo[Tup].create()", "not enough type arguments"}
  };

  CHECK_USES(before, uses, "; None");
}


TEST_F(WrittenTypeTest, TypeArgumentsOfAnAliasFromAnotherPackage)
{
  const char* pk = "class G[X: Any #any]\n  new create() => None\n"
    "type Lam[Z] is {[A: Z](A): None}\n"
    "type Mk[Z] is G[Lam[Z]]\n"
    "type _Mk[Z] is G[Lam[Z]]\n"
    "type MkTuple[Z = (U8, U8)] is G[Lam[Z]]\n";
  add_module("pk", pk);

  const char* src =
    "use pk = \"pk\"\n"
    "primitive P\n"
    "  fun f() => pk.Mk[box->String ref].create(); None\n"
    "  fun g() => pk.MkTuple.create(); None";

  const char* errors[] = {arrow_in_constraint, tuple_in_constraint, NULL};
  DO(test_expected_errors(src, "expr", errors));
  DO(check_places({{3, 19}, {4, 16}}));

  // An alias that is private to the package has only that error.
  TearDown();
  SetUp();
  add_module("pk", pk);
  const char* private_errors[] = {
    "can't access a private type from another module", NULL};
  DO(test_expected_errors("use pk = \"pk\"\n"
    "primitive P\n"
    "  fun f() => pk._Mk[(U8, U8)].create(); None", "expr", private_errors));
}


TEST_F(WrittenTypeTest, DefaultOfAClassIsNotWrittenAtItsUse)
{
  use_t uses[] =
  {
    {"DefVal[(String ref, U8)]", NULL},
    {"DefArr[(String ref, U8)]", NULL},
    {"DefLam[String val^]", NULL},
    {"DefLam[(String, U8)]", NULL},
    // Here the program wrote the type itself.
    {"DefVal[(String ref, U8), ToVal[(String ref, U8)]]", cap_on_tuple}
  };

  use_t in_expr[] =
  {
    {"DefVal[(String ref, U8)].create()", NULL},
    {"DefVal[(String ref, U8), ToVal[(String ref, U8)]].create()", cap_on_tuple}
  };

  CHECK_USES("class DefVal[X: Any #any, Y: Any #any = ToVal[X]]\n"
    "  new create() => None\n"
    "primitive P\n  fun f() => ", in_expr, "; None");

  CHECK_USES("class DefVal[X: Any #any, Y: Any #any = ToVal[X]]\n"
    "class DefArr[X: Any #any, Y: Any #any = Array[Id[X] val]]\n"
    "class DefLam[X: Any #any, Y: Any #any = Lam[X] val]\n"
    "primitive P\n  fun f(a: ", uses, ") => None");
}


TEST_F(WrittenTypeTest, DefaultThatIsWrongInItself)
{
  // A use of the class or the method doesn't check the default, so the error is
  // only at the default.
  struct
  {
    const char* decl;
    const char* error;
    size_t pos;
  } cases[] =
  {
    {"class C[X: Any #any, Y: Any #any = ToVal[Tup]]", cap_on_tuple, 36},
    {"class C[X: Any #any, Y: Any #any = Lam[String val^]]",
      hat_alias_in_constraint, 36},
    {"class C[X: Any #any]\n  fun f[Y: Any #any = ToVal[Tup]]() => None",
      cap_on_tuple, 23}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.decl);
    TearDown();
    SetUp();
    std::string start = std::string(aliases) + c.decl;
    const char* errors[] = {c.error, NULL};
    DO(test_expected_errors((start +
      "\nprimitive P\n  fun f(a: C[U8], b: C[Tup]) => None").c_str(),
      "flatten", errors));
    size_t line = 1 + std::count(start.begin(), start.end(), '\n');
    DO(check_places({{line, c.pos}}));
  }
}


TEST_F(WrittenTypeTest, TypeThatTheCompilerCopiesIsNotWrittenThere)
{
  // Each body makes an anonymous class with the type of `v` or of a method, in
  // which a tuple has replaced the type parameter under a capability.
  use_t uses[] =
  {
    {"let l = {()(v) => None }", NULL},
    {"let l = {() => v; None }", NULL},
    {"let o = object fun g(): Any tag => v end; None", NULL},
    {"let p = G[(String ref, U8)]~f()", NULL},
    {"let p = G[(String ref, U8)]~d[(String ref, U8)]()", NULL},
    {"G[(String ref, U8)].each({(x) => None })", NULL}
  };

  CHECK_USES("class G[X: Any #any]\n"
    "  new create() => None\n"
    "  fun m(): (Array[Id[X] val] | None) => None\n"
    "  fun f(x: ToVal[X]): None => None\n"
    "  fun d[Y: Any #any, Z: Any #any = Id[Y] val](x: X): None => None\n"
    "  fun each(g: {(ToVal[X]): None}): None => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let v = G[(String ref, U8)].m()\n"
    "    ", uses, "");
}


TEST_F(WrittenTypeTest, ResultDoesNotDependOnTheOrderOfTheUses)
{
  // A class default that a tuple reaches is fine, and the same alias written
  // with a tuple isn't.
  const char* decls =
    "type ToVal[X] is X val\n"
    "class G[X: Any #any, Y: Any #any = ToVal[X]]\n";
  const char* good = "class C1\n  fun f(a: G[(String ref, U8)]) => None\n";
  const char* bad = "class C2\n  fun f(a: ToVal[(String ref, U8)]) => None\n";
  const char* errors[] = {cap_on_tuple, NULL};

  DO(test_expected_errors((std::string(decls) + good + bad).c_str(), "expr",
    errors));
  TearDown();
  SetUp();
  DO(test_expected_errors((std::string(decls) + bad + good).c_str(), "expr",
    errors));
}


TEST_F(WrittenTypeTest, DefaultAndWrittenArgumentWithTheSameFacts)
{
  const char* decl = "type D[X, Y = Id[X] val] is (Array[X] | Y)\n"
    "type Id[X] is X\n";
  const char* bad = "class C1\n  fun f(a: D[(String ref, U8)]) => None\n";
  const char* good =
    "class C2\n  fun f(a: D[(String ref, U8), (U8, U8)]) => None\n";
  const char* errors[] = {cap_on_tuple, NULL};

  DO(test_expected_errors((std::string(decl) + bad + good).c_str(), "expr",
    errors));
  TearDown();
  SetUp();
  DO(test_expected_errors((std::string(decl) + good + bad).c_str(), "expr",
    errors));
}


TEST_F(WrittenTypeTest, AliasesThatNameEachOtherKeepTheirError)
{
  // A and B lead to each other, and only B has the error. A check that starts
  // at A reaches B first, and one that starts at B comes back through A.
  const char* decls =
    "type ToVal[X] is X val\n"
    "type A[X] is (None | Array[B[X]])\n"
    "type B[X] is (None | Array[A[X]] | Array[ToVal[X]])\n";
  const char* first = "class C1\n  fun f(a: A[(U8, U8)]) => None\n";
  const char* second = "class C2\n  fun f(a: B[(U8, U8)]) => None\n";
  const char* errors[] = {cap_on_tuple, cap_on_tuple, NULL};

  DO(test_expected_errors((std::string(decls) + first + second).c_str(),
    "expr", errors));
  TearDown();
  SetUp();
  DO(test_expected_errors((std::string(decls) + second + first).c_str(),
    "expr", errors));
}


TEST_F(WrittenTypeTest, RecursiveAliasesThatAreFine)
{
  // The facts of each of these lead back to themselves, or its type arguments
  // change at each level.
  use_t uses[] =
  {
    {"J", NULL},
    {"DropSelf", NULL},
    {"Even", NULL},
    {"SelfVal", NULL},
    {"R1[String]", NULL},
    {"R2[String]", NULL},
    {"R3[String, U8]", NULL},
    {"R4[String, U8]", NULL},
    {"R5[String]", NULL}
  };

  CHECK_USES("type W[X] is Array[X]\n"
    "type J is (None | W[J])\n"
    "type Unused[X] is None\n"
    "type DropSelf is Unused[DropSelf]\n"
    "type Even is (None | W[Odd])\n"
    "type Odd is (U8 | W[Even])\n"
    "type SelfVal is (None | Array[SelfVal val])\n"
    "type R1[X] is (None | X | Array[R1[String]])\n"
    "type R2[X] is (None | X | Array[R2[Id[X]]])\n"
    "type R3[X, Y] is (None | Y | Array[R3[X, Array[X]]])\n"
    "type R4[X, Z] is (None | {[Y](Y): Array[R4[Y, Z]]})\n"
    "type R5[Z] is (None | {(Z): R5[Array[Z]]})\n"
    "primitive P\n  fun f(a: ", uses, ") => None");
}


TEST_F(WrittenTypeTest, EqualTuplesInAUnionOrIntersection)
{
  // A union isn't a tuple, even if all its members are the same tuple. The
  // capability applies to the elements of each member.
  use_t unions[] =
  {
    {"Either[(String ref, U8), (String ref, U8)] val", NULL},
    {"Either[(String ref, U8), (U8, U8)] val", NULL},
    {"Either[(String ref, U8), (String ref, U8)]", NULL},
    {"Array[Either[(U8, U8), (U8, U8)] val]", NULL},
    {"Either[(Array[box->String ref], U8), (Array[String box], U8)] val", NULL},
    {"Array[Either[(Array[box->String ref], U8), (Array[String box], U8)] val]",
      NULL},
    {"D[(String ref, U8)]", NULL}
  };

  CHECK_USES("type Either[X, Y] is (X | Y)\n"
    "class D[X: Any #any, Y: Any #any = Either[X, X] val]\n"
    "primitive P\n  fun f(a: ", unions, ") => None");

  use_t constraint[] = {unions[5]};
  CHECK_USES("type Either[X, Y] is (X | Y)\nclass C[A: ", constraint, "]");

  // A tuple can't be in an intersection, with or without a capability.
  use_t isects[] =
  {
    {"Both[(U8, U8), (U8, U8)]", "is a tuple type"},
    {"Both[(U8, U8), (U8, U8)] val", "is a tuple type"},
    {"Id[Both[(U8, U8), (U8, U8)]] val", "is a tuple type"}
  };

  CHECK_USES("type Both[X, Y] is (X & Y)\nprimitive P\n  fun f(a: ", isects,
    ") => None");
}


TEST_F(WrittenTypeTest, EqualTuplesInAUnionWithATypeParameter)
{
  struct
  {
    const char* constraint;
    const char* type;
  } cases[] =
  {
    {"Any #read", "Either[(box->A, U8), (A box, U8)] val"},
    {"Any #read", "Either[(box->A, U8), (A, U8)] val"},
    {"Any #read", "Either[(A!, U8), (A, U8)] val"},
    {"Any val", "Either[(this->A, U8), (A, U8)] val"},
    {"Any val", "Either[(A^, U8), (A, U8)] val"},
    {"Any val", "Either[(A val, U8), (A, U8)] val"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.type);
    TearDown();
    SetUp();
    std::string src = std::string("type Either[X, Y] is (X | Y)\n") +
      "class C[A: " + c.constraint + "]\n"
      "  fun f(a: " + c.type + "): (A val, U8) => a\n"
      "  fun g(a: (A val, U8)): " + c.type + " => a";
    DO(test_compile(src.c_str(), "expr"));
  }
}


TEST_F(WrittenTypeTest, ErrorNamesTheTypeParameterOfItsOwnUse)
{
  const char* src =
    "type LamRead[Z] is {[A: Z #read](A): None}\n"
    "class C[T: Any #any]\n"
    "  fun f(a: LamRead[T]) => None\n"
    "class D[S: Any #any]\n"
    "  fun f(a: LamRead[S]) => None\n";

  const char* errors[] = {
    "can't apply a capability set to type parameter 'T'",
    "can't apply a capability set to type parameter 'S'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errors));
}


TEST_F(WrittenTypeTest, AliasesThatRepeatInBoundedTime)
{
  // Each alias names the one below it twice, so expanding them would take
  // 2^40 steps.
  std::string decls = "type T0[X] is X val\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string below = "T" + std::to_string(i - 1);
    decls += "type T" + std::to_string(i) + "[X] is (" + below +
      "[X] | Array[" + below + "[X]])\n";
  }

  std::string good = decls + "primitive P\n  fun f(a: T40[String]) => None";
  std::string bad = decls + "primitive P\n  fun f(a: T40[(U8, U8)]) => None";
  const char* errors[] = {cap_on_tuple, NULL};

  DO(test_compile(good.c_str(), "flatten"));
  TearDown();
  SetUp();
  DO(test_expected_errors(bad.c_str(), "flatten", errors));
}


TEST_F(WrittenTypeTest, LeftSideOfAViewpoint)
{
  use_t uses[] =
  {
    {"Drop[ToVal[String], A]->String ref", NULL},
    {"Drop[ToVal[Tup], A]->String ref", cap_on_tuple},
    {"Drop[Lam[Tup], A]->String ref", tuple_in_constraint}
  };

  CHECK_USES("class Origin\nclass C[A: Origin #read]\n  fun f(a: ", uses,
    ") => None");
}


TEST_F(WrittenTypeTest, HatAfterABangInADefault)
{
  // A `!` takes away a `^` that comes before it, but not one that comes after
  // it.
  use_t uses[] =
  {
    {"Mixed[String iso]", hat_alias_in_constraint},
    {"Swapped[String iso]", NULL}
  };

  CHECK_USES("type Mixed[X: Any #any*, Y: Any #any* = X!, Z: Any #any* = Y^] "
    "is Z\n"
    "type Swapped[X: Any #any*, Y: Any #any* = X^, Z: Any #any* = Y!] is Z\n"
    "primitive P\n  fun f[A: ", uses, "]() => None");
}


TEST_F(WrittenTypeTest, ConstraintOfAnAlias)
{
  // Where the alias is declared, its type parameters are open in a constraint,
  // so a capability set can't apply to one.
  const char* errors_set[] = {
    "can't apply a capability set to an alias to a type parameter", NULL};
  DO(test_expected_errors(
    "type Id[X] is X\n"
    "type C[X: Any #any, Y: Id[X] #read] is Y", "expr", errors_set));

  // At a use, the rules don't apply to it again.
  use_t uses[] =
  {
    {"Dep[String, None]", NULL},
    {"Dep[Tup, None]", NULL},
    {"DepLam[String val^, None]", NULL},
    {"DepLam[(String, U8), None]", NULL},
    {"DepRef[String, None]", NULL},
    // This breaks the constraint of X itself: no bare type is a subtype of Any.
    {"DepRef[Fn, None]", "type argument is outside its constraint"}
  };

  CHECK_USES("type Dep[X, Y: (ToVal[X] | None)] is Array[X]\n"
    "type DepLam[X, Y: (Lam[X] | None)] is Array[X]\n"
    "type DepRef[X: Any #any, Y: (ToRef[X] | None)] is Array[X]\n"
    "primitive P\n  fun f(a: ", uses, ") => None");
}


TEST_F(WrittenTypeTest, Condition)
{
  // The narrowing reports a condition that is a tuple or a viewpoint itself.
  use_t uses[] =
  {
    {"Lam[String val]", NULL},
    {"Lam[Tup]", tuple_in_constraint},
    {"(None | Array[ToVal[Tup]])", cap_on_tuple},
    {"LamRead[box->String ref]", arrow_in_constraint},
    {"Array[LamRead[box->String ref]]", arrow_in_constraint},
    {"LamRead[box->B]", arrow_in_constraint},
    {"Id[box->String ref] #read", arrow_in_constraint}
  };

  CHECK_USES("primitive P\n  fun f[A: Any #any, B: Any #any]() =>\n"
    "    iftype A <: ", uses, " then None end");
  CHECK_USES("class C[A: Any #any, B: Any #any]\n  fun f() => None\n"
    "  fun f() iftype A <: ", uses, " => None");
}


TEST_F(WrittenTypeTest, ConditionOnATuple)
{
  use_t uses[] =
  {
    {"(String val, U8)", NULL},
    {"(String val, Lam[Tup])", tuple_in_constraint},
    {"(String val, LamRead[box->String ref])", arrow_in_constraint},
    {"ToVal[Tup]", cap_on_tuple}
  };

  CHECK_USES("primitive P\n  fun f[A: Any #any, B: Any #any]() =>\n"
    "    iftype (A, B) <: ", uses, " then None end");
}


TEST_F(WrittenTypeTest, PlaceAndNoteOfAnErrorInAnAlias)
{
  struct
  {
    const char* alias;
    const char* use;
    const char* error;
    size_t note_line;
    size_t note_pos;
    const char* note;
  } cases[] =
  {
    {"type T[Z] is {[A: Z](A): None}", "T[(U8, U8)]", tuple_in_constraint,
      1, 19, "the constraint is here"},
    {"type T[Z] is {[A: Z](A): None}", "T[String val^]",
      hat_alias_in_constraint, 1, 19, "the constraint is here"},
    {"type T[Z] is {[A: Z](A): None}", "T[box->String ref]",
      arrow_in_constraint, 1, 19, "the constraint is here"},
    {"type T[Z] is Z val", "T[(U8, U8)]", cap_on_tuple, 3, 12,
      "put capabilities on its elements"},
    {"type T[Z] is Z val", "T[(U8, U8)]", cap_on_tuple, 1, 14,
      "the capability is applied here"},
    {"type T[Z] is Z ref", "T[@{()}]", cap_on_bare, 1, 14,
      "the capability is applied here"},
    {"type T[Z] is {[A: Z #read](A): None}", "T[box->String ref]",
      arrow_in_constraint, 1, 19, "the constraint is here"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.use);
    TearDown();
    SetUp();
    std::string src = std::string(c.alias) + "\nprimitive P\n  fun f(a: " +
      c.use + ") => None";
    const char* errors[] = {c.error, NULL};
    DO(test_expected_errors(src.c_str(), "flatten", errors));
    DO(check_places({{3, 12}}));
    DO(check_note(c.note_line, c.note_pos, c.note));
  }
}


TEST_F(WrittenTypeTest, PlaceOfACapabilityThatIsWrittenHere)
{
  const char* set[] = {"can't apply a capability set to type parameter 'B'",
    NULL};
  DO(test_expected_errors("primitive P\n"
    "  fun f[B: Any val, A: B #read]() => None", "flatten", set));
  DO(check_places({{2, 26}}));

  TearDown();
  SetUp();
  const char* tuple[] = {cap_on_tuple, NULL};
  DO(test_expected_errors("type Tup is (U8, U8)\nprimitive P\n"
    "  fun f(a: Tup val) => None", "flatten", tuple));
  DO(check_places({{3, 16}}));
  DO(check_note(3, 12, "put capabilities on its elements"));

  // The error for a bare type is at the type.
  TearDown();
  SetUp();
  const char* bare[] = {cap_on_bare, NULL};
  DO(test_expected_errors("type Fn is @{(U8): U8}\nprimitive P\n"
    "  fun f(a: Fn iso) => None", "flatten", bare));
  DO(check_places({{3, 12}}));
}


TEST_F(WrittenTypeTest, EachUseHasItsOwnPlace)
{
  // The second use gets the error that the first one found.
  const char* src =
    "type ToVal[X] is X val\n"
    "primitive P\n"
    "  fun f(a: Array[ToVal[(U8, U8)]]) => None\n"
    "  fun gg(b: ToVal[(U8, U8)]) => None";

  const char* errors[] = {cap_on_tuple, cap_on_tuple, NULL};
  DO(test_expected_errors(src, "flatten", errors));
  DO(check_places({{3, 18}, {4, 13}}));
}


TEST_F(WrittenTypeTest, ErrorInADefinitionIsReportedOnce)
{
  // Each of these is wrong whatever uses it, and Middle only names Bad.
  const char* decls =
    "type Tup is (U8, U8)\n"
    "type ToVal[X] is X val\n"
    "type Bad[X] is (Array[ToVal[Tup]] | X)\n"
    "type BadLam[X] is {[A: Tup](A, X): None}\n"
    "type BadDefault[X, Y = ToVal[Tup]] is (X | Array[Y])\n"
    "type Middle is (None | Bad[U8])\n";
  const char* uses =
    "class C[T: Any #any]\n"
    "  fun a(a: Bad[U8], b: Bad[Tup], c: Bad[T], d: Bad[String val^],\n"
    "    e: Bad[box->String ref], f: Middle) => None\n"
    "  fun b(a: BadLam[U8], b: BadLam[Tup], c: BadLam[T]) => None\n"
    "  fun c(a: BadDefault[U8], b: BadDefault[Tup]) => None\n";

  // The interface of a lambda type is at the end of the file, so its own check
  // comes after the ones of the aliases.
  const char* errors[] = {cap_on_tuple, cap_on_tuple, tuple_in_constraint,
    NULL};
  DO(test_expected_errors((std::string(decls) + uses).c_str(), "flatten",
    errors));
  DO(check_places({{3, 23}, {5, 24}, {4, 24}}));

  TearDown();
  SetUp();
  const char* errors_at_use[] = {cap_on_tuple, tuple_in_constraint,
    cap_on_tuple, NULL};
  DO(test_expected_errors((std::string(uses) + decls).c_str(), "flatten",
    errors_at_use));
  DO(check_places({{8, 23}, {9, 24}, {10, 24}}));
}


TEST_F(WrittenTypeTest, ErrorInARecursiveDefinitionIsNotLost)
{
  // In each program, the member that leads back to the alias comes before the
  // wrong one.
  struct
  {
    const char* decls;
    const char* error;
    size_t pos;
  } cases[] =
  {
    {"type J is (None | String | Array[J] | Tup val)\n", cap_on_tuple, 43},
    {"type J is Array[(J | Tup val)]\n", cap_on_tuple, 26},
    {"type J is (Array[J] | Array[ToVal[Tup]])\n", cap_on_tuple, 29},
    {"type J is (Array[J] | {[A: Tup](A)})\n", tuple_in_constraint, 28},
    {"type J is (Array[K] | Tup val)\ntype K is (Array[J] | None)\n",
      cap_on_tuple, 27},
    {"type J is (Array[K] | Tup val)\ntype K is (None | J)\n",
      cap_on_tuple, 27}
  };

  const char* use = "class C\n  let j: (None | J) = None\n";
  const char* other = "type Tup is (String, U8)\ntype ToVal[X] is X val\n";

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.decls);
    const char* errors[] = {c.error, NULL};

    TearDown();
    SetUp();
    DO(test_expected_errors((std::string(other) + use + c.decls).c_str(),
      "flatten", errors));
    DO(check_places({{5, c.pos}}));

    TearDown();
    SetUp();
    DO(test_expected_errors((std::string(other) + c.decls + use).c_str(),
      "flatten", errors));
    DO(check_places({{3, c.pos}}));
  }
}


TEST_F(WrittenTypeTest, ErrorAfterAnotherOneOnTheWay)
{
  // Both `C` and `S` are wrong whatever uses them. A check of `S` returns its
  // own error, also if an earlier check found the one in `C`.
  const char* c = "type C[T] is Array[(T, Tup val)]\n";
  const char* s = "type S[T] is (C[T] | Array[Tup ref])\n";
  const char* rest =
    "type Tup is (U8, U8)\n"
    "type Z is C[U8]\n"
    "class X\n"
    "  let a: (None | S[Tup]) = None\n"
    "  let b: (None | S[Tup]) = None\n";
  const char* errors[] = {cap_on_tuple, cap_on_tuple, NULL};

  DO(test_expected_errors((std::string(c) + s + rest).c_str(), "flatten",
    errors));
  DO(check_places({{1, 28}, {2, 32}}));

  TearDown();
  SetUp();
  DO(test_expected_errors((std::string(s) + rest + c).c_str(), "flatten",
    errors));
  DO(check_places({{1, 32}, {7, 28}}));
}


TEST_F(WrittenTypeTest, ErrorOfADefinitionAndErrorOfItsUse)
{
  // ToVal[X] is wrong only for some uses of Two, and ToVal[Tup] always is.
  // Both lead to the same capability.
  const char* two = "type Two[X] is (Array[ToVal[X]] | Array[ToVal[Tup]])\n";
  const char* use = "primitive P\n  fun f(a: Two[(U8, U8)]) => None\n";
  const char* rest = "type ToVal[X] is X val\ntype Tup is (U8, U8)\n";
  const char* errors[] = {cap_on_tuple, cap_on_tuple, NULL};

  DO(test_expected_errors((std::string(rest) + two + use).c_str(), "flatten",
    errors));
  DO(check_places({{3, 41}, {5, 12}}));

  TearDown();
  SetUp();
  DO(test_expected_errors((std::string(rest) + use + two).c_str(), "flatten",
    errors));
  DO(check_places({{4, 12}, {5, 41}}));
}


TEST_F(WrittenTypeTest, DifferentErrorsOfADefinitionAndItsUse)
{
  // The constraint in L always has a viewpoint. A tuple is there only for the
  // use in P.
  const char* errors[] = {tuple_in_constraint, arrow_in_constraint, NULL};
  DO(test_expected_errors(
    "type V is box->String ref\n"
    "type L[X] is {[A: (V | X)](A, X): None}\n"
    "primitive P\n  fun f(a: L[(U8, U8)]) => None", "flatten", errors));
  DO(check_places({{4, 12}, {2, 22}}));
}


TEST_F(WrittenTypeTest, PlaceOfAnEphemeralMemberOfANestedUnion)
{
  const char* errors[] = {hat_alias_in_constraint, NULL};
  DO(test_expected_errors("type Id[X] is X\n"
    "primitive P\n"
    "  fun f[A: (None | Id[String val^] | U8)]() => None", "flatten", errors));
  DO(check_places({{3, 20}}));
}


TEST_F(WrittenTypeTest, FirstOfTwoErrorsDoesNotDependOnOtherChecks)
{
  // In each type, the first alias has an error and so has the second one. The
  // class Before makes one of the two known.
  const char* decls =
    "type P is (U8, U8)\n"
    "type E1[X] is (Array[Id[X] val] | None)\n"
    "type E2[X] is {[A: X](A)}\n"
    "type Id[X] is X\n";
  struct
  {
    const char* type;
    const char* error;
    size_t pos;
  } cases[] =
  {
    {"(E1[P] | E2[P])", cap_on_tuple, 13},
    {"(E2[P] | E1[P])", tuple_in_constraint, 13},
    {"Array[(E2[P], E1[P])]", tuple_in_constraint, 19}
  };

  for(const auto& c : cases)
  {
    for(const char* before : {"U8", "E1[P]", "E2[P]", "(Id[P] | E1[P])"})
    {
      SCOPED_TRACE(std::string(c.type) + " after " + before);
      TearDown();
      SetUp();
      std::string src = std::string(decls) + "class Before\n  fun f(x: " +
        before + ") => None\nclass C\n  fun f(x: " + c.type + ") => None\n";
      bool good = strcmp(before, "U8") == 0;
      const char* before_error = (strcmp(before, "E2[P]") == 0) ?
        tuple_in_constraint : cap_on_tuple;
      const char* errors[] = {good ? c.error : before_error,
        good ? NULL : c.error, NULL};
      DO(test_expected_errors(src.c_str(), "flatten", errors));

      errormsg_t* e = errors_get_first(opt.check.errors);
      e = good ? e : e->next;
      EXPECT_EQ((size_t)8, e->line);
      EXPECT_EQ(c.pos, e->pos);
    }
  }
}


TEST_F(WrittenTypeTest, ErrorBesideAViewpointInACondition)
{
  // The viewpoint is an error in a condition, with or without a capability set
  // on it. It has one message, and doesn't hide another error if there is one.
  const char* decls = "type Id[X] is X\ntype Same[X] is (X | X)\n"
    "type Lam[Z] is {[A: Z](A): None}\n"
    "class B\n  fun f[Z: Any #any, W: Any #any]() =>\n    iftype ";
  struct
  {
    const char* condition;
    const char* first;
    const char* second;
  } cases[] =
  {
    {"Z <: (Id[box->String ref] & Lam[(U8, U8)])", arrow_in_constraint,
      tuple_in_constraint},
    {"Z <: (Id[box->String ref] #read & Lam[(U8, U8)])", arrow_in_constraint,
      tuple_in_constraint},
    {"(Z, W) <: Same[(box->String ref, U8)] #read", arrow_in_constraint, NULL}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.condition);
    TearDown();
    SetUp();
    const char* errors[] = {c.first, c.second, NULL};
    DO(test_expected_errors((std::string(decls) + c.condition +
      " then None end").c_str(), "flatten", errors));
  }
}


TEST_F(WrittenTypeTest, ErrorInADefinitionThatAConditionNames)
{
  // The condition is wrong because of V. The error in W is another one.
  const char* w = "type W[T] is {[B: V #read](B, T)}\n";
  const char* rest =
    "type V is box->String ref\n"
    "class X[A]\n"
    "  fun f() => iftype A <: (V & W[U8]) then None end\n";
  const char* errors[] = {arrow_in_constraint, arrow_in_constraint, NULL};

  DO(test_expected_errors((std::string(rest) + w).c_str(), "flatten", errors));
  DO(check_places({{3, 29}, {4, 19}}));

  TearDown();
  SetUp();
  DO(test_expected_errors((std::string(w) + rest).c_str(), "flatten", errors));
  DO(check_places({{4, 29}, {1, 19}}));
}


TEST_F(WrittenTypeTest, ConstraintHasTheSameErrorWithAndWithoutAUse)
{
  const char* decls =
    "type Id[X] is X\n"
    "type L[Z] is {[A: Id[box->String ref] #read](A, Z): None}\n";
  const char* errors[] = {arrow_in_constraint, NULL};
  DO(test_expected_errors(decls, "flatten", errors));
  DO(check_places({{2, 19}}));

  TearDown();
  SetUp();
  DO(test_expected_errors((std::string("class C\n  fun f(x: L[U8]) => None\n")
    + decls).c_str(), "flatten", errors));
  DO(check_places({{4, 19}}));
}


TEST_F(WrittenTypeTest, ParameterOfALambdaWithSeveralCandidateTypes)
{
  // To choose the type of the lambda, the compiler checks the types of its
  // parameters first and throws the errors of that check away.
  struct
  {
    const char* lambda;
    const char* error;
  } cases[] =
  {
    {"{(x: Tup val) => None}", cap_on_tuple},
    {"{(x: Array[Tup val]) => None}", cap_on_tuple},
    {"{(x: (U8 | Tup val)) => None}", cap_on_tuple},
    {"{(x: ToVal[(U8, U8)]) => None}", cap_on_tuple},
    {"{(x: Fn ref) => None}", cap_on_bare},
    {"{(x: Lam[Tup]) => None}", tuple_in_constraint}
  };

  const char* uses[][2] =
  {
    {"  fun f() => g(", ")"},
    {"  fun f() => let x: ({(Tup)} | {(U8)}) = ", "; None"},
    {"  fun f(x: ({(Tup)} | {(U8)}) = ", ") => None"}
  };

  for(const auto& use : uses)
  {
    for(const auto& c : cases)
    {
      TearDown();
      SetUp();
      std::string src = std::string(aliases) +
        "primitive P\n  fun g(x: ({(Tup)} | {(U8)})) => None\n" + use[0] +
        c.lambda + use[1];
      SCOPED_TRACE(src.substr(src.find("primitive P")));
      const char* errors[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errors));
    }
  }
}


TEST_F(WrittenTypeTest, ErrorsInAliasesThatNameEachOther)
{
  // Both are wrong, and each one leads to the other first.
  const char* src =
    "class C\n  let j: (None | J) = None\n"
    "type Tup is (String, U8)\n"
    "type J is (Array[K] | Tup val)\n"
    "type K is (Array[J] | {[A: Tup](A)})\n";
  const char* errors[] = {cap_on_tuple, tuple_in_constraint, NULL};
  DO(test_expected_errors(src, "flatten", errors));
}


TEST_F(WrittenTypeTest, ErrorInADefinitionInAnotherPackage)
{
  add_module("pk", "type Tup is (String, U8)\n"
    "type J is (None | Array[J] | Tup val)\n");

  const char* errors[] = {cap_on_tuple, NULL};
  DO(test_expected_errors("use pk = \"pk\"\n"
    "class C\n  let j: (None | pk.J) = None\n", "flatten", errors));
  DO(check_places({{2, 34}}));
}


TEST_F(WrittenTypeTest, FactsAreCompleteForEachMember)
{
  // The first member of each union is an alias that nothing has used yet, and
  // the second one has been used before.
  struct
  {
    const char* decl;
    const char* member;
    const char* error;
  } cases[] =
  {
    {"type New is String iso^", "New", hat_alias_in_constraint},
    {"type New[X] is X", "New[String val^]", hat_alias_in_constraint},
    {"type New is (U8, U8)", "New", tuple_in_constraint},
    {"type New is box->String ref", "New", arrow_in_constraint}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.member);
    std::string decls = std::string("type Id[X] is X\n") +
      "class Before\n  let x: Id[String] = \"\"\n" + c.decl + "\n";
    std::string type = std::string("(") + c.member + " | Id[String])";
    const char* errors[] = {c.error, NULL};

    TearDown();
    SetUp();
    DO(test_expected_errors((decls + "class D[A: " + type + "]").c_str(),
      "flatten", errors));

    TearDown();
    SetUp();
    DO(test_expected_errors(
      (decls + "type L is {[A: " + type + "](A): None}").c_str(), "flatten",
      errors));
  }

  // The same for a condition.
  TearDown();
  SetUp();
  const char* arrow[] = {arrow_in_constraint, NULL};
  DO(test_expected_errors(
    "type Id[X] is X\n"
    "class Before\n  let x: Id[String] = \"\"\n"
    "class C[A: Any #any, B: Any #any]\n"
    "  fun f() => iftype A <: (New | Id[String]) then None end\n"
    "type New is box->String ref", "flatten", arrow));
}


TEST_F(WrittenTypeTest, ErrorNamesTheTypeParameterThatTheSetReaches)
{
  struct
  {
    const char* type;
    const char* error;
  } cases[] =
  {
    {"LamRead[S]", "can't apply a capability set to type parameter 'S'"},
    {"LamRead[(Array[T] | S)]",
      "can't apply a capability set to type parameter 'S'"},
    {"LamRead[({(T): None} | S)]",
      "can't apply a capability set to type parameter 'S'"},
    {"Second[Array[T], S]",
      "can't apply a capability set to type parameter 'S'"},
    {"IdOfSecond[T, S]",
      "can't apply a capability set to an alias to a type parameter"},
    {"LamRead[Drop[T, S]]",
      "can't apply a capability set to an alias to a type parameter"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.type);
    TearDown();
    SetUp();
    std::string src = std::string(aliases) +
      "type Second[X, Y] is {[A: Y #read](A, X): None}\n"
      "type IdOfSecond[X, Y] is {[A: Id[Y] #read, B: Id[X] #read](A, B)}\n"
      "class C[T: Any #any, S: Any #read]\n  fun f(a: " + c.type +
      ") => None";
    size_t line = 1 + std::count(src.begin(), src.end(), '\n');
    const char* errors[] = {c.error, NULL};
    DO(test_expected_errors(src.c_str(), "flatten", errors));

    errormsg_t* note = errors_get_first(opt.check.errors)->frame;
    std::string text;

    for(; note != NULL; note = note->frame)
      text += note->msg;

    // The capability set is in the alias, so the advice on how to write it
    // doesn't apply at this use, and the note leaves it out.
    EXPECT_NE(std::string::npos,
      text.find("the capability set would apply to type parameter 'S'"))
      << text;
    EXPECT_EQ(std::string::npos, text.find("write 'S'")) << text;
    EXPECT_EQ(line, errors_get_first(opt.check.errors)->frame->line);
  }
}


TEST_F(WrittenTypeTest, NoteIsAtTheReferenceThatTheSetReaches)
{
  // T is in the type twice, and the capability set reaches the second one.
  struct
  {
    const char* type;
    const char* error;
    size_t pos;
  } cases[] =
  {
    {"Second[Array[T], T]",
      "can't apply a capability set to type parameter 'T'", 29},
    {"Second[Array[Id[T]], T]",
      "can't apply a capability set to type parameter 'T'", 33},
    {"Second[Array[T], Opt[(U8 | T)]]",
      "can't apply a capability set to an alias to a type parameter", 39}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.type);
    TearDown();
    SetUp();
    std::string src = std::string(aliases) +
      "type Second[X, Y] is {[A: Y #read](A, X): None}\n"
      "class C[T: Any #any]\n  fun f(a: " + c.type + ") => None";
    size_t line = 1 + std::count(src.begin(), src.end(), '\n');
    const char* errors[] = {c.error, NULL};
    DO(test_expected_errors(src.c_str(), "flatten", errors));
    DO(check_note(line, c.pos, "type parameter 'T'"));
    DO(check_note(line - 2, 27, "the capability is applied here"));
  }
}


TEST_F(WrittenTypeTest, CopiedConstraintIsReportedOnce)
{
  // The interface of the lambda type gets a copy of each constraint.
  const char* tuple[] = {tuple_in_constraint, NULL};
  DO(test_expected_errors("type Id[X] is X\n"
    "class C[A: Id[(U8, U8)]]\n  fun f(a: {(A): None}) => None", "flatten",
    tuple));

  TearDown();
  SetUp();
  const char* set[] = {"can't apply a capability set to type parameter 'A'",
    NULL};
  DO(test_expected_errors(
    "class C[A: Any val, B: A #read]\n  fun f(a: {(B): None}) => None",
    "flatten", set));
}


TEST_F(WrittenTypeTest, DefaultOfAClassInAnAlias)
{
  use_t uses[] =
  {
    {"InAlias[(String ref, U8)]", NULL},
    {"InAlias[String]", NULL}
  };

  CHECK_USES("class DefVal[X: Any #any, Y: Any #any = ToVal[X]]\n"
    "type InAlias[Z: Any #any] is DefVal[Z]\n"
    "primitive P\n  fun f(a: ", uses, ") => None");
}


TEST_F(WrittenTypeTest, LimitIsForOneType)
{
  // Each use needs 2^13 kinds of uses of `Last`, and there are three. That is
  // over the limit together, but not for one type.
  const int count = 13;
  std::string params;

  for(int i = 0; i < count; i++)
    params += "X" + std::to_string(i) + ", ";

  std::string src = "class Wrap[X]\ntype Last[" + params +
    "Y] is Wrap[Wrap[X0]]\n";

  for(int i = count - 1; i >= 0; i--)
  {
    std::string plain, tuple;

    for(int j = 0; j < count; j++)
    {
      std::string x = "X" + std::to_string(j);
      plain += x + ", ";
      tuple += ((i == j) ? "(U8, U8)" : x) + ", ";
    }

    std::string next = (i == count - 1) ? "Last" : "C" + std::to_string(i + 1);
    src += "type C" + std::to_string(i) + "[" + params + "Y] is (" + next +
      "[" + plain + "Y] | Wrap[" + next + "[" + tuple + "Y]])\n";
  }

  src += "primitive P\n";
  const char* last[] = {"U8", "(U8, U8)", "String val^"};

  for(int use = 0; use < 3; use++)
  {
    src += "  fun f" + std::to_string(use) + "(a: C0[";

    for(int i = 0; i < count; i++)
      src += "U8, ";

    src += std::string(last[use]) + "]) => None\n";
  }

  DO(test_compile(src.c_str(), "flatten"));
}


TEST_F(WrittenTypeTest, LimitInACheckWhoseErrorsAreThrownAway)
{
  // The compiler checks the parameter of the lambda first to choose the type of
  // the lambda, and throws the errors of that check away. Big uses itself
  // twice. Each use removes X0 and puts U8 or T before the last argument, so
  // the uses reach 2^15 different argument lists.
  const int count = 15;
  std::string params, args, rest;

  for(int i = 0; i < count; i++)
  {
    params += "X" + std::to_string(i) + ", ";
    args += "U8, ";

    if(i > 0)
      rest += "X" + std::to_string(i) + ", ";
  }

  std::string src =
    "type Drop[X] is None\n"
    "type Big[" + params + "T] is (None | Array[Drop[Big[" + rest + "U8, T]]]"
    " | Array[Drop[Big[" + rest + "T, T]]])\n"
    "class C\n"
    "  fun f() =>\n"
    "    let h: ({((None | Array[None]))} ref | {(String)} ref) =\n"
    "      {(x: Big[" + args + "(U8, U8)]) => None}\n";

  const char* errors[] = {"type alias expansion is too complex to check", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errors));
}


TEST_F(WrittenTypeTest, NoLimitErrorAfterAConstraintOverTheLimit)
{
  // The compiler looks at the constraint again after the error. It comes first,
  // because the checks of the aliases would leave fewer new entries for it.
  const int count = 15;
  std::string params, args;

  for(int i = 0; i < count; i++)
  {
    params += (i == 0 ? "X" : ", X") + std::to_string(i);
    args += (i == 0) ? "U8" : ", U8";
  }

  // Drop leaves out its type argument, so the expanded type stays small.
  std::string aliases = "class Wrap[X]\ntype Drop[X] is None\ntype C" +
    std::to_string(count) + "[" + params + "] is Wrap[X1]\n";

  for(int i = count - 1; i >= 0; i--)
  {
    std::string tuple;

    for(int j = 0; j < count; j++)
      tuple += (j == 0 ? "" : ", ") +
        ((i == j) ? std::string("(U8, U8)") : ("X" + std::to_string(j)));

    std::string next = "C" + std::to_string(i + 1);
    aliases += "type C" + std::to_string(i) + "[" + params + "] is (" + next +
      "[" + params + "] | Drop[" + next + "[" + tuple + "]])\n";
  }

  const char* errors[] = {"type alias expansion is too complex to check",
    NULL};
  std::string use = "C0[" + args + "]";
  DO(test_expected_errors(("class D[A: " + use + "]\n  let b: U8 = 0\n" +
    aliases).c_str(), "flatten", errors));
}


TEST_F(WrittenTypeTest, NoLimitErrorAfterAnotherError)
{
  // The error is in the first part of R. The other parts lead to more kinds of
  // uses of R than one check can look at.
  const int count = 17;
  std::string params, plain, body, args;

  for(int i = 0; i < count; i++)
  {
    std::string x = "A" + std::to_string(i);
    params += ", " + x;
    args += ", U8";
    std::string uses;

    for(int j = 0; j < count; j++)
      uses += (i == j) ? ", (U8, U8)" : (", A" + std::to_string(j));

    body += " | Array[R[B" + uses + "]]";
  }

  std::string src = "class C\n  let a: (None | R[(U8, U8)" + args +
    "]) = None\n  let b: U8 = 0\n";
  src += "type R[B" + params + "] is (Array[B val]" + body + ")\n";

  const char* errors[] = {cap_on_tuple,
    "type alias expansion is too complex to check", NULL};
  DO(test_expected_errors(src.c_str(), "flatten", errors));

  // The second error is for the definition of R, and not for the type of b.
  EXPECT_EQ((size_t)4, errors_get_first(opt.check.errors)->next->line);
}


TEST_F(WrittenTypeTest, ManyDefaultsThatUseTheOneBefore)
{
  std::string params = "X0";

  for(int i = 1; i <= 300; i++)
    params += ", X" + std::to_string(i) + " = X" + std::to_string(i - 1);

  std::string src = "type D[" + params + "] is Array[X300]\n"
    "primitive P\n  fun f(a: D[(U8, U8)]) => None";
  DO(test_compile(src.c_str(), "flatten"));
}


TEST_F(WrittenTypeTest, ErrorNamesTheTypeParameterOfAnAlias)
{
  // In U: K[S, T] #read, the set reaches only T. In Lam, the type parameter is
  // the lambda type's own.
  const char* own[] = {
    "can't apply a capability set to an alias to a type parameter", NULL};
  DO(test_expected_errors(
    "type K[X, Y] is Y\n"
    "type D[S: Any val, T: Any val, U: K[S, T] #read] is U", "flatten", own));
  errormsg_t* note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, note);
  EXPECT_NE((void*)NULL, strstr(note->msg, "type parameter 'T'")) << note->msg;

  // The same for a member of the constraint.
  TearDown();
  SetUp();
  DO(test_expected_errors(
    "type K[X, Y] is Y\n"
    "type D[S: Any val, T: Any val, U: (K[S, T] #read | None)] is U", "flatten",
    own));
  DO(check_note(2, 41, "type parameter 'T'"));

  TearDown();
  SetUp();
  DO(test_expected_errors(
    "type Id[X] is X\n"
    "class C[T: Any #any]\n"
    "  fun f(a: Lam[T], b: Lam[(U8, U8)]) => None\n"
    "type Lam[X] is {[B: Any #any, D: Id[B] #read](B, D, X): None}", "flatten",
    own));
  DO(check_places({{4, 40}}));
  note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, note);
  EXPECT_NE((void*)NULL, strstr(note->msg, "type parameter 'B'")) << note->msg;
}


TEST_F(WrittenTypeTest, CapabilitySetOnAnArgumentOfAnAliasInAnExpression)
{
  const char* errors[] = {"can't apply a capability set to type parameter 'T'",
    NULL};
  DO(test_expected_errors(
    "class G[X: Any #any]\n  new create() => None\n"
    "type Mk[Z] is G[{[A: Z #read](A): None}]\n"
    "class C[S: Any #any, T: Any #any]\n"
    "  fun f() => Mk[T].create(); None", "flatten", errors));
}


TEST_F(WrittenTypeTest, AliasInAnExpressionInOtherPlaces)
{
  use_t uses[] =
  {
    {"Mk[(U8, U8)].create()", tuple_in_constraint},
    {"MkTuple.create()", tuple_in_constraint},
    {"Mk[String val].create()", NULL}
  };

  std::string decls = "class G[X: Any #any]\n  new create() => None\n"
    "type Mk[Z] is G[Lam[Z]]\n"
    "type MkTuple[Z = (U8, U8)] is G[Lam[Z]]\n";

  CHECK_USES((decls + "primitive P\n  fun f() => {() => ").c_str(), uses,
    "; None }");
  CHECK_USES((decls + "class C\n  let x: Any tag = ").c_str(), uses, "");
  CHECK_USES((decls + "primitive P\n  fun f(x: Any tag = ").c_str(), uses,
    ") => None");
}


TEST_F(WrittenTypeTest, DefaultWithARecordedStep)
{
  // The compiler records the `!` on W, and resolves it again later.
  use_t uses[] = {{"InAlias[(String ref, U8)]", NULL}};

  CHECK_USES("class D[X: Any #any, W: Any #any = ToVal[X], Y: Any #any = W!]\n"
    "type InAlias[Z: Any #any] is D[Z]\n"
    "primitive P\n  fun f(a: ", uses, ") => None");
}


TEST_F(WrittenTypeTest, ConstraintsThroughManyAliases)
{
  // A capability or a `!` takes away a `^` that comes before it. A type
  // argument of a class or a method can have a `^` or a viewpoint, also if the
  // class or the method uses its type parameter as a constraint.
  const char* ok_src =
    "type Id[X: #any*] is X\n"
    "type Drop[X: #any*] is None\n"
    "type Wrap[X: #any*] is (X | None)\n"
    "type Ephem is String iso^\n"
    "type EphemVal is String val^\n"
    "type WrapTree is (EphemVal | None)\n"
    "type U2 is (String val | String val^)\n"
    "type ArrStr is Array[String val]\n"
    "type UArr[X: #any*] is (ArrStr | X)\n"
    "type NonRecLam[Z: #any*] is {[C: Z](): None}\n"
    "type RecDep[X: #any*, Y: X] is (None | Array[RecDep[X, Y]])\n"
    "type DepNonRecLam[A: #any*, B: NonRecLam[A]] is A val\n"
    "type DepWrapLam[A: #any*, B: (NonRecLam[A] | None)] is A val\n"
    "type ConView[A: #any*, B: Array[val->NonRecLam[A]]] is A val\n"
    "type Rep0 is (EphemVal | None)\n"
    "type Rep1 is (Rep0 | Rep0)\n"
    "type Rep2 is (Rep1 | Rep1)\n"
    "type Rep3 is (Rep2 | Rep2)\n"
    "class G[T: #any*]\n"
    "class G4[A: Any #any, B = NonRecLam[A]]\n"
    "type UseG4[X: Any #any] is G4[X]\n"
    "primitive GRec[P: #any*]\n"
    "  fun ok(f: {(): P} val): P => f()\n"
    "trait TmplTrait\n"
    "  fun box tmpl_m(x: Id[val->String ref] val): String val => x\n"
    "class TmplImpl is TmplTrait\n"
    "trait GBase[P: #any]\n"
    "  fun box g_lam(): Any => {[A: P](a: A) => None}\n"
    "class GSubArrow is GBase[Id[val->String ref] val]\n"
    "class GSubEph is GBase[EphemVal]\n"
    "class Host\n"
    "  fun f1[A: Ephem val](a: A) => None\n"
    "  fun f2[A: Ephem #read](a: A) => None\n"
    "  fun f3[A: Ephem!](a: A) => None\n"
    "  fun f4[A: EphemVal!](a: A) => None\n"
    "  fun f5[A: WrapTree val](a: A) => None\n"
    "  fun f6[A: WrapTree!](a: A) => None\n"
    "  fun f7(x: Array[Id[this->String ref] val]) => None\n"
    "  fun f8[A: Rep3!](a: A) => None\n"
    "  fun f9[A: UArr[Array[Id[this->String ref] val]]](a: A) => None\n"
    "  fun f10[A]() =>\n"
    "    iftype A <: UArr[Array[val->String ref]] then None end\n"
    "  fun box strip_view(s: Id[this->String ref] val): String val => s\n"
    "  fun g_eq(x: G[U2]): G[String val] => x\n"
    "  fun g_rec1(x: Id[this->String ref] val): String val =>\n"
    "    GRec[Id[this->String ref] val].ok({(): String val => x})\n"
    "  fun g_rec2(): String iso^ =>\n"
    "    GRec[Ephem].ok({(): String iso^ => recover String end})\n"
    "  fun g4_1(x: G4[Id[this->String ref] val]) => None\n"
    "  fun g4_2(x: G4[EphemVal]) => None\n"
    "  fun g4_3(x: UseG4[Id[this->String ref] val]) => None\n"
    "  fun g4_4(x: UseG4[EphemVal]) => None\n"
    "  fun dep1(x: RecDep[String iso^, String iso^]) => None\n"
    "  fun dep2(x: RecDep[(U8, U8), (U8, U8)]) => None\n"
    "  fun dep3(x: RecDep[Id[this->String ref] val, String val]) => None\n"
    "  fun dep4(\n"
    "    x: DepNonRecLam[Id[this->String ref] val,\n"
    "      {[C: String val](): None}]) => None\n"
    "  fun dep5(\n"
    "    x: DepNonRecLam[EphemVal, {[C: String val](): None}]) => None\n"
    "  fun dep6(\n"
    "    x: DepWrapLam[Id[this->String ref] val,\n"
    "      {[C: String val](): None}]) => None\n"
    "  fun con_view1(\n"
    "    x: ConView[Id[this->String ref] val,\n"
    "      Array[NonRecLam[String val] val]]) => None\n"
    "  fun con_view2(\n"
    "    x: ConView[EphemVal, Array[NonRecLam[String val] val]]) => None\n"
    "  fun drop_ok[A: Drop[Id[this->String ref] val]](a: A) => None\n";

  DO(test_compile(ok_src, "verify"));

  // The alias with the `^` comes after its use.
  const char* decl_order_src =
    "class ClassBefore\n"
    "  fun f[A: PairBefore[EphemValAfter]](a: A) => None\n"
    "type PairBefore[X: #any*] is (String val | X)\n"
    "type EphemValAfter is String val^\n";

  TearDown();
  SetUp();
  const char* decl_order_errs[] = {hat_alias_in_constraint, NULL};
  DO(test_expected_errors(decl_order_src, "flatten", decl_order_errs));

  const char* common_decls =
    "class Boxed\n"
    "struct MyStruct\n"
    "trait T1\n"
    "type Fn is @{()}\n"
    "type Id[X: #any*] is X\n"
    "type Drop[X: #any*] is None\n"
    "type KeepFirst[X: #any*, Y: #any*] is X\n"
    "type Ephem is String iso^\n"
    "type EphemVal is String val^\n"
    "type ViewBox is box->String ref\n"
    "type ViewRef is ref->String ref\n"
    "type ViewVal is val->String ref\n"
    "type ViewDef[X: #any* = val->String ref] is X\n"
    "type MidView is ViewDef\n"
    "type OuterMid is (String val | MidView)\n"
    "type AliasView[V: #any*, X: #any*] is V->X\n"
    "type W[V: #any*, X: #any*] is V->X\n"
    "type U[X: #any*] is (String val | X)\n"
    "type UId[X: #any*] is (Id[String val] | X)\n"
    "type UBase is (String val | None)\n"
    "type UAlias[X: #any*] is (UBase | X)\n"
    "type UOrder[X: #any*] is ((String val | None) | X)\n"
    "type IsectOrder[X: #any*] is ((String val | None) & X)\n"
    "type MergeTup[X: #any*] is ((String val, U8) | X)\n"
    "type MergeTp[A: #any*, X: #any*] is (A val | X)\n"
    "type MergeArr[X: #any*] is (box->String ref | X)\n"
    "type NonRecLam[Z: #any*] is {[A: Z](): None}\n"
    "type DropLam[Z: #any*] is KeepFirst[U8, NonRecLam[Z]]\n"
    "type DefaultLam[Z: #any*, DW = NonRecLam[Z]] is U8\n"
    "type WrapDefLam[Z: #any*] is DefaultLam[Z]\n"
    "type WrapArrDropLam[Z: #any*] is Array[KeepFirst[U8, NonRecLam[Z]]]\n"
    "type AliasPair[X: #any*, Y: #any*] is (X | Y)\n"
    "type ULam[Z: #any*] is AliasPair[NonRecLam[String val], NonRecLam[Z]]\n"
    "type InnerFlat[X: #any*] is\n"
    "  (U8 | NonRecLam[String val] | NonRecLam[X])\n"
    "type OuterFlat[X: #any*] is (U16 | InnerFlat[X])\n"
    "type RecLam[Z: #any*] is (None | {[A: Z](): Array[RecLam[Z]]})\n"
    "type RecBoth[Z: #any] is (Z | {[A: Z](): Array[RecBoth[Z]]})\n"
    "type RecBare is @{(): Array[RecBare]}\n"
    "type ValHat[X: #any*] is X val^\n"
    "type MakeRead[X: #any*] is {[A: X #read](): None}\n"
    "type MakeSendStar[X: #any*] is {[A: X #send*](): None}\n"
    "type OuterSendStar[V: #any*] is MakeSendStar[V!]\n"
    "type B is (box->String ref | U8)\n"
    "type ValView is (T1 val | val->T1 val)\n"
    "type RefView is (T1 val | ref->T1 val)\n"
    "type ViewOfT1 is val->T1 ref\n"
    "type BView is (T1 val | ViewOfT1)\n"
    "type TupView2 is ((T1 val | Id[val->T1 ref] val), U8)\n"
    "type WrapArg is Id[(T1 val | Id[val->T1 ref] val)]\n"
    "type WrapArg2 is Id[(String val | EphemVal)]\n"
    "type WrapArg3 is Id[(String val | String val^)]\n"
    "type WrapArg4 is Id[(T1 val | val->T1 val)]\n"
    "type WrapRevisit is (String val |\n"
    "  AliasPair[Id[String val], Id[String val^]])\n"
    "type U2 is (String val | String val^)\n"
    "type U3 is (String val | EphemVal)\n"
    "type U4 is (String val | Id[String val^])\n"
    "type DefHat[A: #any* = (String val | String val^)] is A\n"
    "type DefView[A: #any* = (String val | val->String ref)] is A\n"
    "type DefArrDirect[A: #any* = (String val | Id[val->String ref] val)]\n"
    "  is A\n"
    "type DefV1[A: #any*, DV = val->A] is DV\n"
    "type DefV2[A: #any*, DV = DefV1[A]] is DV\n"
    "type Foo[X: #any*, Y = ref->NonRecLam[X]] is Y\n"
    "type ToRef[X: #any*] is X ref\n"
    "class G5[A: Any #any, GB = (A | None)]\n"
    "class GBare[A: Any #any, GB = ToRef[A]]\n";

  TearDown();
  SetUp();
  DO(test_compile(common_decls, "verify"));

  struct BadCase
  {
    const char* snippet;
    const char* err;
  };

  const char* eph_spec_err =
    "can't specify ephemeral (^) in a type parameter constraint";
  const char* eph_use_err =
    "can't use an ephemeral (^) type in a type parameter constraint";
  const char* arr_err = "constraint contains an arrow type";

  const BadCase bad_cases[] = {
    {"class C\n  fun f[A: Ephem](a: A) => None\n", eph_use_err},
    {"class C\n  fun f[A: Ephem val^](a: A) => None\n", eph_spec_err},
    {"class C\n  fun f[A: EphemVal](a: A) => None\n", eph_use_err},
    {"class C\n  fun f[A: U[String val^]](a: A) => None\n", eph_use_err},
    {"class C\n  fun f[A: U[EphemVal]](a: A) => None\n", eph_use_err},
    {"class C\n  fun f[A: U[Id[String val^]]](a: A) => None\n",
      eph_use_err},
    {"class C\n  fun f[A: UId[Id[String val^]]](a: A) => None\n",
      eph_use_err},
    {"class C\n  fun f[A: UAlias[(String val^ | None)]](a: A) => None\n",
      eph_use_err},
    {"class C\n  fun f[A: UOrder[(None | String val^)]](a: A) => None\n",
      eph_use_err},
    {"class C\n  fun f[A: IsectOrder[(None | String val^)]](a: A) => None\n",
      eph_use_err},
    {"class C\n  fun f[A: Id[String] #send*^](a: A) => None\n",
      eph_spec_err},
    {"class C\n  fun f[A: Id[String] #any*^](a: A) => None\n",
      eph_spec_err},
    {"class C\n  fun f[A: ValHat[RecBare]](a: A) => None\n", eph_use_err},
    {"class C\n  fun f(x: NonRecLam[String val^]) => None\n",
      eph_use_err},
    {"class C\n  fun f(x: NonRecLam[(String val | String val^)]) => None\n",
      eph_use_err},
    {"class C\n  fun f(x: DropLam[String val^]) => None\n", eph_use_err},
    {"class C\n  fun f(x: DropLam[String val^] val) => None\n",
      eph_use_err},
    {"class C\n  fun f(x: WrapDefLam[String val^]) => None\n",
      eph_use_err},
    {"class C\n  fun f(x: WrapDefLam[String val^] val) => None\n",
      eph_use_err},
    {"class C\n  fun f(x: WrapArrDropLam[String val^]) => None\n",
      eph_use_err},
    {"class C\n  fun f(x: ULam[String val^]) => None\n", eph_use_err},
    {"class C\n  fun f(): (OuterFlat[String val^]^ | None) => None\n",
      eph_use_err},
    {"class C\n  fun f(x: RecLam[String val^]) => None\n", eph_use_err},
    {"class C\n  fun f[A: RecBoth[EphemVal] val](a: A) => None\n",
      eph_use_err},
    {"class C\n  fun f[A: Id[this->String ref] val](a: A) => None\n",
      arr_err},
    {"class C\n  fun f[A: ViewRef!](a: A) => None\n", arr_err},
    {"class C\n  fun f[A: AliasView[String val, String ref]](a: A) => None\n",
      arr_err},
    {"class C\n  fun f[A: U[Id[this->String ref] val]](a: A) => None\n",
      arr_err},
    {"class C\n  fun f[A: U[ViewVal]](a: A) => None\n", arr_err},
    {"class C\n  fun f[A: UId[Id[Id[this->String ref] val]]](a: A) => None\n",
      arr_err},
    {"class C\n"
      "  fun f[A: UAlias[(Id[this->String ref] val | None)]](a: A) => None\n",
      arr_err},
    {"class C\n  fun f[A: MergeTp[T1, Id[this->T1] val]](a: A) => None\n",
      arr_err},
    {"class C\n  fun f[A: MergeArr[box->Id[this->String ref] ref]](a: A)\n"
      "    => None\n", arr_err},
    {"class C\n"
      "  fun f(x: MakeRead[MergeTup[(Id[this->String ref] val, U8)]])\n"
      "    => None\n",
      "constraint contains a tuple"},
    {"class C\n  fun f[A: DefV2[String ref]](a: A) => None\n", arr_err},
    {"class C\n  fun f(x: NonRecLam[Id[this->String ref] val]) => None\n",
      arr_err},
    {"class C\n  fun f(x: NonRecLam[W[Boxed ref, String ref] val]) => None\n",
      arr_err},
    {"class C\n  fun f(): (OuterFlat[val->String ref]^ | None) => None\n",
      arr_err},
    {"class C\n  fun f(x: RecLam[Id[this->String ref] val]) => None\n",
      arr_err},
    {"class C\n  fun f(x: MakeRead[ViewBox]) => None\n", arr_err},
    {"class C\n  fun f(x: MakeRead[ViewRef!]) => None\n",
      arr_err},
    {"class C\n  fun f(x: MakeRead[(String val | box->String val)]) => None\n",
      arr_err},
    {"class C\n  fun f[V: Any #any](x: OuterSendStar[V]) => None\n",
      "can't apply a capability set to type parameter 'V'"},
    {"class C\n  fun f[T: String ref]() =>\n"
      "    iftype T <: AliasView[Boxed ref, String ref] then None end\n",
      arr_err},
    {"class K[T: B #read]\n", arr_err},
    {"class C\n  fun f[A]() => iftype A <: B #read then None end\n",
      arr_err},
    {"class C\n  fun f(x: Foo[Id[this->String ref] val]) => None\n",
      arr_err},
    // The compiler checks a lambda in a body after it has simplified the
    // aliases.
    {"class C\n  fun f() => {ref[A: ValView](a: A) => None}\n", arr_err},
    {"class C\n  fun f() => {ref[A: RefView](a: A) => None}\n", arr_err},
    {"class C\n  fun f() => {ref[A: BView](a: A) => None}\n", arr_err},
    {"class C\n  fun f() => {ref[A: OuterMid](a: A) => None}\n", arr_err},
    {"class C\n  fun f() =>\n"
      "    {ref[P, Q]() => iftype (P, Q) <: TupView2 then None end}\n",
      arr_err},
    {"class C\n  fun f() => {ref[A: WrapArg](a: A) => None}\n", arr_err},
    {"class C\n  fun f() => {ref[A: WrapArg2](a: A) => None}\n",
      eph_use_err},
    {"class C\n  fun f() => {ref[A: WrapArg3](a: A) => None}\n",
      eph_use_err},
    {"class C\n  fun f() => {ref[A: WrapArg4](a: A) => None}\n", arr_err},
    {"class C\n  fun f() => {ref[A: WrapRevisit](a: A) => None}\n",
      eph_use_err},
    {"class C\n  fun f() => {ref[A: U2](a: A) => None}\n", eph_use_err},
    {"class C\n  fun f() => {ref[A: U3](a: A) => None}\n", eph_use_err},
    {"class C\n  fun f() => {ref[A: U4](a: A) => None}\n", eph_use_err},
    {"class C\n  fun f() => {ref[A: DefHat](a: A) => None}\n",
      eph_use_err},
    {"class C\n  fun f() => {ref[A: DefView](a: A) => None}\n", arr_err},
    {"class C\n  fun f() => {ref[A: DefArrDirect](a: A) => None}\n",
      arr_err},
    // The default of a class.
    {"class C\n  fun f(x: G5[MyStruct]) => None\n",
      "is a struct, so it can't be a member of"},
    // A type argument that the alias drops is still checked.
    {"class C\n"
      "  fun f[A: Drop[AliasView[String tag, String ref]]](a: A) => None\n",
      "can't be a viewpoint, because it can be a tag"},
    {"class C\n  fun f[A]() =>\n"
      "    iftype A <: KeepFirst[U8, AliasView[String tag, String ref]] then\n"
      "      None\n"
      "    end\n",
      "can't be a viewpoint, because it can be a tag"},
    {"class C\n  fun f[A: Drop[Fn ref]](a: A) => None\n",
      "bare types always have 'val' capability"},
    {"class C\n  fun f[A]() => iftype KeepFirst[A, Fn ref] <: U8 then\n"
      "    None\n  end\n",
      "bare types always have 'val' capability"}
  };

  for(const BadCase& c : bad_cases)
  {
    std::string src = std::string(common_decls) + c.snippet;
    SCOPED_TRACE(c.snippet);
    TearDown();
    SetUp();
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}


// Aliases that a struct or a bare type can be a type argument of. Some expand
// to an invalid type for some type arguments.
static const char* const head_aliases =
  "struct S\n"
  "class C\n"
  "trait T\n"
  "class Box[A]\n"
  "type Fn is @{(U8): U8}\n"
  "type Id[A] is A\n"
  "type Pick[A, B] is A\n"
  "type MyPtr[A] is Pointer[A]\n"
  "type MyArr[A] is Array[A]\n"
  "type MySeq[A] is Seq[box->A]\n"
  "type Lam[A] is {(A): A}\n"
  "type InTuple[A] is Box[(A, U8)]\n"
  "type TupleOrNone[A] is ((A, U8) | None)\n"
  "type Rec[A] is (None | {(A): Rec[A]})\n"
  "type ArrOf[A: @{(U8): U8}] is Array[A]\n"
  "type OrU8[A] is (A | U8)\n"
  "type OrU8Id[A] is (Id[A] | U8)\n"
  "type AndT[A] is (A & T)\n"
  "type InBox[A] is Box[A]\n"
  "type InBox2[A] is InBox[A]\n"
  "type InBoxView[A] is Box[box->A]\n"
  "type LamOrU8[A] is {((A | U8))}\n"
  "type RecOrU8[A] is (None | {((A | U8)): RecOrU8[A]})\n"
  "type Swap[A, B] is (None | {((A | U8)): Swap[B, A]})\n"
  "type Def[A, B = (A | U8)] is Array[B]\n"
  "type DefUnused[A, B = (A | U8)] is A\n"
  "type DefOfDef[A, B = Id[A], D = (B | U8)] is Array[D]\n"
  "type DropOrNone[A] is Array[Pick[A, (A | None)]]\n"
  "type DropBox[A] is Array[Pick[A, Box[A]]]\n"
  "type ToRef[A] is A ref\n"
  "type DropRef[A, B = Pick[A, ToRef[A]]] is A\n";

static const char* const null_aliases =
  "type Null[A] is NullablePointer[A]\n"
  "type NullId[A] is NullablePointer[Id[A]]\n"
  "type NullView[A] is NullablePointer[box->A]\n"
  "type NullLam[A] is {(NullablePointer[A])}\n"
  "type NullCon[A, B: NullablePointer[A]] is B\n"
  "type NullOf[A: S] is NullablePointer[A]\n";

// `head_aliases`, and `null_aliases` if `use` has one of those in it. So an
// error in one of those doesn't make a test of another alias fail.
static std::string aliases_for(const std::string& use)
{
  return std::string(head_aliases) +
    ((use.find("Null") != std::string::npos) ? null_aliases : "");
}

static const char* const struct_in_union =
  "a struct can't be a member of a union type, including through a type alias";
static const char* const bare_in_union = "a bare type can't be a member of a "
  "union type, including through a type alias";
static const char* const struct_in_box = "a struct can't be a type argument of "
  "Box, including through a type alias";
static const char* const bare_in_box = "a bare type can't be a type argument "
  "of Box, including through a type alias";
static const char* const not_a_struct = "the type argument to NullablePointer "
  "must be a struct, also when a type alias passes it on";


TEST_F(WrittenTypeTest, StructOrBareTypeArgumentOfAnAlias)
{
  const char* types[] = {"MyPtr[S]", "MyPtr[Fn]", "MyArr[S]", "MyArr[Fn]",
    "MySeq[S]", "MySeq[Fn]", "Id[S]", "Id[Fn]", "Id[Id[S]]", "Pick[U8, S]",
    "Pick[S, U8]", "Pick[U8, Fn]", "Lam[S]", "Lam[Fn]", "InTuple[S]",
    "InTuple[Fn]", "TupleOrNone[S]", "TupleOrNone[Fn]", "Rec[S]", "Rec[Fn]",
    "Null[S]", "NullId[S]", "NullView[S]", "NullLam[S]",
    "NullCon[S, NullablePointer[S]]", "NullOf[S]", "ArrOf[Fn]",
    "Swap[C, C]", "DefOfDef[C]", "DropOrNone[C]", "DropBox[C]",
    "DropRef[C]", "DropRef[S]", "OrU8[C]", "InBox2[C]", "Def[C]",
    "OrU8[(S, U8)]", "InBox[(Fn, U8)]", "InBox[((Fn, U8) | None)]"};

  for(const char* type : types)
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src = aliases_for(type) + "primitive P\n  fun f(x: " + type +
      ") => None\n";
    EXPECT_NO_FATAL_FAILURE(test_compile(src.c_str(), "verify"));
  }
}


TEST_F(WrittenTypeTest, AliasPutsAStructOrBareTypeWhereItCannotBe)
{
  struct
  {
    const char* type;
    const char* error;
  } cases[] =
  {
    {"OrU8[S]", struct_in_union},
    {"OrU8[Fn]", bare_in_union},
    {"OrU8Id[S]", struct_in_union},
    {"OrU8[Id[S]]", struct_in_union},
    {"OrU8[box->S]", struct_in_union},
    {"OrU8[box->Fn]", bare_in_union},
    {"AndT[S]", "a struct can't be a member of an intersection type"},
    {"AndT[Fn]", "a bare type can't be a member of an intersection type"},
    {"InBox[S]", struct_in_box},
    {"InBox[Fn]", bare_in_box},
    {"InBox2[S]", struct_in_box},
    {"InBox2[Fn]", bare_in_box},
    {"InBoxView[S]", struct_in_box},
    {"InBoxView[Fn]", bare_in_box},
    {"LamOrU8[S]", struct_in_union},
    {"LamOrU8[Fn]", bare_in_union},
    {"RecOrU8[S]", struct_in_union},
    {"RecOrU8[Fn]", bare_in_union},
    {"Swap[C, S]", struct_in_union},
    {"Swap[C, Fn]", bare_in_union},
    {"Def[S]", struct_in_union},
    {"Def[Fn]", bare_in_union},
    {"DefUnused[S]", struct_in_union},
    {"DefUnused[Fn]", bare_in_union},
    {"DefOfDef[S]", struct_in_union},
    {"DefOfDef[Fn]", bare_in_union},
    {"DropOrNone[S]", struct_in_union},
    {"DropOrNone[Fn]", bare_in_union},
    {"DropBox[S]", struct_in_box},
    {"DropBox[Fn]", bare_in_box},
    {"DropRef[Fn]", cap_on_bare},
    {"Null[C]", not_a_struct},
    {"Null[Fn]", not_a_struct},
    {"Null[(S, U8)]", not_a_struct},
    {"Null[(S, S)]", not_a_struct},
    {"Null[(C | None)]", not_a_struct},
    {"Null[Q]", not_a_struct},
    {"NullId[C]", not_a_struct},
    {"NullView[C]", not_a_struct},
    {"NullView[Fn]", not_a_struct},
    {"NullLam[C]", not_a_struct}
  };

  struct
  {
    const char* before;
    const char* after;
  } places[] =
  {
    {"class U[Q]\n  fun f(x: ", ") => None\n"},
    {"class U[Q]\n  fun f(): (Array[", "] | None) => None\n"},
    {"class U[Q]\n  fun f[X: Array[", "]]() => None\n"},
    {"class U[Q]\n  fun f[X]() => iftype X <: Array[", "] then None end\n"}
  };

  for(auto& c : cases)
  {
    for(auto& p : places)
    {
      std::string before = aliases_for(c.type) + p.before;
      std::string src = before + c.type + p.after;
      SCOPED_TRACE(p.before + std::string(c.type));
      TearDown();
      SetUp();
      const char* errors[] = {c.error, NULL};
      EXPECT_NO_FATAL_FAILURE(test_expected_errors(src.c_str(), "expr",
        errors));
      errormsg_t* e = errors_get_first(opt.check.errors);
      ASSERT_NE((void*)NULL, e);
      // The error is at the reference that has the type argument, and not at
      // the ones in the aliases that pass it on.
      EXPECT_EQ(1 + (size_t)std::count(before.begin(), before.end(), '\n'),
        e->line);
      EXPECT_EQ(before.size() - before.rfind('\n'), e->pos);
    }
  }
}


TEST_F(WrittenTypeTest, StructOrBareTypeArgumentOfAnAliasInAnExpression)
{
  struct
  {
    const char* expr;
    const char* error;
  } cases[] =
  {
    {"MyArr[S].create()", NULL},
    {"MyArr[Fn].create()", NULL},
    {"Null[S].none()", NULL},
    {"InBox[(Fn, U8)].create()", NULL},
    {"InBox[S].create()", struct_in_box},
    {"InBox[Fn].create()", bare_in_box},
    {"Def[S].create()", struct_in_union},
    {"DropOrNone[S].create()", struct_in_union},
    {"Null[C].none()", not_a_struct},
    {"Null[Fn].none()", not_a_struct}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.expr);
    TearDown();
    SetUp();
    std::string src = aliases_for(c.expr) + "primitive P\n  fun f() => " +
      c.expr + "\n";

    if(c.error == NULL)
    {
      EXPECT_NO_FATAL_FAILURE(test_compile(src.c_str(), "verify"));
    } else {
      const char* errors[] = {c.error, NULL};
      EXPECT_NO_FATAL_FAILURE(test_expected_errors(src.c_str(), "expr",
        errors));
    }
  }
}


TEST_F(WrittenTypeTest, PlaceOfAStructOrBareTypeThatAnAliasMoves)
{
  struct
  {
    const char* alias;
    const char* use;
    const char* error;
    size_t pos;
    const char* note;
  } cases[] =
  {
    {"type A[X] is (U8 | X)", "A[S]", struct_in_union, 20,
      "it becomes a member of a union type here"},
    {"type A[X] is (T & X)", "A[S]", "a member of an intersection type", 19,
      "it becomes a member of an intersection type here"},
    {"type A[X] is Box[X]", "A[S]", struct_in_box, 18,
      "it becomes a type argument here"},
    {"type A[X] is NullablePointer[X]", "A[T]", not_a_struct, 30,
      "the type argument is here"}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.alias);
    TearDown();
    SetUp();
    std::string src = std::string(c.alias) + "\nstruct S\ntrait T\n"
      "class Box[Y]\nprimitive P\n  fun f(x: " + c.use + ") => None\n";
    const char* errors[] = {c.error, NULL};
    DO(test_expected_errors(src.c_str(), "flatten", errors));
    DO(check_places({{6, 12}}));
    DO(check_note(1, c.pos, c.note));
  }
}


TEST_F(WrittenTypeTest, StructInAnAliasIsReportedOnce)
{
  // Bad is wrong whatever uses it. The type argument in Middle makes OrU8
  // wrong, so the error is there and not where Middle is used. The default of
  // BadDef is wrong whatever X is.
  const char* decls =
    "struct S\n"
    "type OrU8[X] is (X | U8)\n"
    "type Bad is (S | U8)\n"
    "type Middle is Array[OrU8[S]]\n"
    "type BadDef[X, Y = (S | X)] is Array[Y]\n";
  const char* uses =
    "class C\n"
    "  fun a(a: Bad, b: Array[Bad], c: Middle, d: Middle) => None\n"
    "  fun b(a: BadDef[U8], b: BadDef[String]) => None\n";
  const char* member = "S ref is a struct, so it can't be a member of a union";
  const char* errors[] = {member, struct_in_union, member, NULL};

  DO(test_expected_errors((std::string(decls) + uses).c_str(), "flatten",
    errors));
  DO(check_places({{3, 14}, {4, 22}, {5, 21}}));

  // The order of the errors is the order of the checks, which depends on where
  // the uses are.
  TearDown();
  SetUp();
  const char* errors_at_use[] = {struct_in_union, member, member, NULL};
  DO(test_expected_errors((std::string(uses) + decls).c_str(), "flatten",
    errors_at_use));
  DO(check_places({{7, 22}, {6, 14}, {8, 21}}));
}

TEST_F(WrittenTypeTest, WrongNullablePointerInAnAliasAtEachUse)
{
  // Inner is checked for the same type argument in each use of Outer, and each
  // of those uses is wrong.
  const char* src =
    "class C\n"
    "type Inner[X] is NullablePointer[X]\n"
    "type Outer[X] is Array[Inner[X]]\n"
    "class D\n"
    "  fun a(a: Outer[C], b: Outer[C]) => None\n"
    "  fun b(a: Inner[C], b: Array[Outer[C]]) => None\n";
  const char* errors[] =
    {not_a_struct, not_a_struct, not_a_struct, not_a_struct, NULL};

  DO(test_expected_errors(src, "flatten", errors));
}


// Each public type parameter in builtin that can be a struct and can also be a
// bare type.
TEST_F(WrittenTypeTest, StructOrBareTypeArgumentOfABuiltinType)
{
  // The builtin package of the other tests doesn't have all of these.
  const char* types[] = {"Array[#]", "ArrayKeys[#, Array[#]]",
    "ArrayPairs[#, Array[#]]", "ArrayValues[#, Array[#]]", "Iterator[#]",
    "Pointer[#]", "ReadElement[#]", "ReadSeq[#]", "ResizableSeq[#]", "Seq[#]"};

  for(std::string arg : {"S", "Fn"})
  {
    std::string src = "struct S\ntype Fn is @{(U8): U8}\nprimitive P\n";
    char name = 'a';

    for(std::string type : types)
    {
      for(size_t i = type.find('#'); i != std::string::npos; i = type.find('#'))
        type.replace(i, 1, arg);

      src += std::string("  fun ") + name++ + "(x: " + type + ") => None\n";
    }

    src += "  fun init(x: " + arg + ") => Array[" + arg + "].init(x, 2)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    set_builtin(nullptr);
    EXPECT_NO_FATAL_FAILURE(test_compile(src.c_str(), "verify"));
  }

  // Only the first type parameter of these types can be one.
  struct
  {
    const char* type;
    const char* error;
  } invalid[] =
  {
    {"ArrayKeys[U8, S]", "a struct cannot be used as a type argument"},
    {"ArrayKeys[U8, Fn]", "a bare type cannot be used as a type argument"},
    {"Keys[U8, S]", "a struct can't be a type argument of ArrayKeys"},
    {"Keys[U8, Fn]", "a bare type can't be a type argument of ArrayKeys"},
    {"HasEq[S]", "a struct cannot be used as a type argument"},
    {"HasEq[Fn]", "a bare type cannot be used as a type argument"},
    {"Eq[S]", "a struct can't be a type argument of HasEq"},
    {"Eq[Fn]", "a bare type can't be a type argument of HasEq"}
  };

  for(auto& c : invalid)
  {
    SCOPED_TRACE(c.type);
    TearDown();
    SetUp();
    set_builtin(nullptr);
    std::string src = std::string("struct S\ntype Fn is @{(U8): U8}\n"
      "type Keys[A, B: Array[A] #read] is ArrayKeys[A, B]\n"
      "type Eq[A] is HasEq[A]\n"
      "primitive P\n  fun f(x: ") +
      c.type + ") => None\n";
    const char* errors[] = {c.error, NULL};
    EXPECT_NO_FATAL_FAILURE(test_expected_errors(src.c_str(), "expr", errors));
  }
}


TEST_F(WrittenTypeTest, StructOrBareTypeArgumentOfAnotherTypeOrMethod)
{
  const char* before = "struct S\ntype Fn is @{(U8): U8}\nclass Box[A]\n"
    "primitive M\n  fun m[A]() => None\n  fun init[B]() => None\n"
    "class ArrayKeys[A]\nprimitive P\n  fun f(";
  const char* struct_error = "a struct cannot be used as a type argument";
  const char* bare_error = "a bare type cannot be used as a type argument";
  use_t cases[] =
  {
    {"x: Box[S]) => None", struct_error},
    {"x: Box[Fn]) => None", bare_error},
    {"x: Box[box->S]) => None", struct_error},
    // The name is the same as in builtin, but the package isn't.
    {"x: ArrayKeys[S]) => None", struct_error},
    {") => M.m[S]()", struct_error},
    {") => M.m[Fn]()", bare_error},
    {") => M.init[S]()", struct_error},
    {") => DoNotOptimise[S](S)", struct_error},
    {"x: Box[(S, U8)]) => None", NULL},
    {"x: Box[(Fn, U8)]) => None", NULL},
    {"x: Box[((Fn, U8) | None)]) => None", NULL},
    {") => M.m[(Fn, U8)]()", NULL}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.type);
    TearDown();
    SetUp();
    std::string src = std::string(before) + c.type + "\n";

    if(c.error == NULL)
    {
      EXPECT_NO_FATAL_FAILURE(test_compile(src.c_str(), "verify"));
    } else {
      const char* errors[] = {c.error, NULL};
      EXPECT_NO_FATAL_FAILURE(test_expected_errors(src.c_str(), "expr",
        errors));
    }
  }
}


TEST_F(WrittenTypeTest, PointerConvertOfAStructOrBareType)
{
  std::string pointer = "struct Pointer[A]\n";
  std::string builtin = default_builtin();
  size_t pos = builtin.find(pointer);
  ASSERT_NE(std::string::npos, pos);
  builtin.insert(pos + pointer.size(),
    "  fun _convert[B](): this->Pointer[B] => compile_intrinsic\n"
    "  fun _other[B](): this->Pointer[B] => compile_intrinsic\n");
  builtin += "\nstruct S\ntype Fn is @{(U8): U8}\nprimitive P\n"
    "  fun f(x: Pointer[U8]) =>\n    ";

  for(std::string call : {"x._convert[S]()", "x._convert[Fn]()",
    "x._convert[(Fn, U8)]()"})
  {
    SCOPED_TRACE(call);
    TearDown();
    SetUp();
    std::string src = builtin + call + "\n";
    set_builtin(src.c_str());
    EXPECT_NO_FATAL_FAILURE(test_compile("primitive Q", "verify"));
  }

  TearDown();
  SetUp();
  std::string src = builtin + "x._other[S]()\n";
  set_builtin(src.c_str());
  const char* errors[] = {"a struct cannot be used as a type argument", NULL};
  DO(test_expected_errors("primitive Q", "expr", errors));
}


TEST_F(WrittenTypeTest, StructArgumentOfAnAliasThatIsWrongInItself)
{
  // The type argument is a struct too, but it isn't what is wrong. So the error
  // is only where the alias is declared.
  struct
  {
    const char* alias;
    const char* use;
    const char* error;
    size_t pos;
  } cases[] =
  {
    {"type A[X] is (Array[X] | S)", "A[S]",
      "S ref is a struct, so it can't be a member of a union type", 26},
    {"type A[X] is (Array[X] | Fn)", "A[Fn]",
      "a bare type, so it can't be a member of a union type", 26},
    {"type A[X] is Array[(Box[S], X)]", "A[S]",
      "a struct cannot be used as a type argument", 25},
    {"type A[X] is Array[(NullablePointer[C], X)]", "A[C]",
      "the type argument to NullablePointer must be a struct", 21},
    // A union or an intersection is never a struct itself.
    {"type A[X, Y] is NullablePointer[(X | Y)]", "None",
      "the type argument to NullablePointer must be a struct", 17},
    {"type A[X, Y] is NullablePointer[(X & Y)]", "None",
      "the type argument to NullablePointer must be a struct", 17},
    {"type A[X, Y] is Null[(X | Y)]", "None", not_a_struct, 17},
    {"type A[X, Y] is Null[(X & Y)]", "None", not_a_struct, 17}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.alias);
    TearDown();
    SetUp();
    std::string src = std::string(c.alias) + "\nstruct S\nclass C\n"
      "type Fn is @{(U8): U8}\nclass Box[Y]\n"
      "type Null[Y] is NullablePointer[Y]\nprimitive P\n  fun f(x: " +
      c.use + ") => None\n";
    const char* errors[] = {c.error, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errors));
    DO(check_places({{1, c.pos}}));
  }
}


TEST_F(WrittenTypeTest, NullablePointerInAValueThatLeavesAnIftype)
{
  // If the compiler doesn't take the type in the condition as valid, `y` has
  // the type of the constraint, which has no `values`.
  for(std::string type : {"Array[S]", "Array[Pointer[S]]",
    "Array[NullablePointer[S]]"})
  {
    std::string src = "struct S\nprimitive P\n"
      "  fun f[A: Any #any](x: A) =>\n"
      "    let y = iftype A <: " + type + " then consume x else " + type +
      " end\n    y.values()\n";
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    EXPECT_NO_FATAL_FAILURE(test_compile(src.c_str(), "verify"));
  }
}


TEST_F(WrittenTypeTest, RecursiveAliasThatRotatesManyTypeParameters)
{
  // Each step replaces one of the type parameters by U8 or keeps it, so the
  // alias refers to itself with each mix of the two.
  std::string params;
  std::string rest;

  for(int i = 0; i < 15; i++)
  {
    std::string name = "A" + std::to_string(i);
    params += name + ", ";
    rest += (i > 0) ? (name + ", ") : "";
  }

  std::string start = "struct S\ntype R[" + params + "B] is (None | Array[R[" +
    rest + "U8, B]] | Array[R[" + rest + "A0, B]] | Array[A0]";

  // The declaration of Q has no type argument for B, so NullablePointer[B] is
  // valid there.
  for(std::string end : {")\n", " | Array[NullablePointer[S]])\n",
    ")\ntype Q[@B] is (Array[R[@B]] | Array[NullablePointer[B]])\n"})
  {
    for(size_t i = end.find('@'); i != std::string::npos; i = end.find('@'))
      end.replace(i, 1, params);

    SCOPED_TRACE(end);
    TearDown();
    SetUp();
    EXPECT_NO_FATAL_FAILURE(test_compile((start + end).c_str(), "verify"));
  }

  // These are wrong whatever the type arguments are, so the check doesn't need
  // an entry for each mix.
  const char* errors_class[] = {
    "the type argument to NullablePointer must be a struct", NULL};

  for(std::string type : {"C", "CA", "box->C", "(A0 | A1)", "(A0 & A1)",
    "(A0, U8)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    DO(test_expected_errors((start + " | Array[NullablePointer[" + type +
      "]])\nclass C\ntype CA is C\n").c_str(), "expr", errors_class));
  }

  // To find whether B can be another type than a struct here, the check needs
  // an entry for each mix.
  const char* errors[] = {"type alias expansion is too complex to check", NULL};
  TearDown();
  SetUp();
  DO(test_expected_errors((start + " | Array[NullablePointer[B]])\n").c_str(),
    "flatten", errors));

  // An alias that doesn't need that many is still checked in full.
  const char* errors_after[] = {not_a_struct, NULL};
  TearDown();
  SetUp();
  DO(test_expected_errors((start + ")\nclass C\n"
    "type Null[A] is NullablePointer[A]\ntype Id[A] is Null[A]\n"
    "primitive P\n  fun f(x: Id[C]) => None\n").c_str(), "flatten",
    errors_after));
}


// The declarations of L0 to L15, where L15 names L0 with each mix of its own
// type parameters and U8. `params` becomes the type parameters of each.
static std::string alias_of_many_mixes(std::string& params)
{
  const int width = 15;
  std::string rest;

  for(int i = 0; i < width; i++)
  {
    std::string name = "A" + std::to_string(i);
    params += ((i > 0) ? ", " : "") + name;
    rest += (i > 0) ? (name + ", ") : "";
  }

  std::string src = "type Pick[A, B] is A\ntype L0[" + params + "] is A0\n";

  for(int i = 1; i <= width; i++)
  {
    std::string below = "L" + std::to_string(i - 1) + "[" + rest;
    src += "type L" + std::to_string(i) + "[" + params + "] is Pick[" + below +
      "A0], " + below + "U8]]\n";
  }

  return src;
}

TEST_F(WrittenTypeTest, WholeTypeThatNeedsManyEntries)
{
  // written_type_has_arrow and written_type_can_be_constraint don't use whether
  // a type is a struct. So all mixes have the same facts and need one entry.
  // Otherwise they would go over the limit.
  std::string params;
  std::string src = alias_of_many_mixes(params);

  src += "type Many[" + params + "] is L15[" + params + "]\n"
    "type View is box->String\n";
  DO(test_compile(src.c_str(), "typealias_recursion"));

  ast_t* many = typealias_body(lookup_type("Many"));
  ast_t* view = typealias_body(lookup_type("View"));

  EXPECT_FALSE(written_type_has_arrow(many));
  EXPECT_TRUE(written_type_has_arrow(view));
  EXPECT_TRUE(written_type_can_be_constraint(many));
  EXPECT_FALSE(written_type_can_be_constraint(view));

  written_types_t* live = written_types_create_live();
  EXPECT_TRUE(written_type_can_be_constraint_live(many, live));
  EXPECT_FALSE(written_type_can_be_constraint_live(view, live));
  written_types_free(live);
}

TEST_F(WrittenTypeTest, NullablePointerThatNeedsManyEntries)
{
  // Whether the type argument in Z is a struct needs an entry for each mix, and
  // that goes over the limit. The check of Q comes after that, and must still
  // have its own error.
  std::string params;
  std::string decls = alias_of_many_mixes(params);
  decls += "struct S\n"
    "type OrU8[A] is (A | U8)\n"
    "type Null[A] is NullablePointer[A]\n"
    "type Z[" + params + "] is Array[NullablePointer[(L15[" + params +
    "], U8)]]\n"
    "type Q[A] is Array[Null[A]]\n"
    "class C\n";
  const char* use = "class D\n  fun f(x: Q[C]) => None\n";
  const char* errors[] =
    {"type alias expansion is too complex to check", not_a_struct, NULL};

  DO(test_expected_errors((decls + "type Y[" + params + "] is Array[Z[" +
    params + "]]\n" + use).c_str(), "flatten", errors));

  // Another error in Y ends its check before the one that finds out whether Z
  // is right.
  TearDown();
  SetUp();
  const char* other_error[] = {struct_in_union, not_a_struct, NULL};
  DO(test_expected_errors((decls + "type Y[" + params + "] is (Z[" + params +
    "], OrU8[S])\n" + use).c_str(), "flatten", other_error));
}

TEST_F(WrittenTypeTest, CapabilityAndConstraintInAnUnusedAliasArgument)
{
  // The first two aliases don't use Y.
  const char* aliases[] = {
    "type Two[X, Y] is X\n",
    "type Two[X, Y] is Array[X]\n",
    "type Two[X, Y] is Array[Y]\n"};
  const char* constraint = "type argument is outside its constraint";

  struct
  {
    const char* decl;
    const char* error;
  } cases[] = {
    {"type W is Two[U8, BoxOf[(U8, U8)]]\n", cap_on_tuple},
    {"type W[A: Any #any] is Array[Two[A, BoxOf[A]]]\n"
      "class D\n  fun f(x: W[(U8, U8)]) => None\n", cap_on_tuple},
    {"type W[A: Any #any, B: Any #any = Two[A, BoxOf[A]]] is Array[A]\n"
      "class D\n  fun f(x: W[(U8, U8)]) => None\n", cap_on_tuple},
    {"type W is Two[U8, Num[String]]\n", constraint},
    {"type W[A] is Array[Two[A, Num[A]]]\n", constraint},
    {"class W[A, B = Two[A, Num[A]]]\n", constraint},
    {"class D\n  fun f[A, B = Two[A, Num[A]]]() => None\n", constraint},

    // The default of a class can apply a capability to a type parameter that is
    // a tuple.
    {"class W[A: Any #any, B: Any #any = Two[A, BoxOf[A]]]\n"
      "class D\n  fun f(x: W[(U8, U8)]) => None\n", NULL}};

  for(auto& c : cases)
  {
    for(const char* alias : aliases)
    {
      std::string src = std::string(alias) +
        "type BoxOf[X: Any #any] is X box\n"
        "class Num[T: (U8 | None)]\n" + c.decl;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        const char* errors[] = {c.error, NULL};
        DO(test_expected_errors(src.c_str(), "expr", errors));
      }
    }
  }
}
