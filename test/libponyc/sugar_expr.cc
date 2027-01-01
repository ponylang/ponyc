#include <gtest/gtest.h>
#include <platform.h>
#include <string>
#include <vector>

#include "util.h"
#include "../libponyc/expr/lambda.h"
#include "../libponyc/expr/operator.h"
#include "../libponyc/type/alias.h"


// Tests for sugar that is applied during the expr pass

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))
#define TEST_EQUIV(src, expect) DO(test_equiv(src, "expr", expect, "expr"))
#define TEST_AS_EQUIV(src, expect) DO(test_as_equiv(src, expect))
#define TEST_PARTIAL_EQUIV(src, expect) DO(test_partial_equiv(src, expect))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class SugarExprTest : public PassTest
{
protected:
  // Partial application evaluates its receiver and supplied arguments in the
  // caller's scope and invokes the anonymous class's constructor directly,
  // whereas a user-written lambda lowers its captures through sequential
  // LITERAL_FIELDS_ANNOTATION scopes. Compare the generated anonymous classes
  // and verify the call site passes the same callee and arguments directly.
  //
  // The source can't say that a lambda passes an omitted argument on. So a
  // default argument in expect_src only says that the call can omit it.
  void test_partial_equiv(const char* actual_src, const char* expect_src)
  {
    struct AstGuard
    {
      ast_t* ast;
      ~AstGuard() { ast_free(ast); }
    };

    DO(test_compile(expect_src, "expr"));
    AstGuard expect_guard{program};
    size_t expect_file_count = ast_childcount(file);
    ast_t* expect_anon = ast_childlast(file);
    ast_t* expect_apply = lookup_in(expect_anon, "apply");
    ASSERT_NE((void*)NULL, expect_apply);

    for(ast_t* param = ast_child(ast_childidx(expect_apply, 3)); param != NULL;
      param = ast_sibling(param))
    {
      ast_t* def_arg = ast_childidx(param, 2);
      ast_t* value = ast_child(def_arg);

      if(value == NULL)
        continue;

      ast_replace(&value, ast_from(value, TK_OMITTEDARG));
      ast_t* type = consume_type(ast_childidx(param, 1), TK_NONE, false, NULL,
        &opt);
      ASSERT_NE((void*)NULL, type);
      ast_settype(def_arg, type);
    }

    ast_t* expect_f = lookup_member("Foo", "f");
    ASSERT_NE((void*)NULL, expect_f);
    ast_t* expect_body = ast_childidx(expect_f, 7);
    ASSERT_EQ(TK_SEQ, ast_id(expect_body));
    program = NULL;
    module = NULL;
    file = NULL;

    std::vector<ast_t*> expect_inits;
    ast_t* last_tmp_decl = NULL;
    ast_t* cursor = ast_child(expect_body);
    while((cursor != NULL) && (ast_id(cursor) == TK_SEQ) &&
      ast_has_annotation(cursor, LITERAL_FIELDS_ANNOTATION, opt.strtab))
    {
      ast_t* next_cursor = NULL;
      for(ast_t* stmt = ast_child(cursor); stmt != NULL;
        stmt = ast_sibling(stmt))
      {
        if(ast_id(stmt) == TK_ASSIGN)
        {
          AST_GET_CHILDREN(stmt, lhs, rhs);
          bool is_field_binding = (last_tmp_decl != NULL) &&
            (ast_id(rhs) == TK_CONSUME) &&
            (ast_data(ast_sibling(ast_child(rhs))) == last_tmp_decl);
          if(is_field_binding)
          {
            last_tmp_decl = NULL;
          }
          else
          {
            last_tmp_decl = lhs;
            expect_inits.push_back(rhs);
          }
        }
        else
        {
          next_cursor = stmt;
        }
      }
      cursor = next_cursor;
    }
    ASSERT_NE((void*)NULL, cursor);
    ASSERT_EQ(TK_CALL, ast_id(cursor));
    ast_t* expect_call = cursor;

    DO(test_compile(actual_src, "expr"));
    ASSERT_EQ(expect_file_count, ast_childcount(file));
    ast_t* actual_anon = ast_childlast(file);
    DO(check_ast_same(expect_anon, actual_anon, true));

    ast_t* f = lookup_member("Foo", "f");
    ASSERT_NE((void*)NULL, f);
    ast_t* body = ast_childidx(f, 7);
    ASSERT_EQ(TK_SEQ, ast_id(body));
    ASSERT_EQ(ast_childcount(expect_body), ast_childcount(body));
    ast_t* actual_call = ast_child(body);
    ASSERT_NE((void*)NULL, actual_call);
    ASSERT_EQ(TK_CALL, ast_id(actual_call));
    ast_t* expect_sib = ast_sibling(ast_child(expect_body));
    ast_t* actual_sib = ast_sibling(actual_call);
    while((expect_sib != NULL) && (actual_sib != NULL))
    {
      DO(check_ast_same(expect_sib, actual_sib));
      expect_sib = ast_sibling(expect_sib);
      actual_sib = ast_sibling(actual_sib);
    }
    ASSERT_EQ((void*)NULL, expect_sib);
    ASSERT_EQ((void*)NULL, actual_sib);

    DO(check_ast_same(ast_child(expect_call), ast_child(actual_call), true));
    DO(check_ast_same(ast_childidx(expect_call, 2),
      ast_childidx(actual_call, 2)));
    DO(check_ast_same(ast_childidx(expect_call, 3),
      ast_childidx(actual_call, 3)));

    ast_t* actual_args = ast_childidx(actual_call, 1);
    ASSERT_EQ(TK_POSITIONALARGS, ast_id(actual_args));
    ASSERT_EQ(expect_inits.size(), ast_childcount(actual_args));

    ast_t* actual_arg = ast_child(actual_args);
    for(size_t i = 0; i < expect_inits.size(); i++)
    {
      ast_t* exp_rhs = expect_inits[i];
      ast_t* act_rhs = actual_arg;
      while((ast_id(exp_rhs) == TK_SEQ) && (ast_childcount(exp_rhs) == 1))
        exp_rhs = ast_child(exp_rhs);
      while((ast_id(act_rhs) == TK_SEQ) && (ast_childcount(act_rhs) == 1))
        act_rhs = ast_child(act_rhs);
      DO(check_ast_same(exp_rhs, act_rhs));
      actual_arg = ast_sibling(actual_arg);
    }
  }

  // __loc makes an anonymous primitive with the methods of the object literal
  // in expect_src, and no eq or ne. Compare those methods and Foo.bar, which
  // holds the location.
  void test_location_equiv(const char* actual_src, const char* expect_src)
  {
    struct AstGuard
    {
      ast_t* ast;
      ~AstGuard() { ast_free(ast); }
    };

    DO(test_compile(expect_src, "expr"));
    AstGuard expect_guard{program};
    ast_t* expect_anon = ast_childlast(file);
    ast_t* expect_bar = lookup_member("Foo", "bar");
    ASSERT_NE((void*)NULL, expect_bar);
    program = NULL;
    module = NULL;
    file = NULL;

    DO(test_compile(actual_src, "expr"));
    ast_t* actual_anon = ast_childlast(file);
    ASSERT_EQ(TK_PRIMITIVE, ast_id(expect_anon));
    ASSERT_EQ(TK_PRIMITIVE, ast_id(actual_anon));

    const char* methods[] =
      {"file", "type_name", "method_name", "line", "pos"};

    for(const char* name : methods)
    {
      SCOPED_TRACE(name);
      ast_t* expect_method = lookup_in(expect_anon, name);
      ast_t* actual_method = lookup_in(actual_anon, name);
      ASSERT_NE((void*)NULL, expect_method);
      ASSERT_NE((void*)NULL, actual_method);
      DO(check_ast_same(expect_method, actual_method));
    }

    for(const char* name : {"eq", "ne"})
    {
      SCOPED_TRACE(name);
      ASSERT_NE((void*)NULL, lookup_in(expect_anon, name));
      ASSERT_EQ((void*)NULL, lookup_in(actual_anon, name));
    }

    ast_t* actual_bar = lookup_member("Foo", "bar");
    ASSERT_NE((void*)NULL, actual_bar);
    DO(check_ast_same(expect_bar, actual_bar, true));
  }

  // Pony source has no syntax for SYNTHETIC_AS_MOVE_ANNOTATION, so
  // `expect_src` uses plain `consume`, which adds `^` that `as` does not.
  // Requires a single `as` cast to non-ephemeral TK_NOMINAL targets.
  void test_as_equiv(const char* actual_src, const char* expect_src)
  {
    struct AstGuard
    {
      ast_t* ast;
      ~AstGuard() { ast_free(ast); }
    };

    DO(test_compile(expect_src, "expr"));
    AstGuard expect_guard{program};
    ast_t* expect_module = ast_child(expect_guard.ast);
    program = NULL;
    module = NULL;
    file = NULL;

    DO(test_compile(actual_src, "expr"));

    size_t match_count = 0;
    size_t move_count = 0;

    auto verify_moves = [&](ast_t* node, auto&& self) -> void
    {
      if(node == NULL)
        return;

      if(ast_id(node) == TK_CONSUME)
      {
        ASSERT_TRUE(ast_has_annotation(node, SYNTHETIC_AS_MOVE_ANNOTATION,
          opt.strtab));
        AST_GET_CHILDREN(node, cap, term);
        ASSERT_EQ(TK_NONE, ast_id(cap));
        ASSERT_EQ(TK_LETREF, ast_id(term));
        DO(check_ast_same(ast_type(term), ast_type(node)));
        move_count++;
        return;
      }

      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
      {
        self(child, self);
        if(HasFatalFailure())
          return;
      }
    };

    auto visit_matches = [&](ast_t* node, auto&& self) -> void
    {
      if(node == NULL)
        return;

      if((ast_id(node) == TK_MATCH) &&
        ast_has_annotation(node, SYNTHETIC_AS_MATCH_ANNOTATION, opt.strtab))
      {
        match_count++;
        AST_GET_CHILDREN(node, match_expr, cases, else_expr);
        (void)match_expr;
        ASSERT_EQ(TK_CASES, ast_id(cases));
        ASSERT_EQ(TK_SEQ, ast_id(else_expr));
        ast_t* err_node = ast_child(else_expr);
        ASSERT_NE((void*)NULL, err_node);
        ASSERT_EQ(TK_ERROR, ast_id(err_node));
        ASSERT_TRUE(ast_has_annotation(err_node, SYNTHETIC_AS_ERROR_ANNOTATION,
          opt.strtab));

        ast_t* the_case = ast_child(cases);
        ASSERT_NE((void*)NULL, the_case);
        ast_t* body = ast_childidx(the_case, 2);
        verify_moves(body, verify_moves);
        if(HasFatalFailure())
          return;
      }

      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
      {
        self(child, self);
        if(HasFatalFailure())
          return;
      }
    };

    auto strip_eph_in_type = [&](ast_t* type, auto&& self) -> void
    {
      if(type == NULL)
        return;

      if(ast_id(type) == TK_NOMINAL)
      {
        AST_GET_CHILDREN(type, pkg, id, typeargs, cap, eph);
        (void)pkg;
        (void)id;
        (void)typeargs;
        (void)cap;
        if((eph != NULL) && (ast_id(eph) == TK_EPHEMERAL))
          ast_setid(eph, TK_NONE);
        return;
      }

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        self(child, self);
    };

    auto normalize_expect_match = [&](ast_t* node, auto&& self) -> void
    {
      if(node == NULL)
        return;

      if(ast_id(node) == TK_MATCH)
      {
        strip_eph_in_type(ast_type(node), strip_eph_in_type);
        ast_t* parent = ast_parent(node);
        if((parent != NULL) && (ast_id(parent) == TK_SEQ))
          strip_eph_in_type(ast_type(parent), strip_eph_in_type);

        ast_t* cases = ast_childidx(node, 1);
        strip_eph_in_type(ast_type(cases), strip_eph_in_type);

        ast_t* the_case = ast_child(cases);
        if(the_case != NULL)
        {
          ast_t* body = ast_childidx(the_case, 2);
          auto strip_body = [&](ast_t* n, auto&& rec) -> void
          {
            if(n == NULL)
              return;
            strip_eph_in_type(ast_type(n), strip_eph_in_type);
            for(ast_t* c = ast_child(n); c != NULL; c = ast_sibling(c))
              rec(c, rec);
          };
          strip_body(body, strip_body);
        }
      }

      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
        self(child, self);
    };

    visit_matches(module, visit_matches);
    if(HasFatalFailure())
      return;

    ASSERT_EQ((size_t)1, match_count);
    ASSERT_GT(move_count, (size_t)0);
    normalize_expect_match(expect_module, normalize_expect_match);
    DO(check_ast_same(expect_module, module));
  }
};


// Partial application

