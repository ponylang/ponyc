#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>
#include <pass/scope.h>
#include <ast/stringtab.h>
#include <pass/pass.h>
#include <pkg/package.h>
#include <pkg/use.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "scope"))
#define TEST_ERROR(src) DO(test_error(src, "scope"))
#define TEST_ERROR_WITH_NOTE(src, primary, note) \
  { const char* errs[] = {primary, NULL}; \
    const char* frame_strs[] = {note, NULL}; \
    const char** frames[] = {frame_strs, NULL}; \
    DO(test_expected_error_frames(src, "scope", errs, frames)); }


class ScopeTest : public PassTest
{};


TEST_F(ScopeTest, Actor)
{
  const char* src = "actor Foo";

  TEST_COMPILE(src);

  ASSERT_ID(TK_ACTOR, lookup_type("Foo"));
  ASSERT_EQ(1, ref_count(module, "Foo"));
}


TEST_F(ScopeTest, Class)
{
  const char* src = "class Foo";

  TEST_COMPILE(src);

  ASSERT_ID(TK_CLASS, lookup_type("Foo"));
  ASSERT_EQ(1, ref_count(module, "Foo"));
}


TEST_F(ScopeTest, Primitive)
{
  const char* src = "primitive Foo";

  TEST_COMPILE(src);

  ASSERT_ID(TK_PRIMITIVE, lookup_type("Foo"));
  ASSERT_EQ(1, ref_count(module, "Foo"));
}


TEST_F(ScopeTest, Trait)
{
  const char* src = "trait Foo";

  TEST_COMPILE(src);

  ASSERT_ID(TK_TRAIT, lookup_type("Foo"));
  ASSERT_EQ(1, ref_count(module, "Foo"));
}


TEST_F(ScopeTest, Interface)
{
  const char* src = "interface Foo";

  TEST_COMPILE(src);

  ASSERT_ID(TK_INTERFACE, lookup_type("Foo"));
  ASSERT_EQ(1, ref_count(module, "Foo"));
}


TEST_F(ScopeTest, TypeAlias)
{
  const char* src = "type Foo is Bar";

  TEST_COMPILE(src);

  ASSERT_ID(TK_TYPE, lookup_type("Foo"));
  ASSERT_EQ(1, ref_count(module, "Foo"));
}


TEST_F(ScopeTest, VarField)
{
  const char* src = "class C var foo: U32";

  TEST_COMPILE(src);

  ASSERT_ID(TK_FVAR, lookup_member("C", "foo"));
  ASSERT_EQ(1, ref_count(module, "foo"));
}


TEST_F(ScopeTest, LetField)
{
  const char* src = "class C let foo: U32";

  TEST_COMPILE(src);

  ASSERT_ID(TK_FLET, lookup_member("C", "foo"));
  ASSERT_EQ(1, ref_count(module, "foo"));
}


TEST_F(ScopeTest, Be)
{
  const char* src = "actor A be foo() => None";

  TEST_COMPILE(src);

  ASSERT_ID(TK_BE, lookup_member("A", "foo"));
  ASSERT_EQ(1, ref_count(module, "foo"));
}


TEST_F(ScopeTest, New)
{
  const char* src = "actor A new foo() => None";

  TEST_COMPILE(src);

  ASSERT_ID(TK_NEW, lookup_member("A", "foo"));
  ASSERT_EQ(1, ref_count(module, "foo"));
}


TEST_F(ScopeTest, Fun)
{
  const char* src = "actor A fun foo() => None";

  TEST_COMPILE(src);

  ASSERT_ID(TK_FUN, lookup_member("A", "foo"));
  ASSERT_EQ(1, ref_count(module, "foo"));
}


TEST_F(ScopeTest, FunParam)
{
  const char* src = "actor A fun foo(bar: U32) => None";

  TEST_COMPILE(src);

  ast_t* foo = lookup_member("A", "foo");
  ASSERT_ID(TK_FUN, foo);
  ASSERT_ID(TK_PARAM, lookup_in(foo, "bar"));
  ASSERT_EQ(1, ref_count(module, "bar"));
}


