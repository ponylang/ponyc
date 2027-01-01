#include <gtest/gtest.h>
#include "util.h"


#define TEST_COMPILE(src, pass) DO(test_compile(src, pass))
#define TEST_ERROR(src) DO(test_error(src, "syntax"))

class AnnotationsTest : public PassTest
{};

TEST_F(AnnotationsTest, UnterminatedAnnotationError)
{
  const char* src =
    "class \\a C";

  TEST_ERROR(src);
}

TEST_F(AnnotationsTest, InvalidAnnotationError)
{
  const char* src =
    "class \\0a\\ C";

  TEST_ERROR(src);
}

TEST_F(AnnotationsTest, AnnotationsArePresent)
{
  const char* src =
    "class \\a, b\\ C";

  TEST_COMPILE(src, "scope");

  ast_t* ast = lookup_type("C");

  ast = ast_annotation(ast);

  ASSERT_TRUE((ast != NULL) && (ast_id(ast) == TK_ANNOTATION));
  ast = ast_child(ast);

  ASSERT_TRUE((ast != NULL) && (ast_id(ast) == TK_ID) &&
    (ast_name(ast) == stringtab(opt.strtab, "a")));
  ast = ast_sibling(ast);

  ASSERT_TRUE((ast != NULL) && (ast_id(ast) == TK_ID) &&
    (ast_name(ast) == stringtab(opt.strtab, "b")));
}

TEST_F(AnnotationsTest, AnnotateSugar)
{
  const char* src =
    "class C\n"
    "  fun test_for() =>\n"
    "    for \\a\\ i in x do\n"
    "      None\n"
    "    else \\b\\ \n"
    "      None\n"
    "    end\n"

    "  fun test_with() =>\n"
    "    with \\a\\ x = 42 do\n"
    "      None\n"
    "    end\n"

    "  fun test_for_multi() =>\n"
    "    for \\a\\ (i, j) in (x, y) do\n"
    "      None\n"
    "    else \\b\\ \n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src, "scope");

  ast_t* c_type = lookup_type("C");

  // Get the sugared `while` node.
  ast_t* ast = lookup_in(c_type, "test_for");
  ast = ast_childidx(ast_child(ast_childidx(ast, 7)), 1);

  ASSERT_TRUE(ast_has_annotation(ast, "a", opt.strtab));
  ASSERT_FALSE(ast_has_annotation(ast, "b", opt.strtab));
  ASSERT_TRUE(ast_has_annotation(ast_childidx(ast, 2), "b", opt.strtab));

  // Get the sugared `with` node.
  ast = lookup_in(c_type, "test_with");
  ast = ast_childidx(ast_child(ast_childidx(ast, 7)), 1);

  ASSERT_TRUE(ast_has_annotation(ast, "a", opt.strtab));
  ASSERT_FALSE(ast_has_annotation(ast, "b", opt.strtab));

  // Get the sugared multi-iterator `while` node.
  ast = lookup_in(c_type, "test_for_multi");
  ast = ast_childidx(ast_child(ast_childidx(ast, 7)), 2);

  ASSERT_EQ(TK_WHILE, ast_id(ast));
  ASSERT_TRUE(ast_has_annotation(ast, "a", opt.strtab));
  ASSERT_FALSE(ast_has_annotation(ast, "b", opt.strtab));
  ASSERT_TRUE(ast_has_annotation(ast_childidx(ast, 2), "b", opt.strtab));
}

TEST_F(AnnotationsTest, AnnotateLambda)
{
  const char* src =
    "class C\n"
    "  fun apply() =>\n"
    "    {\\a\\() => None }";

  TEST_COMPILE(src, "expr");

  // Get the type of the lambda.
  ast_t* ast = lookup_type("$1$0");

  ASSERT_FALSE(ast_has_annotation(ast, "a", opt.strtab));
  ast = lookup_in(ast, "apply");

  ASSERT_TRUE(ast_has_annotation(ast, "a", opt.strtab));
}