TEST_F(SugarExprTest, PartialMinimal)
{
  const char* short_form =
    "trait T\n"
    "  fun f()\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    x~f()";

  const char* full_form =
    "trait T\n"
    "  fun f()\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    {box()($1 = x) => $1.f() }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialReceiverCapability)
{
  const char* short_form =
    "trait T\n"
    "  fun ref f()\n"

    "class Foo\n"
    "  fun f(x: T ref) =>\n"
    "    x~f()";

  const char* full_form =
    "trait T\n"
    "  fun ref f()\n"

    "class Foo\n"
    "  fun f(x: T ref) =>\n"
    "    {ref()($1 = x) => $1.f() }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialReceiverCapabilityFail)
{
  const char* short_form =
    "trait T\n"
    "  fun ref f()\n"

    "class Foo\n"
    "  fun f(x: T box) =>\n"
    "    x~f()";

  TEST_ERROR(short_form);
}


TEST_F(SugarExprTest, PartialMemberAccessFail)
{
  const char* short_form =
    "class Foo\n"
    "  let y: U32 = 4"
    "  fun f() =>\n"
    "    this~y";

  TEST_ERROR(short_form);
}


TEST_F(SugarExprTest, PartialTupleElementAccessFail)
{
  const char* short_form =
    "trait T\n"
    "  fun f()\n"

    "class Foo\n"
    "  fun f(x: (T, T)) =>\n"
    "    x~_1()";

  TEST_ERROR(short_form);
}


TEST_F(SugarExprTest, PartialSomeArgs)
{
  const char* short_form =
    "trait T\n"
    "  fun f(a: U32, b: U32, c: U32, d: U32)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    x~f(3 where c = 4)";

  const char* full_form =
    "trait T\n"
    "  fun f(a: U32, b: U32, c: U32, d: U32)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    {box(b: U32, d: U32)\n"
    "      ($2: U32 = (3), $3: U32 = (4), $1 = x) =>\n"
    "      $1.f($2, consume b, $3, consume d)\n"
    "    }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialAllArgs)
{
  const char* short_form =
    "trait T\n"
    "  fun f(a: U32, b: U32, c: U32, d: U32)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    x~f(1, 2, 3, 4)";

  const char* full_form =
    "trait T\n"
    "  fun f(a: U32, b: U32, c: U32, d: U32)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    {box()($2: U32 = (1), $3: U32 = (2), $4: U32 = (3),\n"
    "      $5: U32 = (4), $1 = x) =>\n"
    "      $1.f($2, $3, $4, $5)\n"
    "    }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialDefaultArgs)
{
  const char* short_form =
    "trait T\n"
    "  fun f(a: U32 = 1, b: U32 = 2, c: U32 = 3, d: U32 = 4)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    x~f(5 where c = 6)";

  const char* full_form =
    "trait T\n"
    "  fun f(a: U32 = 1, b: U32 = 2, c: U32 = 3, d: U32 = 4)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    {box(b: U32 = 2, d: U32 = 4)\n"
    "      ($2: U32 = (5), $3: U32 = (6), $1 = x) =>\n"
    "      $1.f($2, consume b, $3, consume d)\n"
    "    }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialResult)
{
  const char* short_form =
    "trait T\n"
    "  fun f(): U32\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    x~f()";

  const char* full_form =
    "trait T\n"
    "  fun f(): U32\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    {box()($1 = x): U32 => $1.f() }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialBehaviour)
{
  const char* short_form =
    "trait T\n"
    "  be f()\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    x~f()";

  const char* full_form =
    "trait T\n"
    "  be f()\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    {box()($1 = x) => $1.f() }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialRaisesError)
{
  const char* short_form =
    "trait T\n"
    "  fun f(): U32 ?\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    x~f()";

  const char* full_form =
    "trait T\n"
    "  fun f(): U32 ?\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    {box()($1 = x): U32 ? => $1.f()? }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialParameterTypeParameters)
{
  const char* short_form =
    "trait T\n"
    "  fun f(a: T box)\n"

    "class Foo[A: T #read]\n"
    "  fun f(t: T box, a: A) =>\n"
    "    t~f(a)";

  const char* full_form =
    "trait T\n"
    "  fun f(a: T box)\n"

    "class Foo[A: T #read]\n"
    "  fun f(t: T box, a: A) =>\n"
    "    {box()($2: A = (a), $1 = t) => $1.f($2) }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialReceiverTypeParameters)
{
  const char* short_form =
    "trait T\n"
    "  fun f()\n"

    "class Foo[A: T #read]\n"
    "  fun f(x: A) =>\n"
    "    x~f()";

  const char* full_form =
    "trait T\n"
    "  fun f()\n"

    "class Foo[A: T #read]\n"
    "  fun f(x: A) =>\n"
    "    {box()($1 = x) => $1.f() }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialFunctionTypeParameter)
{
  const char* short_form =
    "trait T\n"
    "  fun f[A](a: A)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    x~f[U32](3)";

  const char* full_form =
    "trait T\n"
    "  fun f[A](a: A)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    {box()($2: U32 = (3), $1 = x) => $1.f[U32]($2) }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialConstructorNoArgs)
{
  const char* src =
    "class Bar\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = Bar~create()\n"
    "    let b = mk()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorNoArgsValAnnotation)
{
  const char* src =
    "class Bar\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk: {(): Bar ref^} val = Bar~create()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorValCap)
{
  const char* src =
    "class Bar\n"
    "  new val create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = Bar~create()\n"
    "    let b = mk()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorIsoCap)
{
  const char* src =
    "class Bar\n"
    "  new iso create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = Bar~create()\n"
    "    let b = mk()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorRefCapturedArgRejectsVal)
{
  const char* src =
    "class Wrapper\n"
    "  let _data: Array[U8]\n"
    "  new create(data: Array[U8]) =>\n"
    "    _data = data\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let data: Array[U8] ref = Array[U8]\n"
    "    let mk: {(): Wrapper ref^} val = Wrapper~create(data)";

  TEST_ERROR(src);
}


TEST_F(SugarExprTest, PartialConstructorRefCapturedArg)
{
  const char* src =
    "class Wrapper\n"
    "  let _data: Array[U8]\n"
    "  new create(data: Array[U8]) =>\n"
    "    _data = data\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let data: Array[U8] ref = Array[U8]\n"
    "    let mk = Wrapper~create(data)\n"
    "    let w = mk()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorValCapturedArg)
{
  const char* src =
    "class Bar\n"
    "  let _n: U8\n"
    "  new create(n: U8) =>\n"
    "    _n = n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U8 val = 42\n"
    "    let mk: {(): Bar ref^} val = Bar~create(n)";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorGenericWithArg)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: A) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = Foo[U8]~create(1)";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorGenericKeepsTypeArg)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = Foo[U32]~create(U32(1))\n"
    "    let v: Foo[U32] ref = mk()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorGenericNoArgs)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = Foo[U8]~create()\n"
    "    let v: Foo[U8] ref = mk()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorThroughAlias)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create(a: A) => None\n"

    "type Bar is Foo[U8]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = Bar~create(U8(1))";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorTypeParam)
{
  const char* src =
    "class Foo\n"
    "  new create() => None\n"

    "class Bar[A: Foo ref]\n"
    "  fun apply() =>\n"
    "    let mk = A~create()\n"
    "    let v: A = mk()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorGenericInsideGeneric)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"

    "class Bar[B: Any val]\n"
    "  fun apply(b: B) =>\n"
    "    let mk = Foo[B]~create(b)\n"
    "    let v: Foo[B] ref = mk()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialBareGeneric)
{
  const char* src =
    "primitive P[A: Any val]\n"
    "  fun @bare_fun(): U32 => 42\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = P[U8]~bare_fun()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialBareThroughAlias)
{
  const char* src =
    "primitive P\n"
    "  fun @bare_fun(): U32 => 42\n"

    "type Q is P\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = Q~bare_fun()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialBareOnTypeParamError)
{
  const char* src =
    "interface HasBare\n"
    "  fun @bare_fun(): U32\n"

    "class Foo[A: HasBare val]\n"
    "  fun apply(x: A) =>\n"
    "    let f = x~bare_fun()";

  TEST_ERRORS_1(src, "can't partially apply a bare method of an abstract type");
}


TEST_F(SugarExprTest, PartialWhereReorderedArgsEquiv)
{
  const char* short_form =
    "trait T\n"
    "  fun f(a: U32, b: U32, c: U32, d: U32)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    x~f(where c = 4, a = 3)";

  const char* full_form =
    "trait T\n"
    "  fun f(a: U32, b: U32, c: U32, d: U32)\n"

    "class Foo\n"
    "  fun f(x: T) =>\n"
    "    {box(b: U32, d: U32)\n"
    "      ($3: U32 = (4), $2: U32 = (3), $1 = x) =>\n"
    "      $1.f($2, consume b, $3, consume d)\n"
    "    }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialWhereArgCaptureOrderInConstructorCall)
{
  // Verify the call to the constructor passes bound arguments in written order
  // before the receiver capture.
  const char* short_form =
    "class Target\n"
    "  fun f(a: U32, b: U32, c: U32) => None\n"

    "class Foo\n"
    "  fun f(t: Target) =>\n"
    "    t~f(where c = 3, a = 1)";

  const char* full_form =
    "class Target\n"
    "  fun f(a: U32, b: U32, c: U32) => None\n"

    "class Foo\n"
    "  fun f(t: Target) =>\n"
    "    {box(b: U32)($3: U32 = (3), $2: U32 = (1), $1 = t) =>\n"
    "      $1.f($2, consume b, $3)\n"
    "    }";

  TEST_PARTIAL_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, PartialBareReceiverCanError)
{
  const char* src =
    "class Target\n"
    "  fun @bare_fn(): U32 => 42\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let fn = _maybe_target()?~bare_fn()\n"
    "      let _ = fn()\n"
    "    end\n"

    "  fun _maybe_target(): Target ? => error";

  DO(test_compile(src, "verify"));
}


TEST_F(SugarExprTest, PartialBareReceiverUnguardedErrorRejected)
{
  const char* src =
    "class Target\n"
    "  fun @bare_fn(): U32 => 42\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = _maybe_target()?~bare_fn()\n"
    "    let _ = fn()\n"

    "  fun _maybe_target(): Target ? => error";

  const char* errs[] = {
    "an actor constructor must handle any potential error",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(SugarExprTest, PartialIfTypeReorderedWhere)
{
  const char* src =
    "trait T\n"
    "  fun f[A: Any val](a: A, b: A, c: A)\n"

    "class C[X: Any val]\n"
    "  fun run(t: T, x: X) =>\n"
    "    iftype X <: U32 then\n"
    "      let fn = t~f[X](where c = x, a = x)\n"
    "      fn(x)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}


TEST_F(SugarExprTest, TraitsCompareNodesWithArgOrderDefault)
{
  // Trait methods with matching `where`-reordered default arguments agree in a
  // trait that takes both, and an object literal can provide that trait.
  const char* match_src =
    "primitive Helper\n"
    "  fun f(a: U32 = 0, b: U32 = 0, c: U32 = 0): U32 => a\n"

    "trait T1\n"
    "  fun m(x: U32 = Helper.f(where c = 3, a = 1)): U32 => x\n"

    "trait T2\n"
    "  fun m(x: U32 = Helper.f(where c = 3, a = 1)): U32\n"

    "trait M is (T1 & T2)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object is M\n"
    "      fun m(x: U32 = 1): U32 => x\n"
    "    end\n"
    "    let _ = o.m()";

  DO(test_compile(match_src, "verify"));
}


TEST_F(SugarExprTest, TraitsWithOtherArgOrderInDefaultAccepted)
{
  // An object literal can combine trait methods whose default arguments differ,
  // here in the order of the `where` arguments, if it has its own method.
  const char* src =
    "primitive Helper\n"
    "  fun f(a: U32 = 0, b: U32 = 0, c: U32 = 0): U32 => a\n"

    "trait T1\n"
    "  fun m(x: U32 = Helper.f(where c = 3, a = 1)): U32 => x\n"

    "trait T2\n"
    "  fun m(x: U32 = Helper.f(where a = 1, c = 3)): U32\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o =\n"
    "      object is (T1 & T2)\n"
    "        fun m(x: U32 = 0): U32 => x\n"
    "      end\n"
    "    let _ = o";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, GenericConstructorForwardDeclaredWhereWithDefault)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b = _Box(where a' = U32(42))\n"
    "    let _ = b.v\n"
    "    let pb = _Box2~create(where a' = U32(42))\n"
    "    let _ = pb()\n"
    "    let m: _Maker ref = _Maker\n"
    "    let _ = m.make(where a' = U32(42))\n"
    "    let p = m~make[U32](where a' = U32(42))\n"
    "    let _ = p()\n"

    "class _Box[A]\n"
    "  let v: A\n"
    "  new create(flag: U32 = 0, a': A) =>\n"
    "    v = consume a'\n"

    "class _Box2[A]\n"
    "  let v: A\n"
    "  new create(flag: U32 = 0, a': A) =>\n"
    "    v = consume a'\n"

    "class _Maker\n"
    "  fun make[A](flag: U32 = 0, a': A): A =>\n"
    "    consume a'";

  DO(test_compile(src, "verify"));
}


TEST_F(SugarExprTest, CallWhereDuplicateNamedArgError)
{
  const char* src =
    "class Target\n"
    "  fun f(a: U32, b: U32) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Target.f(1 where b = 2, a = 3)";

  TEST_ERRORS_1(src, "named argument is already supplied");
}


TEST_F(SugarExprTest, CallWhereUnknownNamedArgError)
{
  const char* src =
    "class Target\n"
    "  fun f(a: U32, b: U32) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Target.f(where z = 1)";

  TEST_ERRORS_1(src, "not a parameter name");
}


TEST_F(SugarExprTest, PartialConstructorGenericFullProgram)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun get(): A => _a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = Foo[U8]~create(42)\n"
    "    let foo = mk()\n"
    "    let n: U8 = foo.get()";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorCrossPackageAlias)
{
  const char* pkg =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun get(): A => _a";

  const char* src =
    "use \"pkg\"\n"

    "type MyFoo is Foo[U8]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = MyFoo~create(U8(1))";

  add_module("pkg", pkg);
  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorCrossPackageParamAlias)
{
  const char* pkg =
    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun get(): A => _a";

  const char* src =
    "use \"pkg\"\n"

    "type MyFoo[B: Any val] is Foo[B]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = MyFoo[U8]~create(U8(1))\n"
    "    let v: Foo[U8] ref = mk()";

  add_module("pkg", pkg);
  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorPackageAlias)
{
  const char* pkg =
    "class Ng\n"
    "  new create(x: U8) => None\n"

    "type NgA is Ng\n"

    "primitive P\n"
    "  new create() => None\n"

    "class Foo[A: Any val]\n"
    "  new make(a: A) => None\n"

    "type GenA[B: Any val] is Foo[B]";

  const char* src =
    "use l = \"pkg\"\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f1 = l.Ng~create(1)\n"
    "    let f2 = l.Ng~create()\n"
    "    let f3 = l.P~create()\n"
    "    let f4 = l.Foo[U8]~make(1)\n"
    "    let f5 = l.Foo~make(U8(1))\n"
    "    let f6 = l.NgA~create(1)\n"
    "    let f7 = l.GenA[U8]~make(1)";

  add_module("pkg", pkg);
  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, PartialConstructorPackageAliasShadowedByLocalType)
{
  const char* pkg =
    "class Ng\n"
    "  new create(x: U8) => None\n"
    "  fun from_pkg(): U8 => 1";

  const char* src =
    "use l = \"pkg\"\n"

    "class Ng\n"
    "  new create(x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let mk = l.Ng~create(1)\n"
    "    let v: l.Ng = mk()\n"
    "    v.from_pkg()";

  add_module("pkg", pkg);
  TEST_COMPILE(src);
}


// Lambdas

TEST_F(SugarExprTest, LambdaMinimal)
{
  const char* short_form =
    "class Foo\n"
    "  fun f() =>\n"
    "    {() => None }";

  const char* full_form =
    "class Foo\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun apply() => None\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, LambdaFull)
{
  const char* short_form =
    "trait A\n"
    "trait B\n"
    "trait C\n"
    "trait D\n"
    "trait D2 is D\n"

    "class Foo\n"
    "  fun f(c: C val, d: D2 val) =>\n"
    "    {ref(a: A, b: B)(c, _c = c, _d: D val = d): A => a } iso";

  const char* full_form =
    "trait A\n"
    "trait B\n"
    "trait C\n"
    "trait D\n"
    "trait D2 is D\n"

    "class Foo\n"
    "  fun f(c: C val, d: D2 val) =>\n"
    "    object iso\n"
    "      var c: C val = c\n"
    "      var _c: C val = c\n"
    "      var _d: D val = d\n"
    "      fun ref apply(a: A, b: B): A => a\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, LambdaValueCaptures)
{
  // Assigning to _c and _d compiles only if each capture is a var field of the
  // written or inferred type.
  const char* src =
    "trait A\n"
    "trait B\n"
    "trait C\n"
    "trait D\n"
    "trait D2 is D\n"

    "class Foo\n"
    "  fun f(c: C val, d: D2 val) =>\n"
    "    {ref(a: A, x: D val, y: C val)(c, _c = c, _d: D val = d): A =>\n"
    "      _c = y\n"
    "      _d = x\n"
    "      a } iso";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, LambdaThrow)
{
  const char* short_form =
    "class Foo\n"
    "  fun f() =>\n"
    "    {() ? => error }";

  const char* full_form =
    "class Foo\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun apply() ? => error\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, LambdaWithTypeArgs)
{
  const char* short_form =
    "trait T\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    {[A: T]() => None }";

  const char* full_form =
    "trait T\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun apply[A: T]() => None\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, LambdaCaptureLocalLet)
{
  const char* short_form =
    "trait T\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    let x: U32 = 4\n"
    "    {()(x) => None }";

  const char* full_form =
    "trait T\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    let x: U32 = 4\n"
    "    object\n"
    "      var x: U32 = x"
    "      fun apply() => None\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, LambdaCaptureLocalVar)
{
  const char* short_form =
    "trait T\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    var x: U32 = 4\n"
    "    {()(x) => None }";

  const char* full_form =
    "trait T\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    var x: U32 = 4\n"
    "    object\n"
    "      var x: U32 = x"
    "      fun apply() => None\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, LambdaCaptureParameter)
{
  const char* short_form =
    "trait T\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    {()(x) => None }";

  const char* full_form =
    "trait T\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    object\n"
    "      var x: U32 = x"
    "      fun apply() => None\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, LambdaCaptureFieldLet)
{
  const char* short_form =
    "trait T\n"

    "class Foo\n"
    "  let x: U32 = 4\n"
    "  fun f() =>\n"
    "    {()(x) => None }";

  const char* full_form =
    "trait T\n"

    "class Foo\n"
    "  let x: U32 = 4\n"
    "  fun f() =>\n"
    "    object\n"
    "      var x: U32 = x"
    "      fun apply() => None\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, LambdaCaptureFieldVar)
{
  const char* short_form =
    "trait T\n"

    "class Foo\n"
    "  var x: U32 = 4\n"
    "  fun f() =>\n"
    "    {()(x) => None }";

  const char* full_form =
    "trait T\n"

    "class Foo\n"
    "  var x: U32 = 4\n"
    "  fun f() =>\n"
    "    object\n"
    "      var x: U32 = x"
    "      fun apply() => None\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, LambdaNamed)
{
  const char* short_form =
    "class Foo\n"
    "  fun f() =>\n"
    "    {bar() => None }";

  const char* full_form =
    "class Foo\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun bar() => None\n"
    "    end";

  TEST_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, Location)
{
  const char* short_form =
    "class Foo\n"
    "  var create: U32\n"
    "  fun bar() =>\n"
    "    __loc";

  const char* full_form =
    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box bar(): None =>\n"
    "    object\n"
    "      fun tag file(): String => \"\"\n"
    "      fun tag type_name(): String => \"Foo\"\n"
    "      fun tag method_name(): String => \"bar\"\n"
    "      fun tag line(): USize => 4\n"
    "      fun tag pos(): USize => 5\n"
    "    end";

  DO(test_location_equiv(short_form, full_form));
}


TEST_F(SugarExprTest, LocationDefaultArg)
{
  // Log comes before Foo so its default is checked before the call's type is
  // taken. A call that passes the argument doesn't check the default, so with
  // Foo first only the short form's call type would hold a checked default.
  const char* short_form =
    "interface val SourceLoc\n"
    "  fun file(): String\n"
    "  fun type_name(): String\n"
    "  fun method_name(): String\n"
    "  fun line(): USize\n"
    "  fun pos(): USize\n"

    "primitive Log\n"
    "  fun apply(x: SourceLoc = __loc) => None\n"

    "class Foo\n"
    "  var create: U32\n"
    "  fun bar() =>\n"
    "    Log.apply()";

  const char* full_form =
    "interface val SourceLoc\n"
    "  fun file(): String\n"
    "  fun type_name(): String\n"
    "  fun method_name(): String\n"
    "  fun line(): USize\n"
    "  fun pos(): USize\n"

    "primitive Log\n"
    "  fun apply(x: SourceLoc = __loc) => None\n"

    "class Foo\n"
    "  var create: U32\n"
    "  fun bar() =>\n"
    "    Log.apply(object\n"
    "      fun tag file(): String => \"\"\n"
    "      fun tag type_name(): String => \"Foo\"\n"
    "      fun tag method_name(): String => \"bar\"\n"
    "      fun tag line(): USize => 12\n"
    "      fun tag pos(): USize => 14\n"
    "    end)";

  DO(test_location_equiv(short_form, full_form));
}


// Exhaustive Match

TEST_F(SugarExprTest, MatchExhaustiveAllCasesOfUnion)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | T3)): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => true\n"
    "    | let t: T2 => false\n"
    "    | let t: T3 => true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(SugarExprTest, MatchNonExhaustiveSomeCasesMissing)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | T3)): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => true\n"
    "    | let t: T2 => false\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchNonExhaustiveSomeCasesGuarded)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3 fun gt(u: U8): Bool\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | T3)): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => true\n"
    "    | let t: T2 => false\n"
    "    | let t: T3 if t > 0 => false\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchExhaustiveAllCasesPlusSomeCasesGuarded)
{
  const char* src =
    "trait T1\n"
    "trait T2 fun gt(u: U8): Bool\n"
    "trait T3 fun gt(u: U8): Bool\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | T3)): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => true\n"
    "    | let t: T2 if t > 0 => false\n"
    "    | let t: T2 => true\n"
    "    | let t: T3 if t > 0 => false\n"
    "    | let t: T3 => true\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchNonExhaustiveSomeCasesEqMethod)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3 fun eq(other: T3): Bool\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | T3), t3: T3): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => true\n"
    "    | let t: T2 => false\n"
    "    | t3 => false\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchExhaustiveAllCasesPlusSomeCasesEqMethod)
{
  const char* src =
    "trait T1\n"
    "trait T2 fun eq(other: T3): Bool\n"
    "trait T3 fun eq(other: T3): Bool\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | T3), t2: T2, t3: T3): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => true\n"
    "    | t2 => false\n"
    "    | let t: T2 => true\n"
    "    | t3 => false\n"
    "    | let t: T3 => true\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveAllCasesIncludingDontCareAndTuple)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | (T3, Bool))): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => true\n"
    "    | let _: T2 => false\n"
    "    | (let t: T3, let _: Bool) => true\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveTupleOverAliasedUnion)
{
  // Regression test for the interaction with PR #5145, which stopped
  // expanding type aliases during name resolution. Tuple match exhaustiveness
  // distributes the tuple over its element unions by computing a cross-
  // product of the element alternatives, and must unfold TK_TYPEALIASREF
  // elements to see the underlying union. Without the unfold, each element
  // is treated as a single opaque alternative and the cases do not look
  // exhaustive. This mirrors the failing pattern in corral's
  // CompareVersions._compare_pr_Fields.
  const char* src =
    "type PRF is (String | U64)\n"

    "primitive Foo\n"
    "  fun apply(p1: PRF, p2: PRF): Bool =>\n"
    "    match (p1, p2)\n"
    "    | (let u1: U64, let s2: String) => true\n"
    "    | (let s1: String, let u2: U64) => false\n"
    "    | (let u1: U64, let u2: U64) => true\n"
    "    | (let s1: String, let s2: String) => false\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchNonExhaustiveTupleOverAliasedUnion)
{
  // Paired negative for MatchExhaustiveTupleOverAliasedUnion: dropping one
  // cross-product case must still be detected as non-exhaustive after the
  // TK_TYPEALIASREF unfold in expand_type_alternatives.
  const char* src =
    "type PRF is (String | U64)\n"

    "primitive Foo\n"
    "  fun apply(p1: PRF, p2: PRF): Bool =>\n"
    "    match (p1, p2)\n"
    "    | (let u1: U64, let s2: String) => true\n"
    "    | (let s1: String, let u2: U64) => false\n"
    "    | (let u1: U64, let u2: U64) => true\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchNonExhaustiveSomeTupleCaseElementsMatchOnValue)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | (T3, Bool))): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => true\n"
    "    | let _: T2 => false\n"
    "    | (let t: T3, true) => true\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchExhaustiveAllCasesPrimitiveValues)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"

    "primitive Foo\n"
    "  fun apply(t: (P1 | P2 | P3)): Bool =>\n"
    "    match t\n"
    "    | P1 | P2 => false\n"
    "    | P3 => true\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchNonExhaustivePrimitiveValuesSomeCasesMissing)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"

    "primitive Foo\n"
    "  fun apply(p: (P1 | P2 | P3)): Bool =>\n"
    "    match p\n"
    "    | P1 => false\n"
    "    | P3 => true\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchNonExhaustivePrimitiveValuesMachineWords)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(n: (U64 | U32 | U8)): Bool =>\n"
    "    match n\n"
    "    | U64(0) => false\n"
    "    | U32(0) => true\n"
    "    | U8(0) => false\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchExhaustiveBoolTrueFalse)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(b: Bool): U32 =>\n"
    "    match b\n"
    "    | true => 1\n"
    "    | false => 0\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveBoolFalseTrue)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(b: Bool): U32 =>\n"
    "    match b\n"
    "    | false => 0\n"
    "    | true => 1\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveTypeParameterThatCanBeABool)
{
  // Each match has these cases, on a U that is a Bool or an A.
  const char* cases[] =
  {
    "    | let b: Bool => 1\n    | let a: A => 2\n",
    "    | let a: A => 2\n    | let b: Bool => 1\n",
    "    | true => 1\n    | false => 1\n    | let a: A => 2\n",
    "    | true => 1\n    | let a: A => 2\n    | false => 1\n",
    "    | true => 1\n    | let b: Bool => 1\n    | let a: A => 2\n"
  };

  const char* prefixes[] =
  {
    "type BoolOrA is (Bool | A)\n"
    "class A\n"
    "primitive Foo\n"
    "  fun f[U: BoolOrA](u: U): U32 =>\n"
    "    match \\exhaustive\\ u\n",
    "class A\n"
    "class Foo[U: (Bool | A)]\n"
    "  fun f[V: U](u: V): U32 =>\n"
    "    match \\exhaustive\\ u\n"
  };

  for(const char* prefix : prefixes)
  {
    for(const char* c : cases)
    {
      std::string src = std::string(prefix) + c + "    end\n";
      SCOPED_TRACE(src);
      DO(test_compile(src.c_str(), "expr"));
      TearDown();
      SetUp();
    }
  }
}


TEST_F(SugarExprTest, MatchOnTypeParameterThatCanBeABoolLeavesValues)
{
  const char* cases[] =
  {
    "    | let b: Bool => 1\n",
    "    | let a: A => 2\n",
    "    | true => 1\n    | let a: A => 2\n",
    "    | let b: Bool if b => 1\n    | let a: A => 2\n",
    "    | true if true => 1\n    | false => 1\n    | let a: A => 2\n"
  };

  for(const char* c : cases)
  {
    std::string src = std::string(
      "class A\n"
      "primitive Foo\n"
      "  fun f[U: (Bool | A)](u: U): U32 =>\n"
      "    match \\exhaustive\\ u\n") + c + "    end\n";
    SCOPED_TRACE(src);
    const char* errs[] =
      {"match marked \\exhaustive\\ is not exhaustive", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    TearDown();
    SetUp();
  }
}


TEST_F(SugarExprTest, UnreachableAfterMatchOnTypeParameterThatCanBeABool)
{
  struct {const char* rest; const char* err;} const cases[] =
  {
    {"    | let u': U => 3\n", "match contains unreachable cases"},
    {"    else 3\n", "the else clause is unreachable"}
  };

  for(const char* bool_cases : {"    | let b: Bool => 1\n",
    "    | true => 1\n    | false => 1\n"})
  {
    for(auto& c : cases)
    {
      std::string src = std::string(
        "class A\n"
        "primitive Foo\n"
        "  fun f[U: (Bool | A)](u: U): U32 =>\n"
        "    match u\n") + bool_cases + "    | let a: A => 2\n" + c.rest +
        "    end\n";
      SCOPED_TRACE(src);
      const char* errs[] = {c.err, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
      TearDown();
      SetUp();
    }
  }
}


TEST_F(SugarExprTest, MatchOnTupleWithTypeParameterThatIsABool)
{
  const char* prefix =
    "primitive Foo\n"
    "  fun f[U: Bool](u: U, b: Bool): U32 =>\n"
    "    match \\exhaustive\\ (u, b)\n"
    "    | (let x: Bool, true) => 1\n";
  const char* other_case = "    | (let x: Bool, false) => 2\n";

  std::string src = std::string(prefix) + other_case + "    end\n";
  DO(test_compile(src.c_str(), "expr"));
  TearDown();
  SetUp();

  src = std::string(prefix) + "    end\n";
  TEST_ERRORS_1(src.c_str(), "match marked \\exhaustive\\ is not exhaustive");
  TearDown();
  SetUp();

  src = std::string(prefix) + other_case + "    else 3\n    end\n";
  TEST_ERRORS_1(src.c_str(), "the else clause is unreachable");
}


static std::string match_on(const char* params, const char* operand,
  std::initializer_list<const char*> cases)
{
  std::string src = std::string(
    "interface HasAnd\n"
    "  fun op_and(a: Bool): Bool\n"
    "class A\n"
    "primitive N1\n"
    "primitive N2\n"
    "class C[") + params + "]\n"
    "  let f: U\n"
    "  new create(f': U) => f = consume f'\n"
    "  fun m(u: U, n: (N1 | N2)): U32 =>\n"
    "    match \\exhaustive\\ " + operand + "\n";

  for(const char* c : cases)
    src += std::string("    | ") + c + " => 1\n";

  return src + "    end\n";
}


TEST_F(SugarExprTest, MatchExhaustiveTupleWithTypeParameter)
{
  const char* u8 = "U: (U8 | A val)";
  const char* boolean = "U: (Bool | A val)";

  std::string srcs[] =
  {
    match_on(u8, "(u, n)", {"(let x: U8, _)", "(let a: A val, _)"}),
    match_on(u8, "(n, u)", {"(_, let x: U8)", "(_, let a: A val)"}),
    match_on(u8, "((u, n), n)",
      {"((let x: U8, _), _)", "((let a: A val, _), _)"}),
    match_on(u8, "(u, u)",
      {"(let x: U8, let y: U8)", "(let x: U8, let b: A val)",
        "(let a: A val, let y: U8)", "(let a: A val, let b: A val)"}),
    match_on(u8, "(u, n)",
      {"(let x: U, N1)", "(let x: U8, N2)", "(let a: A val, N2)"}),
    match_on(u8, "(f, n)", {"(let x: U8, _)", "(let a: A val, _)"}),
    match_on("U: (U8 | A ref)", "(f, n)",
      {"(let x: U8, _)", "(let a: this->A, _)"}),
    match_on("U: ((U8 | A val) & Any val)", "(u, n)",
      {"(let x: U8, _)", "(let a: A val, _)"}),
    match_on(boolean, "(u, n)",
      {"(true, _)", "(false, _)", "(let a: A val, _)"}),
    match_on(boolean, "(f, n)",
      {"(true, _)", "(false, _)", "(let a: A val, _)"}),
    match_on(boolean, "(u, n)",
      {"(let h: HasAnd val, _)", "(let a: A val, _)"}),
    match_on("U: ((Bool | A val) & Any val)", "u",
      {"true", "false", "let a: A val"}),
    match_on(boolean, "(u, n)",
      {"(let x: U, N1)", "(true, N2)", "(false, N2)", "(let a: A val, N2)"}),
    match_on("U: (V | N2), V: (U8 | A val)", "(u, n)",
      {"(let x: U8, _)", "(let a: A val, _)", "(N2, _)"}),
    match_on("U: (A iso | N1)", "(consume u, n)",
      {"(let a: A iso, _)", "(N1, _)"}),
    // A case names another type parameter, one from the constraint of U.
    match_on("V: (N1 | N2), U: (V | Bool)", "u", {"true", "false", "let v: V"}),
    match_on("V: Any val, U: (V | Bool)", "(f, n)",
      {"(true, _)", "(false, _)", "(let v: V, _)"}),
    // Splitting each U would make more combinations than the check looks at.
    match_on("U: (N1 | N2 | A val | U8 | U16 | U32 | U64)", "(u, u, u, n)",
      {"(_, _, _, N1)", "(_, _, _, N2)"}),
  };

  for(const std::string& src : srcs)
  {
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "expr"));
    TearDown();
    SetUp();
  }
}


TEST_F(SugarExprTest, MatchTupleWithTypeParameterLeavesValues)
{
  const char* u8 = "U: (U8 | A val)";
  const char* boolean = "U: (Bool | A val)";

  std::string srcs[] =
  {
    match_on(u8, "(u, n)", {"(let x: U8, _)"}),
    match_on(u8, "(u, n)", {"(let x: U8, _)", "(let a: A val, N1)"}),
    match_on(u8, "(u, n)", {"(let x: U, N1)", "(let x: U8, N2)"}),
    match_on(u8, "(u, u)",
      {"(let x: U8, let y: U8)", "(let x: U8, let b: A val)",
        "(let a: A val, let b: A val)"}),
    match_on(u8, "(f, n)", {"(let a: A val, _)"}),
    match_on(boolean, "(u, n)", {"(true, _)", "(let a: A val, _)"}),
    match_on(boolean, "(u, u)",
      {"(true, _)", "(false, true)", "(let a: A val, _)"}),
    match_on("U: Any val", "(u, n)", {"(let x: U8, _)"}),
    match_on("V: (N1 | N2), U: (V | Bool)", "u", {"true", "let v: V"}),
  };

  for(const std::string& src : srcs)
  {
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), "match marked \\exhaustive\\ is not exhaustive");
    TearDown();
    SetUp();
  }
}


TEST_F(SugarExprTest, UnreachableAfterMatchOnTupleWithTypeParameter)
{
  std::string src = match_on("U: (U8 | A val)", "(u, n)",
    {"(let x: U8, _)", "(let a: A val, _)", "(let x: U, _)"});

  TEST_ERRORS_1(src.c_str(), "match contains unreachable cases");
  TearDown();
  SetUp();

  src = match_on("U: (U8 | A val)", "(u, n)",
    {"(let x: U8, _)", "(let a: A val, _)"});
  src.insert(src.rfind("    end\n"), "    else 2\n");
  TEST_ERRORS_1(src.c_str(), "the else clause is unreachable");
}


TEST_F(SugarExprTest, MatchExhaustiveBoolThroughViewpoint)
{
  const char* src =
    "class A\n"
    "class Foo[U: (Bool | A)]\n"
    "  let u: U\n"
    "  new create(u': U) => u = consume u'\n"
    "  fun f(): U32 =>\n"
    "    match \\exhaustive\\ u\n"
    "    | let b: Bool => 1\n"
    "    | let a: this->A => 2\n"
    "    end\n";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchNonExhaustiveBoolOnlyTrue)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(b: Bool): U32 =>\n"
    "    match b\n"
    "    | true => 1\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchNonExhaustiveBoolOnlyFalse)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(b: Bool): U32 =>\n"
    "    match b\n"
    "    | false => 0\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchExhaustiveBoolInUnionElse)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(b: (U32 | Bool)): (U32 | None) =>\n"
    "    match b\n"
    "    | true => 1\n"
    "    | false => 0\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveBoolInUnion)
{
  const char* src =
    "primitive P1\n"
    "primitive Foo\n"
    "  fun apply(x: (Bool | P1)): U32 =>\n"
    "    match x\n"
    "    | true => 1\n"
    "    | false => 0\n"
    "    | P1 => 2\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchNonExhaustiveBoolInUnion)
{
  const char* src =
    "primitive P1\n"
    "primitive Foo\n"
    "  fun apply(x: (Bool | P1)): U32 =>\n"
    "    match x\n"
    "    | true => 1\n"
    "    | false => 0\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchExhaustiveBoolUnreachableElse)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(b: Bool): U32 =>\n"
    "    match b\n"
    "    | true => 1\n"
    "    | false => 0\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_ERRORS_1(src, "match is exhaustive, the else clause is unreachable");
}


TEST_F(SugarExprTest, MatchExhaustiveIntersectionUnreachableElse)
{
  // The operand's intersection type is a subtype of the union of the case
  // types, so the match is exhaustive.
  const char* src =
    "trait A\n"
    "trait B\n"

    "primitive Foo\n"
    "  fun apply(x: (A & B)): U32 =>\n"
    "    match x\n"
    "    | let ab: (A & B) => 1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_ERRORS_1(src, "match is exhaustive, the else clause is unreachable");
}


TEST_F(SugarExprTest, MatchExhaustiveBoolInTupleLast)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: (String, Bool)): Bool =>\n"
    "    match x\n"
    "    | (_, true) => true\n"
    "    | (_, false) => false\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveBoolInTupleFirst)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: (Bool, String)): Bool =>\n"
    "    match x\n"
    "    | (true, _) => true\n"
    "    | (false, _) => false\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchNonExhaustiveBoolInTuple)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: (String, Bool)): Bool =>\n"
    "    match x\n"
    "    | (_, true) => true\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchExhaustiveBoolInNestedTuple)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: ((String, U64), Bool)): Bool =>\n"
    "    match x\n"
    "    | ((_, _), true) => true\n"
    "    | ((_, _), false) => false\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveBoolBoolCombinatorial)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: (Bool, Bool)): U32 =>\n"
    "    match x\n"
    "    | (true, true) => 1\n"
    "    | (true, false) => 2\n"
    "    | (false, true) => 3\n"
    "    | (false, false) => 4\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchNonExhaustiveBoolBoolPartial)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: (Bool, Bool)): U32 =>\n"
    "    match x\n"
    "    | (true, true) => 1\n"
    "    | (false, false) => 2\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchExhaustiveBoolInTupleWithUnion)
{
  const char* src =
    "primitive P1\n"
    "primitive Foo\n"
    "  fun apply(x: (String, (Bool | P1))): Bool =>\n"
    "    match x\n"
    "    | (_, true) => true\n"
    "    | (_, false) => false\n"
    "    | (_, let _: P1) => true\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveBoolInTupleGuarded)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: (String, Bool)): Bool =>\n"
    "    match x\n"
    "    | (_, true) if false => true\n"
    "    | (_, true) => true\n"
    "    | (_, false) => false\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveBoolInTupleUnreachableElse)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: (String, Bool)): Bool =>\n"
    "    match x\n"
    "    | (_, true) => true\n"
    "    | (_, false) => false\n"
    "    else\n"
    "      true\n"
    "    end";

  TEST_ERRORS_1(src, "match is exhaustive, the else clause is unreachable");
}


TEST_F(SugarExprTest, MatchExhaustiveBoolAliasInTuple)
{
  const char* src =
    "type MyBool is Bool\n"
    "primitive Foo\n"
    "  fun apply(x: (String, MyBool)): Bool =>\n"
    "    match x\n"
    "    | (_, true) => true\n"
    "    | (_, false) => false\n"
    "    end";

  TEST_COMPILE(src);
}


// `this->T`, with a T that's constrained to Bool, is a viewpoint of a type
// parameter, not a Bool.
TEST_F(SugarExprTest, MatchExhaustiveBoolViaTypeparamViewpoint)
{
  const char* src =
    "class Holder[T: Bool val]\n"
    "  let _v: T\n"
    "  new create(v: T) => _v = v\n"
    "  fun box do_match(): String =>\n"
    "    let r: this->T = _v\n"
    "    match r\n"
    "    | true => \"t\"\n"
    "    | false => \"f\"\n"
    "    end\n";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveBoolViaTypeparamViewpointSequences)
{
  // A sequence's value is its last element, so these cases cover `true` and
  // `false`.
  const char* src =
    "class Holder[T: Bool val]\n"
    "  let _v: T\n"
    "  new create(v: T) => _v = v\n"
    "  fun box do_match(): String =>\n"
    "    let r: this->T = _v\n"
    "    match r\n"
    "    | (None; true) => \"t\"\n"
    "    | (None; false) => \"f\"\n"
    "    end\n";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchNonExhaustivePrimitiveValuesCustomEqMethod)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3 fun eq(that: P3): Bool => this isnt that\n"

    "primitive Foo\n"
    "  fun apply(p: (P1 | P2 | P3)): Bool =>\n"
    "    match p\n"
    "    | P1 | P2 => false\n"
    "    | P3 => true\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchNonExhaustiveClassValues)
{
  const char* src =
    "class C1 fun eq(that: C1): Bool => this is that\n"
    "class C2 fun eq(that: C2): Bool => this is that\n"
    "class C3 fun eq(that: C3): Bool => this is that\n"

    "primitive Foo\n"
    "  fun apply(c: (C1 | C2 | C3)): Bool =>\n"
    "    match c\n"
    "    | C1 | C2 => false\n"
    "    | C3 => true\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SugarExprTest, MatchExhaustiveTupleIncludesDontCareType)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(t: (U32, U32)): Bool =>\n"
    "    match t\n"
    "    | (0, 0) => true\n"
    "    | (let c: U32, _) => c != 7\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveAllCasesJumpAwayAllowed)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | T3)): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => return true\n"
    "    | let t: T2 => return false\n"
    "    | let t: T3 => return true\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveSomeCasesJumpAway)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"

    "primitive Foo\n"
    "  fun apply(t': (T1 | T2 | T3)): Bool =>\n"
    "    match t'\n"
    "    | let t: T1 => true\n"
    "    | let t: T2 => return false\n"
    "    | let t: T3 => return true\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveSingleElementTuples)
{
  // From issue #1991
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"

    "primitive Foo\n"
    "  fun apply(p': (P1 | P2 | P3)): Bool =>\n"
    "    match p'\n"
    "    | (let p: P1) => true\n"
    "    | (let p: (P2 | P3)) => false\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(SugarExprTest, MatchExhaustiveElseClause)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(p: (String | None)): U8 =>\n"
    "    match p\n"
    "    | let s: String => U8(1)\n"
    "    | None => U8(0)\n"
    "    else\n"
    "      U8(2)\n"
    "    end";
  TEST_ERRORS_1(src, "match is exhaustive, the else clause is unreachable");
}

TEST_F(SugarExprTest, MatchExhaustiveUnreachableCase)
{
  const char* src =
    "trait Qux\n"
    "class Bar is Qux\n"
    "class Baz is Qux\n"
    "primitive Foo\n"
    "  fun apply(p: (Bar | Baz)): String =>\n"
    "    match p\n"
    "    | let q: Qux => \"qux\"\n"
    "    | let b: Bar => \"bar\"\n"
    "    end";
  TEST_ERRORS_1(src, "match contains unreachable cases");

}

TEST_F(SugarExprTest, MatchExhaustiveUnreachableCases)
{
  const char* src =
    "trait Qux\n"
    "class Bar is Qux\n"
    "class Baz is Qux\n"
    "primitive Foo\n"
    "  fun apply(p: (Bar | Baz)): String =>\n"
    "    match p\n"
    "    | let q: Qux => \"qux\"\n"
    "    | let b1: Bar => \"bar\"\n"
    "    | let b2: Baz => \"baz\"\n"
    "    end";
  TEST_ERRORS_1(src, "match contains unreachable cases");
}

TEST_F(SugarExprTest, MatchExhaustiveEquatableOfSubType)
{
  const char* src =
    "interface Equatable[T]\n"
    "  fun eq(that: T): Bool => this is that\n"
    "primitive X is Equatable[Dimension]\n"
    "primitive Y is Equatable[Dimension]\n"
    "primitive Z is Equatable[Dimension]\n"
    "\n"
    "type Dimension is ( X | Y | Z )\n"
    "\n"
    "primitive Foo\n"
    "  fun apply(p: Dimension) =>\n"
    "    let s: String =\n"
    "      match p\n"
    "      | X => \"x\"\n"
    "      | Y => \"y\"\n"
    "      | Z => \"z\"\n"
    "      end";
  TEST_COMPILE(src);
}

TEST_F(SugarExprTest, MatchNonExhaustiveSubsetOfEquatableOfSubType)
{
  const char* src =
    "interface Equatable[T]\n"
    "  fun eq(that: T): Bool => this is that\n"
    "primitive X is Equatable[Dimension]\n"
    "primitive Y is Equatable[Dimension]\n"
    "primitive Z is Equatable[Dimension]\n"
    "\n"
    "type Dimension is ( X | Y | Z )\n"
    "\n"
    "primitive Foo\n"
    "  fun apply(p: Dimension): String =>\n"
    "      match p\n"
    "      | X => \"x\"\n"
    "      | Y => \"y\"\n"
    "      end";
  TEST_ERRORS_1(src, "function body isn't the result type");

}

TEST_F(SugarExprTest, MatchExhaustiveAnnotationNonExhaustiveNoElse)
{
  const char* src =
    "interface Equatable[T]\n"
    "  fun eq(that: T): Bool => this is that\n"
    "primitive T1 is Equatable[Choices]\n"
    "primitive T2 is Equatable[Choices]\n"
    "primitive T3 is Equatable[Choices]\n"
    "\n"
    "type Choices is ( T1 | T2 | T3 )\n"
    "\n"
    "primitive Foo\n"
    "  fun apply(p: Choices): String =>\n"
    "    match \\exhaustive\\ p\n"
    "    | T1 => \"t1\"\n"
    "    | T2 => \"t2\"\n"
    "    end";
  TEST_ERRORS_1(src,
    "match marked \\exhaustive\\ is not exhaustive");
}

TEST_F(SugarExprTest, MatchExhaustiveAnnotationNonExhaustiveWithElse)
{
  const char* src =
    "interface Equatable[T]\n"
    "  fun eq(that: T): Bool => this is that\n"
    "primitive T1 is Equatable[Choices]\n"
    "primitive T2 is Equatable[Choices]\n"
    "primitive T3 is Equatable[Choices]\n"
    "\n"
    "type Choices is ( T1 | T2 | T3 )\n"
    "\n"
    "primitive Foo\n"
    "  fun apply(p: Choices): String =>\n"
    "    match \\exhaustive\\ p\n"
    "    | T1 => \"t1\"\n"
    "    | T2 => \"t2\"\n"
    "    else\n"
    "      \"other\"\n"
    "    end";
  TEST_COMPILE(src);
}

TEST_F(SugarExprTest, MatchExhaustiveAnnotationExhaustive)
{
  const char* src =
    "interface Equatable[T]\n"
    "  fun eq(that: T): Bool => this is that\n"
    "primitive T1 is Equatable[Choices]\n"
    "primitive T2 is Equatable[Choices]\n"
    "primitive T3 is Equatable[Choices]\n"
    "\n"
    "type Choices is ( T1 | T2 | T3 )\n"
    "\n"
    "primitive Foo\n"
    "  fun apply(p: Choices): String =>\n"
    "    match \\exhaustive\\ p\n"
    "    | T1 => \"t1\"\n"
    "    | T2 => \"t2\"\n"
    "    | T3 => \"t3\"\n"
    "    end";
  TEST_COMPILE(src);
}

TEST_F(SugarExprTest, MatchExhaustiveAnnotationExhaustiveWithElse)
{
  const char* src =
    "interface Equatable[T]\n"
    "  fun eq(that: T): Bool => this is that\n"
    "primitive T1 is Equatable[Choices]\n"
    "primitive T2 is Equatable[Choices]\n"
    "primitive T3 is Equatable[Choices]\n"
    "\n"
    "type Choices is ( T1 | T2 | T3 )\n"
    "\n"
    "primitive Foo\n"
    "  fun apply(p: Choices): String =>\n"
    "    match \\exhaustive\\ p\n"
    "    | T1 => \"t1\"\n"
    "    | T2 => \"t2\"\n"
    "    | T3 => \"t3\"\n"
    "    else\n"
    "      \"other\"\n"
    "    end";
  TEST_ERRORS_1(src,
    "match is exhaustive, the else clause is unreachable");
}

TEST_F(SugarExprTest, MatchStructuralEqualityOnIncompatibleUnion)
{
  // From issue #2110
  const char* src =
    "class C1\n"
    "  fun eq(that: C1 box): Bool => that is this\n"

    "primitive Foo\n"
    "  fun apply(c': (C1 | None)) =>\n"
    "    let compare: (C1 | None) = C1\n"
    "    match c'\n"
    "    | compare => true\n"
    "    | let c: (C1 | None) => false"
    "    end";

  TEST_ERRORS_1(src,
    "can't match on this pattern: the 'eq' methods of (C1 ref | None val) "
    "take types that can't be combined into one type");
}


TEST_F(SugarExprTest, As)
{
  const char* short_form =
    "class Bar\n"

    "class Foo\n"
    "  var create: U32\n"
    "  fun f(a: (Foo | Bar)): Foo ? =>\n"
    "    a as Foo ref";

  const char* full_form =
    "class Bar\n"

    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(a: (Foo | Bar)): Foo ? =>\n"
    "    match a\n"
    "    | $let $1: Foo ref => consume $1\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}

TEST_F(SugarExprTest, AsSameType)
{
  const char* src =
    "class Bar\n"

    "class Foo\n"
    "  var create: U32\n"
    "  fun f(a: (Foo | Bar)): Foo ? =>\n"
    "    a as (Foo | Bar)";
  TEST_ERRORS_1(src, "Cannot cast to same type");
}

TEST_F(SugarExprTest, AsSubtype)
{
  const char* src =
    "trait Baz\n"
    "class Bar is Baz\n"

    "class Foo\n"
    "  var create: U32\n"
    "  fun f(a: Bar): Baz ? =>\n"
    "    a as Baz";

  TEST_ERRORS_1(src, "Cannot cast to subtype");
}

TEST_F(SugarExprTest, AsTupleSubtype)
{
  const char* src =
    "interface Baz\n"
    "class Bar is Baz\n"

    "class Foo is Baz\n"
    "  var create: U32\n"
    "  fun box f(a: (Foo, Bar)): (Baz, Baz) ? =>\n"
    "    a as (Baz, Baz)";
  TEST_ERRORS_1(src, "Cannot cast to subtype");
}

TEST_F(SugarExprTest, AsTupleDontcareSubtype)
{
  // From issue #6970.
  const char* src =
    "class Foo\n"
    "  fun f(a: (U32, String)): String ? =>\n"
    "    a as (_, String)";
  TEST_ERRORS_1(src, "Cannot cast to subtype");
}

TEST_F(SugarExprTest, AsTuple)
{
  const char* short_form =
    "interface Baz\n"
    "class Bar is Baz\n"

    "class Foo\n"
    "  var create: U32\n"
    "  fun f(a: (Foo, Baz)): (Foo, Bar) ? =>\n"
    "    a as (Foo ref, Bar ref)";

  const char* full_form =
    "interface Baz\n"
    "class Bar is Baz\n"

    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(a: (Foo, Baz)): (Foo, Bar) ? =>\n"
    "    match a\n"
    "    | ($let $1: Foo ref, $let $2: Bar ref) =>\n"
    "      (consume $1, consume $2)\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsNestedTuple)
{
  const char* short_form =
    "trait Qux\n"
    "class Bar is Qux\n"
    "class Baz is Qux\n"

    "class Foo\n"
    "  var create: U32\n"
    "  fun f(a: (Foo, (Qux, Qux))): (Foo, (Bar, Baz)) ? =>\n"
    "    a as (Foo ref, (Bar ref, Baz ref))";

  const char* full_form =
    "trait Qux\n"
    "class Bar is Qux\n"
    "class Baz is Qux\n"

    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(a: (Foo, (Qux, Qux))): (Foo, (Bar, Baz)) ? =>\n"
    "    match a\n"
    "    | ($let $1: Foo ref, ($let $2: Bar ref, $let $3: Baz ref)) =>\n"
    "      (consume $1, (consume $2, consume $3))\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsDontCare)
{
  const char* short_form =
    "class Foo\n"
    "  fun f(a: Foo): Foo ? =>\n"
    "    a as (_)";

  TEST_ERRORS_1(short_form, " ");
}


TEST_F(SugarExprTest, AsDontCareAllElements)
{
  const char* short_form =
    "class Foo\n"
    "  fun f(a: Any) ? =>\n"
    "    a as (_, _)";

  TEST_ERRORS_1(short_form, "Cannot treat value as \"don't care\"");
}


TEST_F(SugarExprTest, AsDontCareAllElementsGeneric)
{
  const char* short_form =
    "class Foo\n"
    "  fun f[A](a: A) ? =>\n"
    "    a as (_, _, _)";

  TEST_ERRORS_1(short_form, "Cannot treat value as \"don't care\"");
}


TEST_F(SugarExprTest, AsDontCare2Tuple)
{
  const char* short_form =
    "trait Baz\n"
    "class Bar\n"

    "class Foo is Baz\n"
    "  var create: U32\n"
    "  fun f(a: (Baz, Bar)): Foo ? =>\n"
    "    a as (Foo ref, _)";

  const char* full_form =
    "trait Baz\n"
    "class Bar\n"

    "class ref Foo is Baz\n"
    "  var create: U32\n"
    "  fun box f(a: (Baz, Bar)): Foo ? =>\n"
    "    match a\n"
    "    | ($let $1: Foo ref, _) =>\n"
    "      consume $1\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsDontCareMultiTuple)
{
  const char* short_form =
    "trait Qux\n"
    "class Bar is Qux\n"
    "class Baz is Qux\n"

    "class Foo\n"
    "  var create: U32\n"
    "  fun f(a: (Foo, Qux, Qux)): (Foo, Baz) ? =>\n"
    "    a as (Foo ref, _, Baz ref)";

  const char* full_form =
    "trait Qux\n"
    "class Bar is Qux\n"
    "class Baz is Qux\n"

    "class ref Foo\n"
    "  var create: U32\n"
    "  fun box f(a: (Foo, Qux, Qux)): (Foo, Baz) ? =>\n"
    "    match a\n"
    "    | ($let $1: Foo ref, _, $let $2: Baz ref) =>\n"
    "      (consume $1, consume $2)\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleUnwrap)
{
  const char* short_form =
    "trait Qux\n"
    "class Bar is Qux\n"

    "class Foo\n"
    "  fun f(a: (Foo, (Qux, U32))): (Foo, Bar) ? =>\n"
    "    a as (Foo ref, (Bar ref, _))";

  const char* full_form =
    "trait Qux\n"
    "class Bar is Qux\n"

    "class ref Foo\n"
    "  fun box f(a: (Foo, (Qux, U32))): (Foo, Bar) ? =>\n"
    "    match a\n"
    "    | ($let $1: Foo ref, ($let $2: Bar ref, _)) =>\n"
    "      (consume $1, consume $2)\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleMultiRemaining)
{
  const char* short_form =
    "trait Qux\n"
    "class Bar is Qux\n"
    "class Baz is Qux\n"

    "class Foo\n"
    "  fun f(a: (Foo, (Qux, U32, Qux))): (Foo, (Bar, Baz)) ? =>\n"
    "    a as (Foo ref, (Bar ref, _, Baz ref))";

  const char* full_form =
    "trait Qux\n"
    "class Bar is Qux\n"
    "class Baz is Qux\n"

    "class ref Foo\n"
    "  fun box f(a: (Foo, (Qux, U32, Qux))): (Foo, (Bar, Baz)) ? =>\n"
    "    match a\n"
    "    | ($let $1: Foo ref, ($let $2: Bar ref, _, $let $3: Baz ref)) =>\n"
    "      (consume $1, (consume $2, consume $3))\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleAllDontCareInner)
{
  const char* short_form =
    "class Foo\n"
    "  fun f(a: ((Foo, (U32, String)) | None)): Foo ? =>\n"
    "    a as (Foo ref, (_, _))";

  const char* full_form =
    "class ref Foo\n"
    "  fun box f(a: ((Foo, (U32, String)) | None)): Foo ? =>\n"
    "    match a\n"
    "    | ($let $1: Foo ref, (_, _)) =>\n"
    "      consume $1\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleAllDontCareInnerMultiOuter)
{
  const char* short_form =
    "trait Qux\n"
    "class Bar is Qux\n"

    "class Foo\n"
    "  fun f(a: ((Foo, (U32, String), Qux) | None)): (Foo, Bar) ? =>\n"
    "    a as (Foo ref, (_, _), Bar ref)";

  const char* full_form =
    "trait Qux\n"
    "class Bar is Qux\n"

    "class ref Foo\n"
    "  fun box f(a: ((Foo, (U32, String), Qux) | None)): (Foo, Bar) ? =>\n"
    "    match a\n"
    "    | ($let $1: Foo ref, (_, _), $let $2: Bar ref) =>\n"
    "      (consume $1, consume $2)\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleDoubleUnwrap)
{
  const char* short_form =
    "trait Qux\n"
    "class Bar is Qux\n"

    "class Foo\n"
    "  fun f(a: (U32, (Qux, String))): Bar ? =>\n"
    "    a as (_, (Bar ref, _))";

  const char* full_form =
    "trait Qux\n"
    "class Bar is Qux\n"

    "class ref Foo\n"
    "  fun box f(a: (U32, (Qux, String))): Bar ? =>\n"
    "    match a\n"
    "    | (_, ($let $1: Bar ref, _)) =>\n"
    "      consume $1\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleDeep)
{
  const char* short_form =
    "trait Qux\n"
    "class Bar is Qux\n"

    "class Foo is Qux\n"
    "  fun f(a: ((U32, ((Qux, (U32, String)), (String, (Qux, U32)))) | None))\n"
    "    : (Foo, Bar) ?\n"
    "  =>\n"
    "    a as (_, ((Foo ref, (_, _)), (_, (Bar ref, _))))";

  const char* full_form =
    "trait Qux\n"
    "class Bar is Qux\n"

    "class ref Foo is Qux\n"
    "  fun box f(\n"
    "    a: ((U32, ((Qux, (U32, String)), (String, (Qux, U32)))) | None))\n"
    "    : (Foo, Bar) ?\n"
    "  =>\n"
    "    match a\n"
    "    | (_, (($let $1: Foo ref, (_, _)), (_, ($let $2: Bar ref, _)))) =>\n"
    "      (consume $1, consume $2)\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


TEST_F(SugarExprTest, AsDontCareNestedAllElements)
{
  const char* src =
    "class Foo\n"
    "  fun f(a: Any) ? =>\n"
    "    a as (_, (_, _))";

  TEST_ERRORS_1(src, "Cannot treat value as \"don't care\"");
}


TEST_F(SugarExprTest, AsDontCareNestedAllElementsBothSides)
{
  const char* src =
    "class Foo\n"
    "  fun f(a: Any) ? =>\n"
    "    a as ((_, _), (_, _))";

  TEST_ERRORS_1(src, "Cannot treat value as \"don't care\"");
}


TEST_F(SugarExprTest, AsDontCareNestedTupleSubtype)
{
  const char* src =
    "class Bar\n"
    "class Foo\n"
    "  fun f(a: (Foo, (Bar, U32))): (Foo, Bar) ? =>\n"
    "    a as (Foo, (Bar, _))";

  TEST_ERRORS_1(src, "Cannot cast to subtype");
}


TEST_F(SugarExprTest, AsDontCareRejectedInTopLevelUnion)
{
  const char* src =
    "class Bar\n"
    "class Foo\n"
    "  fun f(a: Any) ? =>\n"
    "    a as ((Foo, _) | Bar)";

  TEST_ERRORS_1(src, "can't use '_' as a type name");
}


TEST_F(SugarExprTest, AsDontCareRejectedInNestedUnion)
{
  const char* src =
    "class Bar\n"
    "class Foo\n"
    "  fun f(a: Any) ? =>\n"
    "    a as (Foo, (Bar | _))";

  TEST_ERRORS_1(src, "can't use '_' as a type name");
}


TEST_F(SugarExprTest, AsDontCareRejectedInTupleInsideNestedUnion)
{
  const char* src =
    "class Bar\n"
    "class Baz\n"
    "class Foo\n"
    "  fun f(a: Any) ? =>\n"
    "    a as (Foo, ((Bar, _) | Baz))";

  TEST_ERRORS_1(src, "can't use '_' as a type name");
}


TEST_F(SugarExprTest, AsDontCareRejectedInNestedIsect)
{
  const char* src =
    "trait Bar\n"
    "class Foo\n"
    "  fun f(a: Any) ? =>\n"
    "    a as (Foo, (Bar & _))";

  TEST_ERRORS_1(src, "can't use '_' as a type name");
}


TEST_F(SugarExprTest, AsDontCareRejectedInNestedTypeArg)
{
  const char* src =
    "class Boxed[A]\n"
    "class Foo\n"
    "  fun f(a: Any) ? =>\n"
    "    a as (Foo, Boxed[_])";

  TEST_ERRORS_1(src, "can't use '_' as a type name");
}


TEST_F(SugarExprTest, AsDontCareRejectedInArrow)
{
  const char* src =
    "class Foo\n"
    "  fun box f(a: Any) ? =>\n"
    "    a as this->(Foo, _)";

  TEST_ERRORS_1(src, "can't use '_' as a type name");
}


TEST_F(SugarExprTest, AsDontCareRejectedInNestedArrow)
{
  const char* src =
    "class Bar\n"
    "class Foo\n"
    "  fun box f(a: Any) ? =>\n"
    "    a as (Foo, this->(Bar, _))";

  TEST_ERRORS_1(src, "can't use '_' as a type name");
}


TEST_F(SugarExprTest, AsDontCareNestedTupleEphemeralPreserved)
{
  const char* src =
    "class Bar\n"
    "class Foo\n"
    "  fun f(a: ((Foo iso, (Bar iso, U32)) | None))\n"
    "    : (Foo iso^, Bar iso^) ?\n"
    "  =>\n"
    "    (consume a) as (Foo iso^, (Bar iso^, _))";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleAliasedPreserved)
{
  const char* src =
    "class Foo\n"
    "  fun f[A: Any #any](a: ((Foo ref, (A, U32)) | None))\n"
    "    : (Foo ref, A!) ?\n"
    "  =>\n"
    "    a as (Foo ref, (A!, _))";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleEmptyInterfaceIsoSingleLeaf)
{
  const char* src =
    "class Foo\n"
    "  fun f(a: Any iso): Foo iso^ ? =>\n"
    "    (consume a) as (Foo iso^, (_, _))";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleEmptyInterfaceIsoConflict)
{
  const char* src =
    "class Bar\n"
    "class Foo\n"
    "  fun f(a: Any iso): (Foo iso^, Bar iso^) ? =>\n"
    "    (consume a) as (Foo iso^, (Bar iso^, _))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}


TEST_F(SugarExprTest, AsDontCareNestedTupleEmptyInterfaceTag)
{
  const char* src =
    "class Foo\n"
    "  fun f(a: Any tag): Foo tag ? =>\n"
    "    a as (Foo tag, (_, _))";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, AsDontCareNestedTupleEmptyInterfaceTagReadable)
{
  const char* src =
    "class Foo\n"
    "  fun f(a: Any tag): Foo box ? =>\n"
    "    a as (Foo box, (_, _))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}


TEST_F(SugarExprTest, AsDontCareNestedTupleTypeAliasSibling)
{
  const char* short_form =
    "class Bar\n"
    "class Baz\n"
    "type Pair is (Bar ref, Baz ref)\n"

    "class Foo\n"
    "  fun f(a: ((Pair, (U32, String)) | None)): (Bar, Baz) ? =>\n"
    "    a as (Pair, (_, _))";

  const char* full_form =
    "class Bar\n"
    "class Baz\n"
    "type Pair is (Bar ref, Baz ref)\n"

    "class ref Foo\n"
    "  fun box f(a: ((Pair, (U32, String)) | None)): (Bar, Baz) ? =>\n"
    "    match a\n"
    "    | (($let $1: Bar ref, $let $2: Baz ref), (_, _)) =>\n"
    "      (consume $1, consume $2)\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_AS_EQUIV(short_form, full_form);
}


static bool contains_string(ast_t* ast, const char* value)
{
  if((ast_id(ast) == TK_STRING) && (strcmp(ast_name(ast), value) == 0))
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(contains_string(child, value))
      return true;
  }

  return false;
}


TEST_F(SugarExprTest, StringConcatChainFoldsForStringReceivers)
{
  const char* receivers[] = {"param", "field", "alias", "typeparam", "caps",
    "viewpoint", "isect", NULL};

  // The test builtin's String has no add method.
  set_builtin(NULL);

  std::string start =
    "type S is String\n"
    "interface HasAdd\n"
    "  fun box add(that: String box): Stringable\n"
    "class Foo[A: String val, I: (HasAdd val & String val)]\n"
    "  let field: String = \"\"\n";
  std::string chains = start;
  std::string folded = start;

  for(const char** receiver = receivers; *receiver != NULL; receiver++)
  {
    std::string method = std::string("  fun f_") + *receiver +
      "(param: String, alias: S, typeparam: A,\n"
      "    caps: (String val | String box), viewpoint: this->String ref,\n"
      "    isect: I)\n"
      "    : String\n"
      "  =>\n"
      "    " + *receiver;
    chains += method + " + \"a\" + \"b\" + \"c\"\n";
    folded += method + " + \"abc\"\n";
  }

  TEST_EQUIV(chains.c_str(), folded.c_str());
}


TEST_F(SugarExprTest, StringConcatChainFoldsBetweenVariables)
{
  const char* prefix =
    "class Foo\n"
    "  fun f(x: String): String =>\n"
    "    ";
  std::string chain = std::string(prefix) +
    "\"a\" + \"b\" + x + \"c\" + \"d\" + x + \"e\" + \"f\"\n";
  std::string folded = std::string(prefix) +
    "\"ab\" + x + \"cd\" + x + \"ef\"\n";

  // The test builtin's String has no add method.
  set_builtin(NULL);
  TEST_EQUIV(chain.c_str(), folded.c_str());
}


TEST_F(SugarExprTest, StringConcatChainFoldsThroughParentheses)
{
  // The test builtin's String has no add method.
  set_builtin(NULL);
  TEST_EQUIV(
    "class Foo\n"
    "  fun f(x: String): String => (x + \"a\") + \"b\"\n",
    "class Foo\n"
    "  fun f(x: String): String => x + \"ab\"\n");
}


TEST_F(SugarExprTest, StringConcatChainKeepsWrittenCalls)
{
  const char* src =
    "class Log\n"
    "  fun add(s: String): Log => Log\n"

    "interface HasPartial\n"
    "  fun box add_partial(that: String box): String ?\n"

    "class Generic\n"
    "  fun add[A: Stringable val](a: A): Generic => Generic\n"

    "class Other\n"
    "  fun add(that: String box): String iso^ => that.clone()\n"

    "class Foo\n"
    "  fun explicit_call(x: String): String => x.add(\"a\") + \"b\"\n"
    "  fun other_type(x: Log): Log => x + \"a\" + \"b\"\n"
    "  fun parentheses(x: Log): Log => (x + \"a\") + \"b\"\n"
    "  fun union_type(x: (String | Other)): String => x + \"a\" + \"b\"\n"
    "  fun generic(x: Generic): Generic => x + \"a\" + \"b\"\n"
    "  fun partial_first[A: (HasPartial val & String val)](x: A): String ? =>\n"
    "    x +? \"a\" + \"b\"\n"
    "  fun inner_not_literal(x: String): String => x + x + \"b\"\n"
    "  fun outer_not_literal(x: String): String => x + \"a\" + x\n";

  // The test builtin's String has no add method.
  set_builtin(NULL);
  TEST_COMPILE(src);

  EXPECT_TRUE(contains_string(lookup_member("Foo", "explicit_call"), "a"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "explicit_call"), "b"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "other_type"), "a"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "other_type"), "b"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "parentheses"), "a"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "parentheses"), "b"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "union_type"), "a"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "union_type"), "b"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "generic"), "a"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "generic"), "b"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "partial_first"), "a"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "partial_first"), "b"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "inner_not_literal"), "b"));
  EXPECT_TRUE(contains_string(lookup_member("Foo", "outer_not_literal"), "a"));
}


TEST_F(SugarExprTest, StringConcatChainOnIntersectionKeepsResultType)
{
  // `x + "a"` has the results of the interface's add and of String.add.
  const char* src =
    "interface HasB\n"
    "  fun box add(that: String box): Stringable\n"

    "interface HasA\n"
    "  fun box add(that: String box): HasB\n"

    "interface HasVal\n"
    "  fun box add(that: String box): String val\n"

    "class Foo\n"
    "  fun other[A: (HasA val & String val)](x: A): Stringable =>\n"
    "    x + \"a\" + \"b\"\n"
    "  fun other_cap[A: (HasVal val & String val)](x: A): String iso^ =>\n"
    "    x + \"a\" + \"b\"\n";

  // The test builtin's String has no add method.
  set_builtin(NULL);
  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, StringConcatChainOnAliasedIntersectionKeepsResultType)
{
  // An infix call aliases a trn field to box. The box view of `x` finds
  // HasThis.add, not String.add, because S is a subtype of String.add's result.
  // T does the same for HasExtra.add. A String isn't an Other or an Extra, so
  // the String that String.add gives isn't an S or a T.
  const char* src =
    "interface Extra\n"
    "  fun box extra(): None\n"

    "interface Other\n"
    "  fun box other(): None\n"

    "interface HasExtra[T: (String iso & Extra iso)]\n"
    "  fun box add(that: String box): T^\n"

    "interface HasThis[S: String iso]\n"
    "  fun box add(that: this->String ref): S^\n"

    "class Foo[T: (String iso & Extra iso),\n"
    "  S: (HasExtra[T] iso & String iso & Other iso),\n"
    "  A: (HasThis[S] trn & String trn)]\n"
    "  let x: A\n"
    "  new create(x': A) => x = consume x'\n"
    "  fun ref f(): Extra => x + \"a\" + \"b\"\n";

  // The test builtin's String has no add method.
  set_builtin(NULL);
  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, StringConcatChainIgnoresUnusedDefaultArgument)
{
  // The chain is the default of the parameter that its own calls supply.
  const char* src =
    "interface HasA[A: (HasA[A] val & String val)]\n"
    "  fun add(that: String box = Make[A]() + \"a\" + \"b\"): String iso^\n"

    "primitive Make[A: Any val]\n"
    "  fun apply(): A => apply()\n"

    "class Foo[A: (HasA[A] val & String val)]\n"
    "  fun f(x: A): String => x + \"c\"\n";

  // The test builtin's String has no add method.
  set_builtin(NULL);
  TEST_COMPILE(src);

  // A lookup can report an error in a default argument when the pass succeeds.
  EXPECT_EQ(0u, errors_get_count(opt.check.errors));
}


TEST_F(SugarExprTest, StringConcatChainOnIntersectionIsNotPartial)
{
  // An A is always a String, and String.add isn't partial.
  const char* src =
    "interface HasPartial\n"
    "  fun box add(s: String box): HasPartial ?\n"

    "interface HasA\n"
    "  fun box add(s: String box): HasPartial\n"

    "class Foo\n"
    "  fun f[A: (HasA val & String val)](x: A): HasPartial =>\n"
    "    x + \"a\" + \"b\"\n";

  // The test builtin's String has no add method.
  set_builtin(NULL);
  DO(test_compile(src, "verify"));
}


TEST_F(SugarExprTest, StringConcatPartialOnLiterals)
{
  const char* src =
    "class Foo\n"
    "  fun f(): String ? => \"a\" +? \"b\"\n";

  TEST_ERRORS_1(src, "couldn't find 'add_partial' in 'String'");
}


TEST_F(SugarExprTest, StringConcatPartialAfterChain)
{
  const char* src =
    "class Foo\n"
    "  fun f(x: String): String ? => x + \"a\" +? \"b\"\n";

  // The test builtin's String has no add method.
  set_builtin(NULL);
  TEST_ERRORS_1(src, "couldn't find 'add_partial' in 'String'");
}


TEST_F(SugarExprTest, StringConcatChainOnResultWithoutAdd)
{
  const char* src =
    "class Log\n"
    "  fun add(s: String): None => None\n"

    "class Foo\n"
    "  fun f(x: Log) => x + \"a\" + \"b\"\n";

  TEST_ERRORS_1(src, "couldn't find 'add' in 'None'");
}


TEST_F(SugarExprTest, ParenthesesAroundAReceiverChangeNothing)
{
  // Each receiver, and a use of it. The last `@` stands for the receiver.
  const char* cases[][2] =
  {
    {"C", "@.create()"},
    {"C", "@.other(1)"},
    {"C", "@.get()"},
    {"C", "@~create()"},
    {"C", "@~get()"},
    {"C", "@.>set()"},
    {"C", "@(1)"},
    {"C", "@()"},
    {"C", "@.bare()"},
    {"C", "@~bare()"},
    {"C", "@ + 1"},
    {"C", "@(1) = 2"},
    {"C", "@.gen[U8](1)"},
    {"NoCreate", "@.make()"},
    {"G[U8]", "@.create()"},
    {"G", "@[U8].create()"},
    {"A", "@.create()"},
    {"A", "@.get()"},
    {"Alias", "@.create()"},
    {"c", "@.get()"},
    {"c", "@.i"},
    {"c.next()", "@.get()"},
    {"c.>set()", "@.get()"},
    {"c.get", "@()"},
    {"c.>set", "@()"},
    {"p.create", "@()"},
    {"c.gen[U8]", "@(1)"},
    {"c.gen", "@(c.i)"},
    {"Infer", "@(c.i)"},
    {"Infer", "@.create(c.i)"},
    {"Infer.other", "@(c.i)"},
    {"t._1", "@.get()"},
    {"this", "@.m()"},
    {"[as U8: 1]", "@.values()"},
    {"l", "@.get()"},
    {"l", "@.i"},
    {"v", "@.get()"},
    {"v", "@.i"},
    {"c", "@~get()"},
    {"this", "@~m()"},
    {"C", "-@"},
    {"C", "not @"},
    {"C", "@ffi(addressof @.bare)"}
  };

  const char* prefix =
    "use @ffi[None](...)\n"
    "type Alias is C\n"

    "class C\n"
    "  var i: U8 = 0\n"
    "  new create(n: U8 = 0) => None\n"
    "  new other(n: U8) => None\n"
    "  fun get(): U8 => 0\n"
    "  fun next(): C => C\n"
    "  fun ref set() => None\n"
    "  fun apply(n: U8 = 0): U8 => n\n"
    "  fun update(n: U8, value: U8) => None\n"
    "  fun add(n: U8): U8 => n\n"
    "  fun neg(): U8 => 0\n"
    "  fun op_not(): U8 => 0\n"
    "  fun gen[T: Any val](t: T) => None\n"
    "  fun @bare(): U8 => 0\n"

    "class NoCreate\n"
    "  new make() => None\n"

    "class G[T: Any val]\n"
    "  new create() => None\n"

    "class Infer[T: Any val]\n"
    "  new create(t: T) => None\n"
    "  new other(t: T) => None\n"

    "interface Makeable\n"
    "  new create()\n"
    "  fun get(): U8\n"

    "class Foo\n"
    "  fun m() => None\n"
    "  fun f[A: Makeable ref](c: C ref, p: C ref, t: (C ref, U8)) =>\n"
    "    let l: C ref = c\n"
    "    var v: C ref = c\n"
    "    ";

  for(auto& test : cases)
  {
    std::string use(test[1]);
    size_t at = use.rfind('@');
    std::string before = std::string(prefix) + use.substr(0, at);
    std::string after = use.substr(at + 1) + "\n    None\n";
    std::string receiver(test[0]);
    std::string bare = before + receiver + after;
    std::string once = before + "(" + receiver + ")" + after;
    std::string twice = before + "((" + receiver + "))" + after;

    SCOPED_TRACE(receiver + " in " + use);
    TEST_EQUIV(once.c_str(), bare.c_str());
    TEST_EQUIV(twice.c_str(), bare.c_str());
  }
}


TEST_F(SugarExprTest, ParenthesesAroundASequenceMakeAValue)
{
  // The receiver is the value of the sequence, a C that create() makes.
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  new other() => None\n"

    "class Foo\n"
    "  fun f(): C => (None; C).other()\n";

  const char* expect =
    "class C\n"
    "  new create() => None\n"
    "  new other() => None\n"

    "class Foo\n"
    "  fun f(): C => (None; C.create()).other()\n";

  TEST_EQUIV(src, expect);
}


TEST_F(SugarExprTest, ParenthesesAroundAnUntypedArrayLiteralReceiver)
{
  const char* src =
    "class Foo\n"
    "  fun f(): Iterator[U8] => ([1; 2]).values()\n";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, NoConstructorShorthandThroughParentheses)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  new gen[T: Any val](t: T) => None\n"

    "class Foo\n"
    "  fun once() => let x: C = (x).create()\n"
    "  fun twice() => let x: C = ((x)).create()\n"
    "  fun generic() => let x: C = (x).gen[None](None)\n";

  const char* own = "can't use 'x' inside its own initialiser";
  const char* errs[] = {own, own, own, NULL};
  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(SugarExprTest, NoConstructorShorthandThroughParenthesizedVar)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"

    "class Foo\n"
    "  fun unassigned() =>\n"
    "    var x: C iso\n"
    "    x = (x).create()\n"
    "  fun consumed() =>\n"
    "    var x: C iso = C\n"
    "    let y = consume x\n"
    "    (x).create()\n";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    "can't use a consumed local or field in an expression", NULL};
  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(SugarExprTest, NoConstructorShorthandThroughAParenthesizedMethod)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  new gen[T: Any val](t: T) => None\n"

    "class Foo\n"
    "  fun once() => let x: C = (x.create)()\n"
    "  fun generic() => let x: C = (x.gen[None])(None)\n"
    "  fun qualified() => let x: C = (x.gen)[None](None)\n";

  const char* own = "can't use 'x' inside its own initialiser";
  const char* errs[] = {own, own, own, NULL};
  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(SugarExprTest, NoConstructorShorthandThroughAParenthesizedFieldMethod)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"

    "class Foo\n"
    "  var x: C\n"
    "  new create() => x = (x.create)()\n"
    "  new other() => x = (this.x.create)()\n"
    "  new nested() => x = ((this).x.create)()\n";

  const char* undefined = "can't use an undefined variable in an expression";
  const char* errs[] = {undefined, undefined, undefined, NULL};
  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(SugarExprTest, NoConstructorShorthandThroughAParenthesizedApply)
{
  // `(x)()` calls `apply`, which is a constructor here.
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  new apply() => None\n"
    "class G\n"
    "  new create() => None\n"
    "  new apply[T: Any val](t: T) => None\n"

    "class Foo\n"
    "  var c: C\n"
    "  new create() => c = (c)()\n"
    "  new other() => c = (this.c)()\n"
    "  new nested() => c = (this).c()\n"
    "  fun local() => let x: C = (x)()\n"
    "  fun inferred() => let x: G = (x)(None)\n"
    "  fun generic() => let x: G = (x)[None](None)\n"

    "class Bar\n"
    "  var g: G\n"
    "  new create() => g = (this).g[None](None)\n";

  const char* u = "can't use an undefined variable in an expression";
  const char* own = "can't use 'x' inside its own initialiser";
  const char* errs[] = {u, u, u, u, own, own, own, NULL};
  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(SugarExprTest, ApplyConstructorOnAnAssignedParenthesizedReceiver)
{
  const char* src =
    "class val C\n"
    "  new val create() => None\n"
    "  new val apply() => None\n"

    "class Foo\n"
    "  let c: C = C.create()\n"
    "  fun local(): C => let x: C = C.create(); (x)()\n"
    "  fun field(): C => (c)()\n"
    "  fun ref this_field(): C => recover val (this).c() end\n";

  DO(test_compile(src, "verify"));
}


TEST_F(SugarExprTest, ParenthesizedPartialApplicationIsNotCalled)
{
  // Without the parentheses, each of these makes a lambda and calls nothing.
  const char* src =
    "class C\n"
    "  fun get(): U8 => 0\n"
    "  fun gen[T: Any val](t: T) => None\n"

    "class Foo\n"
    "  fun plain(c: C) => (c~get)()\n"
    "  fun generic(c: C) => (c~gen[None])(None)\n"
    "  fun qualified(c: C) => (c~gen)[None](None)\n";

  const char* uncalled = "can't reference a method without calling it";
  const char* errs[] = {uncalled, uncalled, uncalled, NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(SugarExprTest, NoConstructorShorthandThroughParenthesizedField)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"

    "class Foo\n"
    "  var x: C\n"
    "  new create() => x = (x).create()\n"
    "  new other() => x = (this.x).create()\n"
    "  new nested() => x = ((this).x).create()\n";

  const char* undefined = "can't use an undefined variable in an expression";
  const char* errs[] = {undefined, undefined, undefined, NULL};
  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(SugarExprTest, NoConstructorShorthandThroughParenthesizedThis)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"

    "class Foo\n"
    "  var x: C\n"
    "  new create() => x = (this).x.create()\n"
    "  new nested() => x = ((this)).x.create()\n";

  const char* undefined = "can't use an undefined variable in an expression";
  const char* errs[] = {undefined, undefined, NULL};
  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(SugarExprTest, ConstructorOnAnAssignedParenthesizedReceiver)
{
  const char* src =
    "class val C\n"
    "  new val create() => None\n"
    "  new val gen[T: Any val](t: T) => None\n"
    "class Foo\n"
    "  let f: C = C\n"
    "  fun local(): C => let x: C = C; (x).create()\n"
    "  fun method(): C => let x: C = C; (x.create)()\n"
    "  fun generic(): C => let x: C = C; (x.gen[None])(None)\n"
    "  fun qualified(): C => let x: C = C; (x.gen)[None](None)\n"
    "  fun field(): C => (f).create()\n"
    "  fun this_field(): C => (this.f).create()\n"
    "  fun nested(): C => ((this).f).create()\n";

  DO(test_compile(src, "verify"));
}


TEST_F(SugarExprTest, ConstructorOnAnAssignedFieldOfParenthesizedThis)
{
  // The field is assigned, so each call is an ordinary constructor call.
  const char* src =
    "class val C\n"
    "  new val create() => None\n"
    "primitive P\n"
    "class InRecover\n"
    "  let c: C = C\n"
    "  fun ref f(): C => recover val (this).c.create() end\n"
    "class InFinal\n"
    "  let p: P = P\n"
    "  fun _final() => (this).p.create()\n"
    "class InConstructor\n"
    "  let c: C\n"
    "  let d: C\n"
    "  new create() =>\n"
    "    c = C\n"
    "    d = (this).c.create()\n";

  DO(test_compile(src, "verify"));
}


TEST_F(SugarExprTest, ParenthesesThatDeclareALocalStay)
{
  // The parentheses are the scope of `a`. Without them, this is an error
  // because the array uses the value that `a` had before.
  const char* src =
    "class Foo\n"
    "  fun f(): Iterator[U8] => ([let a: U8 = 1; 2]).values()\n";

  TEST_ERRORS_1(src, "Cannot look up member values on a literal");
}


TEST_F(SugarExprTest, ParenthesesKeepANumberOutOfRange)
{
  const char* src =
    "class Foo\n"
    "  fun plain(): I8 => -128\n"
    "  fun parentheses(): I8 => -(128)\n";

  TEST_ERRORS_1(src, "Literal value is out of range for type (I8)");
}


TEST_F(SugarExprTest, ParenthesizedThisInAConstructor)
{
  const char* src =
    "class Inner\n"
    "  var n: U8 = 0\n"
    "  new create() => None\n"
    "class Foo\n"
    "  var s: U8\n"
    "  var t: U8\n"
    "  embed e: Inner\n"
    "  new create() =>\n"
    "    (this).s = 1\n"
    "    t = (this).s\n"
    "    (this).e = Inner\n"
    "    (this).e.n = 2\n";

  DO(test_compile(src, "verify"));
}


TEST_F(SugarExprTest, ParenthesizedThisInARecoverInAConstructor)
{
  // `t` is undefined, so `this` is incomplete.
  const char* src =
    "class Foo\n"
    "  var s: U8\n"
    "  var t: U8\n"
    "  new create() =>\n"
    "    s = 1\n"
    "    t = recover val (this).s end\n";

  DO(test_compile(src, "verify"));
}


TEST_F(SugarExprTest, ParenthesizedThisCantReadAnUndefinedField)
{
  const char* src =
    "class Foo\n"
    "  var s: U8\n"
    "  var t: U8\n"
    "  new create() =>\n"
    "    t = (this).s\n"
    "    s = 1\n";

  const char* errs[] =
    {"can't use an undefined variable in an expression", NULL};
  DO(test_expected_errors(src, "verify", errs));
}


TEST_F(SugarExprTest, MatchExhaustivePrimitiveWhoseEqDoesNotTakeIt)
{
  const char* src =
    "trait val Tr\n"
    "primitive P\n"
    "  fun eq(that: Tr val): Bool => this is that\n"
    "  fun ne(that: Tr val): Bool => not eq(that)\n"
    "class val Q is Tr\n"
    "primitive Test\n"
    "  fun f(b: Bool) =>\n"
    "    let x: (P | Tr val) = if b then P else Q end\n"
    "    match \\exhaustive\\ x\n"
    "    | P => None\n"
    "    | let q: Tr val => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "match marked \\exhaustive\\ is not exhaustive");
}


TEST_F(SugarExprTest, MatchExhaustivePrimitiveWhoseEqDependsOnATypeArgument)
{
  // K's case takes each K[A] only if K's eq takes K[A] for each type argument.
  struct
  {
    const char* constraint;
    const char* eq_param;
    bool exhaustive;
  } cases[] = {
    {"Any val", "A", false},
    {"Any val", "(A | None)", false},
    {"Any val", "(D ref | A)", false},
    {"Any val", "OrNone[A]", false},
    {"Any box", "A", false},
    {"Any tag", "A", false},
    {"Any #share", "A", false},
    {"T val", "A", false},
    {"(K[A] | None)", "A", false},
    {"Any val", "K[A]", true},
    {"Any val", "Any val", true},
    {"Any val", "(A | K[A])", true},
    {"Any val", "(T val | A)", true},
    {"Any val", "OrNone[K[A]]", true},
    {"D #read", "A->T box", true},
    {"D #read", "A->T tag", true}};

  struct { const char* operand; const char* cases; } matches[] = {
    {"K[A]", "| K[A] => None"},
    {"(K[A], Bool)", "| (K[A], true) => None | (K[A], false) => None"},
    {"(Bool, (K[A], U8))", "| (_, (K[A], _)) => None"}};

  for(auto& c : cases)
  for(auto& m : matches)
  for(bool specialized : {false, true})
  {
    std::string eq = std::string("  fun eq(that: ") + c.eq_param + "): Bool ";
    std::string src =
      "trait T\n"
      "class D\n"
      "type OrNone[A: Any val] is (A | None)\n"
      "primitive K[A: " + std::string(c.constraint) + "] is T\n" +
      (specialized ? eq + "iftype A <: Any val => this is that\n" : "") +
      eq + "=> this is that\n"
      "  fun ne(that: " + c.eq_param + "): Bool => true\n"
      "primitive Test\n"
      "  fun f[A: " + c.constraint + "](x: " + m.operand + ") =>\n"
      "    match \\exhaustive\\ x\n"
      "    " + m.cases + "\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.exhaustive)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      TEST_ERRORS_1(src.c_str(),
        "match marked \\exhaustive\\ is not exhaustive");
    }
  }
}


TEST_F(SugarExprTest, MatchExhaustivePrimitiveWhoseEqDependsOnThis)
{
  // What eq takes depends on the capability that the pattern has, on the
  // viewpoint that it's seen through, and on all the members of a union.
  struct
  {
    const char* typeparams;
    const char* param;
    const char* value; // The type argument of the value.
    const char* pattern;
    bool exhaustive;
  } cases[] = {
    {"", "k: K[D box] val", "D box", "k", false},
    {"", "k: K[D box] box", "D box", "k", true},
    {"", "k: K[D val] val", "D val", "k", true},
    // For a union, `this` is a box.
    {"", "k: (K[D ref] ref | K[D ref] val)", "D ref", "k", false},
    {"", "k: (K[D ref] val | K[D ref] ref)", "D ref", "k", false},
    {"", "k: (K[D box] ref | K[D box] val)", "D box", "k", true},
    {"", "k: (K[D box] val | K[D box] ref)", "D box", "k", true},
    {"", "k: Both[D ref]", "D ref", "k", false},
    {"", "k: Both[D val]", "D val", "k", true},
    // A field also depends on the capability of the object that holds it.
    {"", "h: Holder[D box] val", "D box", "h.k", false},
    {"", "h: Holder[D box] ref", "D box", "h.k", true},
    {"", "h: Holder[D val] val", "D val", "h.k", true},
    {"[H: Holder[D box] #read]", "h: H", "D box", "h.k", false},
    {"[H: Holder[D val] #read]", "h: H", "D val", "h.k", true},
    {"[A: D val]", "h: Holder[A] box", "A", "h.k", true},
    {"[A: D #read]", "h: Holder[A] box", "A", "h.k", false}};

  // The operand and the pattern can be in a tuple.
  struct
  {
    const char* type_before;
    const char* pattern_before;
    const char* type_after;
    const char* pattern_after;
  } tuples[] = {
    {"", "", "", ""},
    {"(U8, ", "(_, ", ")", ")"},
    {"((", "((", ", U8), U8)", ", _), _)"}};

  for(auto& c : cases)
  for(auto& t : tuples)
  for(bool with_this : {true, false})
  {
    std::string src =
      "class D\n"
      "primitive K[A]\n"
      "  fun eq(that: (K[" + std::string(with_this ? "this->A" : "A") +
      "] box | String)): Bool =>\n"
      "    this is that\n"
      "type Both[A] is (K[A] ref | K[A] val)\n"
      "class Holder[A]\n"
      "  let k: K[A] box = K[A]\n"
      "primitive Test\n"
      "  fun f" + c.typeparams + "(" + c.param + ", x: " + t.type_before +
      "(K[" + c.value + "] val | String)" + t.type_after + ") =>\n"
      "    match \\exhaustive\\ x\n"
      "    | " + t.pattern_before + c.pattern + t.pattern_after + " => None\n"
      "    | " + t.pattern_before + "let s: String" + t.pattern_after +
      " => None\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.exhaustive || !with_this)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      TEST_ERRORS_1(src.c_str(),
        "match marked \\exhaustive\\ is not exhaustive");
    }
  }
}


// A `this` in a `fun box` can be a val, so its field can be seen as a val.
TEST_F(SugarExprTest, MatchExhaustivePrimitiveFieldSeenThroughThis)
{
  const char* src =
    "class D\n"
    "primitive K[A]\n"
    "  fun eq(that: K[this->A] box): Bool => this is that\n"
    "class Holder\n"
    "  let k: K[D box] box = K[D box]\n"
    "  let v: K[D val] box = K[D val]\n"
    "  fun good(x: K[D val] val) =>\n"
    "    match \\exhaustive\\ x | v => None end\n"
    "  fun bad(x: K[D box] val) =>\n"
    "    match \\exhaustive\\ x | k => None end\n";

  TEST_ERRORS_1(src, "match marked \\exhaustive\\ is not exhaustive");
  DO(check_error_at(0, 10, 5));
}


// When the guard of the specialization holds, K[U8] and K[A] are the same type.
TEST_F(SugarExprTest, MatchExhaustivePrimitiveWhoseSpecializationNamesAType)
{
  const char* src =
    "primitive K[A]\n"
    "  fun eq(that: K[U8] box): Bool iftype A <: U8 => this is that\n"
    "  fun eq(that: K[A] box): Bool => this is that\n"
    "primitive Test\n"
    "  fun f[A](x: K[A]) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | K[A] => None\n"
    "    end\n";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustivePrimitiveWithAnotherCapability)
{
  // A K tag isn't a T box, but the value that the match passes to eq is.
  const char* src =
    "trait T\n"
    "primitive K is T\n"
    "  fun tag eq(that: T box): Bool => this is that\n"
    "  fun tag ne(that: T box): Bool => not eq(that)\n"
    "primitive Test\n"
    "  fun f(x: K box, k: K tag) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | k => None\n"
    "    end\n";

  TEST_COMPILE(src);
}


TEST_F(SugarExprTest, MatchExhaustiveUnionOfOnePrimitive)
{
  struct
  {
    const char* operand;
    const char* pattern;
    bool exhaustive;
  } cases[] =
  {
    {"K", "(K ref | K val)", true},
    {"K", "(K val | K ref)", true},
    {"K", "Both", true},
    {"G[K]", "(G[K] ref | G[Other] val)", true},
    {"(K | L)", "(K ref | L val)", false},
    {"(G[K] | G[L])", "(G[K] ref | G[L] val)", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("trait val Same\n"
      "  fun tag eq(that: Any tag): Bool => this is that\n"
      "  fun tag ne(that: Any tag): Bool => not eq(that)\n"
      "primitive K is Same\n"
      "primitive L is Same\n"
      "type Other is K\n"
      "type Both is (K ref | K val)\n"
      "primitive G[A: Any val] is Same\n"
      "primitive Test\n"
      "  fun f(x: ") + c.operand + ", k: " + c.pattern + ") =>\n"
      "    match \\exhaustive\\ x\n"
      "    | k => None\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.exhaustive)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(),
        "match marked \\exhaustive\\ is not exhaustive");
    }
  }
}


TEST_F(SugarExprTest, MatchExhaustivePrimitiveWhoseTraitHasTheEq)
{
  const char* src =
    "trait val Eq[T: Any val]\n"
    "  fun eq(that: T): Bool => this is that\n"
    "  fun ne(that: T): Bool => true\n"
    "primitive Own[A: Any val] is Eq[Own[A]]\n"
    "primitive Other[A: Any val] is Eq[A]\n"
    "primitive Test\n"
    "  fun own[A: Any val](x: Own[A]) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | Own[A] => None\n"
    "    end\n"
    "  fun other[A: Any val](x: Other[A]) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | Other[A] => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "match marked \\exhaustive\\ is not exhaustive");
  DO(check_error_at(0, 12, 5));
}


TEST_F(SugarExprTest, MatchExhaustivePrimitiveWithSpecializedEq)
{
  const char* src =
    "primitive P[A: Any val]\n"
    "  fun eq(that: P[A]): Bool iftype A <: U8 => false\n"
    "  fun eq(that: P[A]): Bool => this is that\n"
    "  fun ne(that: P[A]): Bool => not eq(that)\n"
    "class val Q\n"
    "primitive Test\n"
    "  fun f(x: (P[U8] | Q)) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | P[U8] => None\n"
    "    | let q: Q => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "match marked \\exhaustive\\ is not exhaustive");
}


TEST_F(SugarExprTest, MatchPrimitiveWhoseEqDoesNotTakeOneValue)
{
  const char* src =
    "primitive Zero\n"
    "  fun eq(): Bool => true\n"
    "  fun ne(): Bool => false\n"
    "primitive Two\n"
    "  fun eq(that: Two, more: U8): Bool => this is that\n"
    "  fun ne(that: Two, more: U8): Bool => not eq(that, more)\n"
    "primitive Test\n"
    "  fun none_taken(x: (Zero | U8)) =>\n"
    "    match x\n"
    "    | Zero => None\n"
    "    | let n: U8 => None\n"
    "    end\n"
    "  fun two_taken(x: (Two | U8)) =>\n"
    "    match x\n"
    "    | Two => None\n"
    "    | let n: U8 => None\n"
    "    end\n";

  TEST_ERRORS_2(src,
    "eq must take a single argument when pattern matching",
    "eq must take a single argument when pattern matching");
  DO(check_error_at(0, 10, 7));
  DO(check_error_at(1, 15, 7));
}


TEST_F(SugarExprTest, MatchSequencePatternBoolNotCoveredValue)
{
  const char* src =
    "primitive Test\n"
    "  fun side_effect() => None\n"
    "  fun f(b: Bool) =>\n"
    "    let r: U32 = match b\n"
    "    | (side_effect(); true) => 1\n"
    "    end\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SugarExprTest, MatchSequencePatternExhaustiveBoolNotCovered)
{
  const char* src =
    "primitive Test\n"
    "  fun side_effect() => None\n"
    "  fun f(b: Bool) =>\n"
    "    match \\exhaustive\\ (false, U32(1))\n"
    "    | (true; true, let x: U32) => None\n"
    "    end\n"
    "    match \\exhaustive\\ b\n"
    "    | (side_effect(); true) => None\n"
    "    end\n";

  TEST_ERRORS_2(src,
    "match marked \\exhaustive\\ is not exhaustive",
    "match marked \\exhaustive\\ is not exhaustive");
  DO(check_error_at(0, 4, 5));
  DO(check_error_at(1, 7, 5));
}