TEST_F(ScopeTest, TypeParam)
{
  const char* src = "actor A fun foo[T]() => None";

  TEST_COMPILE(src);

  ast_t* foo = lookup_member("A", "foo");
  ASSERT_ID(TK_FUN, foo);
  ASSERT_ID(TK_TYPEPARAM, lookup_in(foo, "T"));
  ASSERT_EQ(1, ref_count(module, "T"));
}


TEST_F(ScopeTest, Local)
{
  const char* src = "actor A fun foo() => var bar: U32 = 3";

  TEST_COMPILE(src);

  ast_t* foo = lookup_member("A", "foo");
  ASSERT_ID(TK_FUN, foo);
  ASSERT_ID(TK_VAR, lookup_in(foo, "bar"));
  ASSERT_EQ(1, ref_count(module, "bar"));
}


TEST_F(ScopeTest, MultipleLocals)
{
  const char* src =
    "actor A\n"
    "  fun wombat() =>\n"
    "    (var foo: Type1, var bar: Type2, let aardvark: Type3) = f()";

  TEST_COMPILE(src);

  ast_t* wombat = lookup_member("A", "wombat");
  ASSERT_ID(TK_FUN, wombat);

  ASSERT_ID(TK_VAR, lookup_in(wombat, "foo"));
  ASSERT_ID(TK_VAR, lookup_in(wombat, "bar"));
  ASSERT_ID(TK_LET, lookup_in(wombat, "aardvark"));

  ASSERT_EQ(1, ref_count(module, "foo"));
  ASSERT_EQ(1, ref_count(module, "bar"));
  ASSERT_EQ(1, ref_count(module, "aardvark"));
}


TEST_F(ScopeTest, NestedLocals)
{
  const char* src =
    "actor A\n"
    "  fun wombat() =>"
    "    (var foo: Type1, (var bar: Type2, let aardvark: Type3)) = f()";

  TEST_COMPILE(src);

  ast_t* wombat = lookup_member("A", "wombat");
  ASSERT_ID(TK_FUN, wombat);

  ASSERT_ID(TK_VAR, lookup_in(wombat, "foo"));
  ASSERT_ID(TK_VAR, lookup_in(wombat, "bar"));
  ASSERT_ID(TK_LET, lookup_in(wombat, "aardvark"));

  ASSERT_EQ(1, ref_count(module, "foo"));
  ASSERT_EQ(1, ref_count(module, "bar"));
  ASSERT_EQ(1, ref_count(module, "aardvark"));
}


TEST_F(ScopeTest, SameScopeNameClash)
{
  const char* src1 =
    "actor A\n"
    "  fun foo() =>\n"
    "    var bar1: U32 = 3\n"
    "    var bar2: U32 = 4";

  TEST_COMPILE(src1);

  const char* src2 =
    "actor A\n"
    "  fun foo() =>\n"
    "    var bar: U32 = 3\n"
    "    var bar: U32 = 4";

  TEST_ERROR(src2);
}


TEST_F(ScopeTest, SiblingScopeNoClash)
{
  const char* src =
    "actor A1\n"
    "  fun foo(foo2:U32) => 3\n"
    "actor A2\n"
    "  fun foo(foo2:U32) => 3";

  TEST_COMPILE(src);
}


TEST_F(ScopeTest, Package)
{
  const char* src = "actor A";

  DO(test_compile(src, "import"));

  // Builtin types go in the file symbol table
  ASSERT_ID(TK_PRIMITIVE, lookup_in(file, "U32"));
  ASSERT_EQ(1, ref_count(module, "U32"));
}


TEST_F(ScopeTest, CanShadowDontcare)
{
  const char* src =
    "actor A\n"
    "  fun foo() =>\n"
    "    var _: None = None\n"
    "    var _: None = None";

  TEST_COMPILE(src);
}