TEST_F(AnnotationsTest, AnnotateObjectLiteral)
{
  const char* src =
    "class C\n"
    "  fun apply() =>\n"
    "    object \\a\\ end";

  TEST_COMPILE(src, "expr");

  // Get the type of the object literal.
  ast_t* ast = lookup_type("$1$0");

  ASSERT_TRUE(ast_has_annotation(ast, "a", opt.strtab));
}

TEST_F(AnnotationsTest, AnnotatedLambdaWithUntypedParam)
{
  const char* src =
    "class C\n"
    "  fun apply() =>\n"
    "    let f = {\\a\\(x) => None}\n";

  const char* errs[] = {
    "a lambda parameter must specify a type or be inferable from context",
    NULL
  };

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AnnotationsTest, AnnotatedLambdaWithBadDefaultArgInAntecedent)
{
  const char* src =
    "class C\n"
    "  fun apply(f: F) => f({\\a\\(a) => a})\n"
    "\n"
    "class F\n"
    "  fun apply(g: {(U8): U8} val, x: U8 = \"str\"): None => None\n";

  const char* errs[] = {
    "default argument is not a subtype of the parameter type",
    NULL
  };

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AnnotationsTest, AnnotatedLambdaWithBadCapture)
{
  const char* src =
    "class C\n"
    "  fun apply(x: U8) =>\n"
    "    {\\a\\()(y = x.nope()) => None}\n";

  const char* errs[] = {
    "couldn't find 'nope' in 'U8'",
    NULL
  };

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AnnotationsTest, AnnotatedObjectLiteralBreakingAConstraint)
{
  const char* src =
    "class val Inc[B: (U8 | None)]\n"
    "  new val create(b: B) => None\n"
    "\n"
    "trait T[B: (U8 | U16)]\n"
    "  fun make(b: B): USize =>\n"
    "    iftype B <: U8 then\n"
    "      let o = object \\a\\\n"
    "        let _i: Inc[B] = Inc[B](b)\n"
    "        fun apply(): USize => 1\n"
    "      end\n"
    "      o()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "\n"
    "class C is T[U8]\n"
    "  new create() => None\n";

  const char* errs[] = {
    "type argument is outside its constraint",
    NULL
  };

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(AnnotationsTest, ConsumedAnnotationMovesToAnotherNode)
{
  ast_t* from = ast_blank(TK_FOR);
  ast_t* to = ast_blank(TK_WHILE);
  ast_t* type = ast_blank(TK_NOMINAL);
  ast_t* annotation = ast_blank(TK_ANNOTATION);

  ast_append(annotation, ast_from_string(annotation, "a", opt.strtab));
  ast_settype(from, type);
  ast_setannotation(from, annotation);
  ASSERT_EQ(from, ast_parent(annotation));

  ASSERT_EQ(annotation, ast_consumeannotation(from));
  ASSERT_EQ((ast_t*)NULL, ast_annotation(from));
  ASSERT_EQ(type, ast_type(from));
  ASSERT_EQ((ast_t*)NULL, ast_parent(annotation));

  ast_setannotation(to, annotation);
  ASSERT_EQ(annotation, ast_annotation(to));
  ASSERT_EQ(to, ast_parent(annotation));
  ASSERT_TRUE(ast_has_annotation(to, "a", opt.strtab));

  ast_free(from);
  ast_free(to);
}

// ast_free frees a node's type but not the type's siblings, so copied siblings
// would leak.
TEST_F(AnnotationsTest, CopiedTypeHasNoSiblings)
{
  ast_t* param = ast_blank(TK_PARAM);
  ast_t* type = ast_blank(TK_NOMINAL);
  ast_append(type, ast_blank(TK_ID));
  ast_append(param, type);
  ast_append(param, ast_blank(TK_SEQ));

  ast_settype(param, type);

  ast_t* copy = ast_type(param);
  ASSERT_NE(type, copy);
  ASSERT_EQ(TK_NOMINAL, ast_id(copy));
  ASSERT_EQ((size_t)1, ast_childcount(copy));
  ASSERT_EQ(param, ast_parent(copy));
  ASSERT_EQ((ast_t*)NULL, ast_sibling(copy));

  ast_free(param);
}

TEST_F(AnnotationsTest, CopiedAnnotationHasNoSiblings)
{
  ast_t* owner = ast_blank(TK_SEQ);
  ast_t* annotation = ast_blank(TK_ANNOTATION);
  ast_append(annotation, ast_blank(TK_ID));
  ast_append(owner, annotation);
  ast_append(owner, ast_blank(TK_SEQ));

  ast_setannotation(owner, annotation);

  ast_t* copy = ast_annotation(owner);
  ASSERT_NE(annotation, copy);
  ASSERT_EQ(TK_ANNOTATION, ast_id(copy));
  ASSERT_EQ((size_t)1, ast_childcount(copy));
  ASSERT_EQ(owner, ast_parent(copy));
  ASSERT_EQ((ast_t*)NULL, ast_sibling(copy));

  ast_free(owner);
}

TEST_F(AnnotationsTest, ConsumeMissingAnnotation)
{
  ast_t* ast = ast_blank(TK_FOR);

  ASSERT_EQ((ast_t*)NULL, ast_consumeannotation(ast));

  ast_free(ast);
}

TEST_F(AnnotationsTest, InternalAnnotation)
{
  const char* src =
    "actor \\ponyint\\ A\n";

  TEST_ERROR(src);
}

TEST_F(AnnotationsTest, StandardAnnotationLocationBad)
{
  const char* src =
    "class \\packed, exhaustive, by_value\\ Foo\n"
    "  fun foo() =>\n"
    "    try \\likely\\ bar else None end\n"
    "    repeat \\unlikely\\ None until bar end";

  const char* errs[] = {
    "a 'packed' annotation can only appear on a struct declaration",
    "an 'exhaustive' annotation can only appear on a match expression",
    "a 'by_value' annotation can only appear on a parameter or return "
      "type of an FFI declaration",
    "a 'likely' annotation can only appear on the condition of an if, while, "
      "or until, or on the case of a match",
    "a 'unlikely' annotation can only appear on the condition of an if, while, "
      "or until, or on the case of a match",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, InlineOnBehavior)
{
  const char* src =
    "actor A\n"
    "  be \\inline\\ foo() => None";

  const char* errs[] = {
    "an 'inline' annotation can only appear on a fun declaration",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, InlineOnConstructor)
{
  const char* src =
    "class C\n"
    "  new \\inline\\ create() => None";

  const char* errs[] = {
    "an 'inline' annotation can only appear on a fun declaration",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, NoinlineOnConstructor)
{
  const char* src =
    "class C\n"
    "  new \\noinline\\ create() => None";

  const char* errs[] = {
    "a 'noinline' annotation can only appear on a fun declaration",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, NoinlineOnBehavior)
{
  const char* src =
    "actor A\n"
    "  be \\noinline\\ foo() => None";

  const char* errs[] = {
    "a 'noinline' annotation can only appear on a fun declaration",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, NoinlineWithArgument)
{
  const char* src =
    "class C\n"
    "  fun \\noinline(42)\\ foo(): U64 => 42";

  const char* errs[] = {
    "annotation 'noinline' does not accept an argument",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, InlineArgumentTooLarge)
{
  const char* src =
    "class C\n"
    "  fun \\inline(18446744073709551616)\\ foo(): U64 => 42";

  const char* errs[] = {
    "'inline' argument is too large",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, DuplicateInline)
{
  const char* src =
    "class C\n"
    "  fun \\inline, inline(500)\\ foo(): U64 => 42";

  const char* errs[] = {
    "duplicate 'inline' annotations on the same method",
    "duplicate 'inline' annotations on the same method",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, InlineAndNoinlineConflict)
{
  const char* src =
    "class C\n"
    "  fun \\inline, noinline\\ foo(): U64 => 42";

  const char* errs[] = {
    "'inline' and 'noinline' cannot both appear on the same method",
    "'inline' and 'noinline' cannot both appear on the same method",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, InlineZeroArgument)
{
  const char* src =
    "class C\n"
    "  fun \\inline(0)\\ foo(): U64 => 42";

  const char* errs[] = {
    "'inline' argument must be a positive integer",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, NonInlineAnnotationWithArgument)
{
  const char* src =
    "actor \\nodoc(42)\\ A";

  const char* errs[] = {
    "annotation 'nodoc' does not accept an argument",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, AnnotationWithValue)
{
  const char* src =
    "class C\n"
    "  fun \\inline(500)\\ foo(): U64 => 42";

  TEST_COMPILE(src, "scope");

  ast_t* c_type = lookup_type("C");
  ast_t* ast = lookup_in(c_type, "foo");

  lexint_t* value = NULL;
  ASSERT_TRUE(ast_annotation_value(ast, "inline", opt.strtab, &value));
  ASSERT_TRUE(value != NULL);
  ASSERT_EQ(value->low, (uint64_t)500);

  ASSERT_FALSE(ast_annotation_value(ast, "noinline", opt.strtab, &value));
}

TEST_F(AnnotationsTest, InlineWithoutValue)
{
  const char* src =
    "class C\n"
    "  fun \\inline\\ foo(): U64 => 42";

  TEST_COMPILE(src, "scope");

  ast_t* c_type = lookup_type("C");
  ast_t* ast = lookup_in(c_type, "foo");

  lexint_t* value = NULL;
  ASSERT_TRUE(ast_annotation_value(ast, "inline", opt.strtab, &value));
  ASSERT_TRUE(value == NULL);
}

TEST_F(AnnotationsTest, MutationSelectorPlacements)
{
  const char* src =
    "class \\mutate_only(aor, bor, ror, sor, uoi, cr, rvr, vcr, amr)\\ C\n"
    "  new \\mutate_except(rvr)\\ create() => None\n"
    "  fun \\inline(10), mutate_only(aor, ror, aor)\\ check() => None\n"
    "actor \\mutate_only(aor, vcr)\\ A\n"
    "  be \\mutate_only(vcr)\\ send() => None\n"
    "trait T\n"
    "  fun \\mutate_except(cr)\\ defaulted() => None\n"
    "interface I\n"
    "  fun \\mutate_only(aor)\\ defaulted() => None\n"
    "struct \\nomutate, nomutate\\ S\n"
    "struct \\mutate_except(vcr)\\ Selected\n"
    "trait Bodiless\n"
    "  fun \\mutate_only(aor)\\ f(x: U64 = U64(5) + 1): U64\n"
    "  be \\mutate_except(cr)\\ b(x: U64 = U64(5) + 1)\n"
    "  new \\mutate_only(aor, uoi)\\ create(x: U64 = U64(5) + 1)\n"
    "  fun \\nomutate\\ g(x: U64 = U64(5) + 1): U64\n"
    "interface IBodiless\n"
    "  fun \\mutate_except(aor)\\ f(x: U64 = U64(5) + 1): U64\n"
    "  be \\mutate_only(uoi)\\ b(x: U64 = U64(5) + 1)\n"
    "  new \\mutate_except(aor)\\ create(x: U64 = U64(5) + 1)\n";

  TEST_COMPILE(src, "traits");

  ast_t* method = lookup_in(lookup_type("C"), "check");
  lexint_t* value = nullptr;
  ASSERT_TRUE(ast_annotation_value(method, "inline", opt.strtab, &value));
  EXPECT_EQ(value->low, 10u);
}

TEST_F(AnnotationsTest, MutationSelectorArgumentAndPlacementErrors)
{
  const char* src =
    "class \\mutate_only\\ Missing\n"
    "class \\mutate_only(10)\\ Numeric\n"
    "class \\mutate_except(aor, unknown)\\ Unknown\n"
    "class \\mutate_except(aor), nomutate\\ Conflicting\n"
    "class \\nomutate, mutate_only(aor)\\ AlsoConflicting\n"
    "class \\mutate_only(aor), mutate_only(ror)\\ Duplicate\n"
    "class \\custom(aor)\\ Custom\n"
    "  fun \\inline(aor)\\ inline_id() => None\n"
    "trait \\mutate_only(aor)\\ T\n"
    "  fun \\mutate_except(aor)\\ signature()\n"
    "  fun invalid() => if \\mutate_only(aor)\\ true then None end\n"
    "interface \\mutate_except(aor)\\ I\n"
    "primitive P\n"
    "  fun obj(): Any => object \\mutate_only(aor)\\ end\n";

  const char* errs[] = {
    "'mutate_only' requires a list of mutation categories",
    "'mutate_only' requires a list of mutation categories",
    "unknown mutation category 'unknown'",
    "'mutate_except' cannot appear with another mutation annotation",
    "'mutate_only' cannot appear with another mutation annotation",
    "'mutate_only' cannot appear with another mutation annotation",
    "'mutate_only' cannot appear with another mutation annotation",
    "annotation 'custom' does not accept an argument",
    "'inline' annotation argument must be an integer",
    "'mutate_only' can only appear on a concrete type or a method",
    "'mutate_only' can only appear on a concrete type or a method",
    "'mutate_except' can only appear on a concrete type or a method",
    "'mutate_only' can only appear on a concrete type or a method",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, MutationSelectorValidatesBodilessSignatures)
{
  const char* src =
    "trait T\n"
    "  fun \\mutate_only\\ a()\n"
    "  fun \\mutate_except(aor, unknown)\\ b()\n"
    "  be \\mutate_only(aor), nomutate\\ c()\n"
    "interface I\n"
    "  new \\nomutate, mutate_except(cr)\\ d()\n";

  const char* errs[] = {
    "'mutate_only' requires a list of mutation categories",
    "unknown mutation category 'unknown'",
    "'mutate_only' cannot appear with another mutation annotation",
    "'mutate_except' cannot appear with another mutation annotation",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(AnnotationsTest, MutationSelectorOnConcreteMethodWithoutBody)
{
  const char* src =
    "class C\n"
    "  fun \\mutate_only(aor)\\ f(): None\n";

  const char* errs[] = {"class function must specify body", NULL};

  DO(test_expected_errors(src, "syntax", errs));
}

// A type's mutation limit doesn't apply to a selector on a method without a
// body in a trait that the type provides.
TEST_F(AnnotationsTest, MutationSelectorOnBodilessSignatureIgnoresTypeLimit)
{
  const char* src =
    "trait Sig\n"
    "  fun \\mutate_only(aor)\\ check(x: U64 = U64(5) + 1): Bool\n"
    "primitive \\mutate_only(ror)\\ Local is Sig\n"
    "  fun check(x: U64 = U64(5) + 1): Bool => (x + 1) > 5\n";

  TEST_COMPILE(src, "traits");
}

TEST_F(AnnotationsTest, MutationSelectorRejectsEmptyList)
{
  const char* errs[] = {"expected annotation argument after (", NULL};
  DO(test_expected_errors("class \\mutate_only()\\ C\n", "syntax", errs));
}

TEST_F(AnnotationsTest, MutationSelectorRejectsTrailingComma)
{
  const char* errs[] = {"expected annotation argument after ,", NULL};
  DO(test_expected_errors("class \\mutate_except(aor,)\\ C\n", "syntax", errs));
}

TEST_F(AnnotationsTest, MutationSelectorChecksUnusedMethodsAndDefaults)
{
  const char* src =
    "trait Default\n"
    "  fun \\mutate_only(aor, ror)\\ check(x: U64): Bool => (x + 1) > 0\n"
    "primitive \\mutate_except(ror)\\ Inherits is Default\n"
    "primitive \\mutate_only(aor)\\ Group[A: Any val]\n"
    "  fun check(x: U64): Bool => (x + 1) > 0\n"
    "  fun \\mutate_only(ror)\\ check(x: U64): Bool iftype A <: U8 => x > 0\n";

  const char* errs[] = {
    "type 'Inherits' excludes mutation category 'ror'",
    "type 'Group' excludes mutation category 'ror'",
    NULL
  };
  const char* limit[] = {
    "the type's mutation categories are limited here",
    NULL
  };
  const char** frames[] = {limit, limit, NULL};

  ASSERT_FALSE(opt.mutate);
  DO(test_expected_error_frames(src, "traits", errs, frames));

  errormsg_t* inherited = errors_get_first(opt.check.errors);
  EXPECT_EQ(inherited->line, 2u);
  EXPECT_EQ(inherited->frame->line, 3u);
  EXPECT_EQ(inherited->next->line, 6u);
  EXPECT_EQ(inherited->next->frame->line, 4u);
}

TEST_F(AnnotationsTest, MutationSelectorConflictIgnoresCliMask)
{
  const char* src =
    "primitive \\mutate_except(ror)\\ P\n"
    "  fun \\mutate_only(ror)\\ check(x: U64): Bool => x > 0\n"
    "trait Default\n"
    "  fun \\mutate_only(ror, ror, cr)\\ check(x: U64): Bool => x > 0\n"
    "primitive \\mutate_only(aor)\\ Mixed is Default\n";

  const char* errs[] = {
    "type 'P' excludes mutation category 'ror'",
    "type 'Mixed' excludes mutation category 'ror'",
    "type 'Mixed' excludes mutation category 'cr'",
    NULL
  };
  const char* limit[] = {
    "the type's mutation categories are limited here",
    NULL
  };
  const char** frames[] = {limit, limit, limit, NULL};

  opt.mutate = true;
  opt.mutate_operators = MUTATE_OP_AOR;
  DO(test_expected_error_frames(src, "traits", errs, frames));
}

TEST_F(AnnotationsTest, AnnotateTypesAndMethods)
{
  const char* const cases[] = {
    "actor \\a, b\\ A\n"
    "class \\a, b\\ C\n"
    "primitive \\a, b\\ P\n"
    "struct \\a, b\\ S\n"
    "interface \\a, b\\ I\n"
    "trait \\a, b\\ T\n",

    "actor A\n"
    "  new \\a, b\\ create() => None\n"
    "  be \\a, b\\ b() => None\n"
    "  fun \\a, b\\ f() => None\n",
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src, "verify");
  }
}

TEST_F(AnnotationsTest, CompoundExpressionsAndStandardLocations)
{
  const char* const cases[] = {
    "class C\n"
    "  fun apply() =>\n"
    "    let foo = true\n"
    "    let bar = true\n"
    "    let x = true\n"
    "    if \\a, b\\ foo then\n"
    "      None\n"
    "    elseif \\a, b\\ bar then\n"
    "      None\n"
    "    else \\a, b\\\n"
    "      None\n"
    "    end\n"
    "    ifdef \\a, b\\ \"foo\" then\n"
    "      None\n"
    "    elseif \\a, b\\ \"bar\" then\n"
    "      None\n"
    "    else \\a, b\\\n"
    "      None\n"
    "    end\n"
    "    while \\a, b\\ foo do\n"
    "      None\n"
    "    else \\a, b\\\n"
    "      None\n"
    "    end\n"
    "    repeat \\a, b\\\n"
    "      if bar then continue end\n"
    "    until \\a, b\\ foo else \\a, b\\\n"
    "      None\n"
    "    end\n"
    "    match \\a, b\\ x\n"
    "    | \\a, b\\ foo => None\n"
    "    else \\a, b\\\n"
    "      None\n"
    "    end\n"
    "    try \\a, b\\\n"
    "      error\n"
    "    else \\a, b\\\n"
    "      None\n"
    "    then \\a, b\\\n"
    "      None\n"
    "    end\n"
    "    recover \\a, b\\ foo end\n",

    "struct \\packed\\ Foo\n"
    "  fun foo() =>\n"
    "    let bar = true\n"
    "    if \\likely\\ bar then None end\n"
    "    while \\unlikely\\ bar do None end\n"
    "    repeat None until \\likely\\ bar end\n"
    "    match bar | \\unlikely\\ bar => None end\n",
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src, "verify");
  }
}