TEST_F(ScopeTest, MethodOverloading)
{
  const char* src =
    "actor A\n"
    "  fun foo() => None\n"
    "  fun foo(a: None) => None";

  TEST_ERROR(src);
}


TEST_F(ScopeTest, IftypeSpecMixMethodKindsInGroup)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Stringable val => None\n"
    "  be foo() iftype A <: Hashable val => None";

  TEST_ERROR(src);
}


TEST_F(ScopeTest, IftypeSpecDuplicateDefault)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Stringable val => None\n"
    "  fun foo(): None => None";

  TEST_ERROR(src);
}


TEST_F(ScopeTest, IftypeSpecOnTrait)
{
  const char* src =
    "interface Stringable\n"
    "trait Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Stringable val => None";

  DO(test_compile(src, "name"));
}


TEST_F(ScopeTest, IftypeSpecOnInterface)
{
  const char* src =
    "interface Stringable\n"
    "interface Foo[A: Any val]\n"
    "  fun foo(): None\n"
    "  fun foo(): None iftype A <: Stringable val";

  DO(test_compile(src, "name"));
}


TEST_F(ScopeTest, IftypeSpecMixMethodKindsFirstGroup)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  be foo() iftype A <: Stringable val => None";

  TEST_ERROR(src);
}


TEST_F(ScopeTest, IftypeSpecTwoGuardsNoDefault)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  fun foo(): None iftype A <: Stringable val => None\n"
    "  fun foo(): None iftype A <: Hashable val => None";

  const char* errs[] =
    {"overloaded 'foo' has no default method (without a guard)", NULL};
  DO(test_expected_errors(src, "scope", errs));
}


TEST_F(ScopeTest, IftypeGuardSubtypeNotTypeParam)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype String <: Stringable val => None";

  const char* errs[] =
    {"the subtype in an iftype guard must be a type parameter or a tuple of "
      "type parameters", NULL};
  DO(test_expected_errors(src, "name", errs));
}


TEST_F(ScopeTest, IftypeGuardTupleSubNonTupleSuper)
{
  const char* src =
    "class Foo[A: Any val, B: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype (A, B) <: U32 val => None";

  const char* errs[] =
    {"the subtype in an iftype guard is a tuple but the supertype is not",
      NULL};
  DO(test_expected_errors(src, "name", errs));
}


TEST_F(ScopeTest, IftypeGuardTupleCardinalityMismatch)
{
  const char* src =
    "class Foo[A: Any val, B: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype (A, B) <: (Stringable val, Hashable val, Any val) => None";

  const char* errs[] =
    {"the subtype and the supertype in an iftype guard must have the same "
      "cardinality", NULL};
  DO(test_expected_errors(src, "name", errs));
}


TEST_F(ScopeTest, IftypeGuardNonNominalSubtype)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype (A | None) <: Stringable val => None";

  const char* errs[] =
    {"the subtype in an iftype guard must be a type parameter or a tuple of "
      "type parameters", NULL};
  DO(test_expected_errors(src, "name", errs));
}


TEST_F(ScopeTest, IftypeSpecCompiles)
{
  const char* src =
    "interface Stringable\n"
    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Stringable val => None";

  DO(test_compile(src, "name"));
}


TEST_F(ScopeTest, IftypeSpecConjunctionGuard)
{
  const char* src =
    "interface Stringable\n"
    "class Foo[A: Any val, B: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Stringable val and B <: Stringable val"
    " => None";

  DO(test_compile(src, "name"));
}


TEST_F(ScopeTest, IftypeSpecDisjunctionGuard)
{
  const char* src =
    "interface Stringable\n"
    "interface Hashable\n"
    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Stringable val or A <: Hashable val"
    " => None";

  DO(test_compile(src, "name"));
}


TEST_F(ScopeTest, IftypeSpecDisjunctionGuardMethodTypeParam)
{
  const char* src =
    "primitive Foo\n"
    "  fun two[A: Any val](a: A): U8 => 0\n"
    "  fun two[A: Any val](a: A): U8 iftype A <: U32 val or A <: U8 val => 1\n"
    "  fun three[A: Any val](a: A): U8 => 0\n"
    "  fun three[A: Any val](a: A): U8"
    " iftype A <: U32 val or A <: U8 val or A <: U16 val => 1\n"
    "  fun mixed_case[Item: Any val](a: Item): U8 => 0\n"
    "  fun mixed_case[Item: Any val](a: Item): U8"
    " iftype Item <: U32 val or Item <: U8 val => 1";

  DO(test_compile(src, "name"));
}


TEST_F(ScopeTest, IftypeSpecDisjunctionDifferentParams)
{
  const char* src =
    "class Foo[A: Any val, B: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Stringable val or B <: Stringable val"
    " => None";

  const char* errs[] =
    {"all branches of an 'or' guard must constrain the same type parameter",
      NULL};
  DO(test_expected_errors(src, "name", errs));
}


TEST_F(ScopeTest, IftypeSpecTraitProvidesGroup)
{
  const char* src =
    "interface Stringable\n"
    "trait Bar[A: Any val]\n"
    "  fun bar(): None => None\n"
    "  fun bar(): None iftype A <: Stringable val => None\n"
    "\n"
    "class Foo[A: Any val] is Bar[A]";

  DO(test_compile(src, "name"));
}


TEST_F(ScopeTest, IftypeSpecTwoGuardsBeforeDefault)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "  fun f(): U8 iftype A <: U16 => 2\n"
    "  fun f(): U8 => 0";

  DO(test_compile(src, "name"));

  ast_t* group = lookup_member("C", "f");
  ASSERT_NE((void*)NULL, group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(group));

  // The default comes first, then the specializations in declaration order.
  ast_t* m = ast_child(group);
  ASSERT_EQ(4u, ast_line(m));
  m = ast_sibling(m);
  ASSERT_EQ(2u, ast_line(m));
  m = ast_sibling(m);
  ASSERT_EQ(3u, ast_line(m));
  ASSERT_EQ((void*)NULL, ast_sibling(m));
}


TEST_F(ScopeTest, IftypeSpecTwoGuardsBeforeDuplicateDefault)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "  fun f(): U8 iftype A <: U16 => 2\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 => 3";

  const char* errs[] = {"duplicate default for overloaded 'f'", NULL};
  DO(test_expected_errors(src, "scope", errs));
}


TEST_F(ScopeTest, IftypeSpecTwoGuardsThenOtherMethodKind)
{
  const char* src =
    "actor A[X: Any val]\n"
    "  fun f(): U8 iftype X <: U8 => 1\n"
    "  fun f(): U8 iftype X <: U16 => 2\n"
    "  be f() => None";

  const char* errs[] = {"can't mix method kinds in overloaded 'f'", NULL};
  DO(test_expected_errors(src, "scope", errs));
}


TEST_F(ScopeTest, MethodAfterFieldWithSameName)
{
  const char* src =
    "class C\n"
    "  let f: U8 = 0\n"
    "  fun f(): U8 => 1";

  const char* errs[] = {"can't reuse name 'f'", NULL};
  DO(test_expected_errors(src, "scope", errs));
}


TEST_F(ScopeTest, GuardedMethodAfterFieldWithSameName)
{
  const char* src =
    "class C[A: Any val]\n"
    "  let f: U8 = 0\n"
    "  fun f(): U8 iftype A <: U8 => 1";

  const char* errs[] = {"can't reuse name 'f'", NULL};
  DO(test_expected_errors(src, "scope", errs));
}


TEST_F(ScopeTest, MethodWithSameNameAsPackageAlias)
{
  add_module("other", "primitive P");

  const char* src =
    "use other = \"other\"\n"
    "class C\n"
    "  fun other(): U8 => 1";

  const char* errs[] = {"can't reuse name 'other'", NULL};
  DO(test_expected_errors(src, "scope", errs));
}


TEST_F(ScopeTest, PackageAliasesToSamePackageDifferOnlyByCase)
{
  add_module("other", "primitive P");

  const char* src =
    "use foo = \"other\"\n"
    "use \"other\"\n"
    "use fOo = \"other\"\n"
    "class C";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'fOo'",
    "previous use of 'fOo' differs only by case");

  // The note points at the earlier alias.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)1, e->frame->line);
  EXPECT_EQ((size_t)5, e->frame->pos);
}


TEST_F(ScopeTest, PackageAliasesToSamePackageWithSameName)
{
  add_module("other", "primitive P");

  const char* src =
    "use foo = \"other\"\n"
    "use foo = \"other\"\n"
    "class C";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'foo'",
    "previous use of 'foo'");
}


TEST_F(ScopeTest, PackageAliasesToDifferentPackagesDifferOnlyByCase)
{
  add_module("other", "primitive P");
  add_module("another", "primitive Q");

  const char* src =
    "use foo = \"other\"\n"
    "use fOo = \"another\"\n"
    "class C";

  TEST_ERROR_WITH_NOTE(src,
    "can't reuse name 'fOo'",
    "previous use of 'fOo' differs only by case");

  // The note points at the earlier alias.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)1, e->frame->line);
  EXPECT_EQ((size_t)5, e->frame->pos);
}


TEST_F(ScopeTest, PackageAliasesToSamePackageWithDifferentNames)
{
  add_module("other", "primitive P");

  const char* src =
    "use foo = \"other\"\n"
    "use bar = \"other\"\n"
    "class C\n"
    "  fun f(): (foo.P, bar.P) => (foo.P, bar.P)";

  TEST_COMPILE(src);
}


/*
TEST_F(ScopeTest, Use)
{
  const char* src =
    "use \n"
    "actor A";

  TEST_COMPILE(src);

  // Builtin types go in the module symbol table
  WALK_TREE(module);
  LOOKUP("U32", TK_PRIMITIVE);

  ASSERT_EQ(1, ref_count(module, "U32"));
}


TEST_F(ScopeTest, Use)
{
  const char* tree =
    "(program{scope} (module{scope} (file{scope}"
    "  (use{def start} x \"test\" x))))";

  const char* used_module =
    "class Foo";

  add_module("test", used_module);

  DO(build(tree));
  ASSERT_EQ(AST_OK, run_scope());

  // Use imported types go in the file symbol table
  ast_t* file_ast = find_sub_tree(ast, TK_FILE);
  symtab_t* file_symtab = ast_get_symtab(file_ast);
  ASSERT_NE((void*)NULL, symtab_find(file_symtab, stringtab(opt.strtab, "Foo"), NULL));
}


TEST_F(ScopeTest, UseAs)
{
  const char* tree =
    "(program{scope} (module{scope} (file{scope}"
    "  (use{def start} (id bar) \"test\" x))))";

  const char* used_module =
    "class Foo";

  add_module("test", used_module);

  DO(build(tree));
  ASSERT_EQ(AST_OK, run_scope());

  // Use imported types go in the file symbol table
  ast_t* file_ast = find_sub_tree(ast, TK_FILE);
  symtab_t* file_symtab = ast_get_symtab(file_ast);
  ASSERT_NE((void*)NULL, symtab_find(file_symtab, stringtab(opt.strtab, "bar"), NULL));
  ASSERT_EQ((void*)NULL, symtab_find(file_symtab, stringtab(opt.strtab, "Foo"), NULL));
}


TEST_F(ScopeTest, UseConditionTrue)
{
  const char* tree =
    "(program{scope} (module{scope} (file{scope}"
    "  (use x \"test\" (reference (id debug))))))";

  const char* used_module =
    "class Foo";

  add_module("test", used_module);

  DO(build(tree));
  ASSERT_EQ(AST_OK, run_scope());

  // Use imported types go in the file symbol table
  ast_t* file_ast = find_sub_tree(ast, TK_FILE);
  symtab_t* file_symtab = ast_get_symtab(file_ast);
  ASSERT_NE((void*)NULL, symtab_find(file_symtab, stringtab(opt.strtab, "Foo"), NULL));
}


TEST_F(ScopeTest, UseConditionFalse)
{
  const char* tree =
    "(program{scope} (module{scope} (file{scope}"
    "  (use x \"test\" (call x x (. (reference (id debug)) (id op_not)))))))";

  const char* used_module =
    "class Foo";

  add_module("test", used_module);

  DO(build(tree));
  ASSERT_EQ(AST_OK, run_scope());

  // Nothing should be imported
  ast_t* file_ast = find_sub_tree(ast, TK_FILE);
  symtab_t* file_symtab = ast_get_symtab(file_ast);
  ASSERT_EQ((void*)NULL, symtab_find(file_symtab, stringtab(opt.strtab, "Foo"), NULL));
}
*/

TEST_F(ScopeTest, LocalNamedLikeThis)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let tHis: U8 = 0";

  const char* errs[] =
    {"can't use the name 'tHis', which differs from 'this' only by case", NULL};
  DO(test_expected_errors(src, "scope", errs));
}

TEST_F(ScopeTest, FieldNamedLikeThis)
{
  const char* src =
    "class C\n"
    "  let thiS: U8 = 0";

  const char* errs[] =
    {"can't use the name 'thiS', which differs from 'this' only by case", NULL};
  DO(test_expected_errors(src, "scope", errs));
}

TEST_F(ScopeTest, ParamNamedLikeThis)
{
  const char* src =
    "class C\n"
    "  fun f(tHIS: U8) => None";

  const char* errs[] =
    {"can't use the name 'tHIS', which differs from 'this' only by case", NULL};
  DO(test_expected_errors(src, "scope", errs));
}

TEST_F(ScopeTest, MethodNamedLikeThis)
{
  const char* src =
    "class C\n"
    "  fun tHis() => None";

  const char* errs[] =
    {"can't use the name 'tHis', which differs from 'this' only by case", NULL};
  DO(test_expected_errors(src, "scope", errs));
}

TEST_F(ScopeTest, TypeNamedThis)
{
  // A type name isn't a case variant of the receiver.
  const char* src =
    "class This";

  DO(test_compile(src, "scope"));
}

TEST_F(ScopeTest, NamesThatOnlyPartlyMatchThis)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let thisx: U8 = 0\n"
    "    let thi: U8 = 0";

  DO(test_compile(src, "scope"));
}

TEST_F(ScopeTest, PrivateFieldNamedLikeThis)
{
  // A private name keeps its underscore, so it doesn't match this.
  const char* src =
    "class C\n"
    "  let _tHis: U8 = 0";

  DO(test_compile(src, "scope"));
}

TEST_F(ScopeTest, PackageAliasNamedLikeThis)
{
  add_module("other", "primitive P");

  const char* src =
    "use tHis = \"other\"\n"
    "class C";

  const char* errs[] =
    {"can't use the name 'tHis', which differs from 'this' only by case", NULL};
  DO(test_expected_errors(src, "scope", errs));
}

TEST_F(ScopeTest, TraitConstructorWithBodyInLibRejected)
{
  add_module("lib",
    "trait Foo\n"
    "  new create() =>\n"
    "    _Helper.name()\n"
    "  fun make(): String => _Helper.name()\n"
    "primitive _Helper\n"
    "  fun name(): String => \"lib._Helper\"\n");

  const char* src =
    "use l = \"lib\"\n"
    "actor Main\n"
    "  new create(env: Env) => Bar.make()\n"
    "class Bar is l.Foo\n";

  const char* errs[] = {
    "trait constructor cannot specify body",
    "can't load module 'lib'",
    NULL
  };
  DO(test_expected_errors(src, "scope", errs));
  DO(check_error_source(0, 3, "_Helper.name()"));
  DO(check_error_source(1, 1, "use l = \"lib\""));
}
