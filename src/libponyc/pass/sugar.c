#include "sugar.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/printbuf.h"
#include "../pass/scope.h"
#include "../pass/syntax.h"
#include "../pkg/ifdef.h"
#include "../pkg/package.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/sanitise.h"
#include "../type/subtype.h"
#include "../type/viewpoint.h"
#include "../ast/stringtab.h"
#include "../ast/token.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdio.h>
#include <string.h>


static ast_t* make_runtime_override_defaults(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);

  // set it as a bare function
  token_id cap = TK_AT;

  BUILD(runtime_override_defaults, ast,
    NODE(TK_FUN, AST_SCOPE
      NODE(cap)
      ID("runtime_override_defaults")  // name
      NONE          // typeparams
      NODE(TK_PARAMS, NODE(TK_PARAM, NICE_ID("$rto", "rto") NODE(TK_NOMINAL, ID("$0") ID("RuntimeOptions") NONE NONE NONE) NONE))          // params
      NONE          // return type
      NONE          // guard
      NONE          // error
      NODE(TK_SEQ, NODE(TK_TRUE))
      NONE
      ));

  return runtime_override_defaults;
}

static ast_t* make_create(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);

  // Default constructors on classes can be iso, on actors they must be tag
  token_id cap = TK_NONE;

  switch(ast_id(ast))
  {
    case TK_STRUCT:
    case TK_CLASS:
      cap = TK_ISO;
      break;

    default: {}
  }

  BUILD(create, ast,
    NODE(TK_NEW, AST_SCOPE
      NODE(cap)
      ID("create")  // name
      NONE          // typeparams
      NONE          // params
      NONE          // return type
      NONE          // guard
      NONE          // error
      NODE(TK_SEQ, NODE(TK_TRUE))
      NONE
      ));

  return create;
}


bool has_member(ast_t* members, const char* name, pass_opt_t* opt)
{
  name = stringtab(opt->strtab, name);
  ast_t* member = ast_child(members);

  while(member != NULL)
  {
    ast_t* id;

    switch(ast_id(member))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        id = ast_child(member);
        break;

      case TK_METHODGROUP:
        id = ast_childidx(ast_child(member), 1);
        break;

      default:
        id = ast_childidx(member, 1);
        break;
    }

    if(ast_name(id) == name)
      return true;

    member = ast_sibling(member);
  }

  return false;
}


static void add_default_runtime_override_defaults_method(ast_t* ast,
  pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  ast_t* members = ast_childidx(ast, 4);

  // If have no @runtime_override_defaults method, add one.
  if(has_member(members, "runtime_override_defaults", opt))
    return;

  ast_append(members, make_runtime_override_defaults(ast, opt));
}


static void add_default_constructor(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  ast_t* members = ast_childidx(ast, 4);

  // If we have no constructors and no "create" member, add a "create"
  // constructor.
  if(has_member(members, "create", opt))
    return;

  ast_t* member = ast_child(members);

  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_NEW:
        return;

      default: {}
    }

    member = ast_sibling(member);
  }

  ast_append(members, make_create(ast, opt));
}


static ast_result_t sugar_file(pass_opt_t* opt, ast_t* ast)
{
  ast_t* docstring = ast_child(ast);

  ast_t* module = ast_parent(ast);
  pony_assert(ast_id(module) == TK_MODULE);

  if(strcmp(module_name(module), "$0") != 0)
  {
    // Every file not in builtin has an implicit use builtin command.
    // Since builtin is always the first module processed it is $0.
    BUILD(builtin, ast,
      NODE(TK_USE,
      NONE
      STRING(stringtab(opt->strtab, "builtin"))
      NONE));

    ast_add(ast, builtin);
  }

  if((docstring == NULL) || (ast_id(docstring) != TK_STRING))
    return AST_OK;

  ast_t* module_docstring = ast_childlast(module);

  if(ast_id(module_docstring) == TK_STRING)
  {
    ast_error(opt->check.errors, docstring,
      "the module already has a docstring");
    ast_error_continue(opt->check.errors, module_docstring,
      "the existing docstring is here");
    return AST_ERROR;
  }

  ast_append(module, docstring);
  ast_remove(docstring);
  return AST_OK;
}


static void sugar_docstring(ast_t* ast)
{
  pony_assert(ast != NULL);

  AST_GET_CHILDREN(ast, cap, id, type_params, params, return_type,
    guard, error, body, docstring);

  if(ast_id(docstring) == TK_NONE)
  {
    ast_t* first = ast_child(body);

    // First expression in body is a docstring if it is a string literal and
    // there are any other expressions in the body sequence
    if((first != NULL) &&
      (ast_id(first) == TK_STRING) &&
      (ast_sibling(first) != NULL))
    {
      ast_pop(body);
      ast_replace(&docstring, first);
    }
  }
}


static ast_result_t sugar_entity(pass_opt_t* opt, ast_t* ast, bool add_create,
  token_id def_def_cap)
{
  AST_GET_CHILDREN(ast, id, typeparams, defcap, traits, members);

  if(ast_name(id) == stringtab(opt->strtab, "Main"))
    add_default_runtime_override_defaults_method(ast, opt);

  if(add_create)
    add_default_constructor(ast, opt);

  if(ast_id(defcap) == TK_NONE)
    ast_setid(defcap, def_def_cap);

  // Build a reverse sequence of all field initialisers.
  BUILD(init_seq, members, NODE(TK_SEQ));
  ast_t* member = ast_child(members);

  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_FLET:
      case TK_FVAR:
      case TK_EMBED:
      {
        AST_GET_CHILDREN(member, f_id, f_type, f_init);

        if(ast_id(f_init) != TK_NONE)
        {
          // Replace the initialiser with TK_NONE.
          ast_swap(f_init, ast_from(f_init, TK_NONE));

          // A field initialiser isn't nested in the constructor that it is
          // moved into.
          BUILD(marked_init, f_init,
            NODE(TK_SEQ,
              TREE(f_init)));
          ast_add_internal_annotation(marked_init, TYPE_FIELD_INIT_ANNOTATION,
            opt->strtab);

          // id = init
          BUILD(init, member,
            NODE(TK_ASSIGN,
              NODE(TK_REFERENCE, TREE(f_id))
              TREE(marked_init)));

          ast_add(init_seq, init);
        }
        break;
      }

      default: {}
    }

    member = ast_sibling(member);
  }

  // Add field initialisers to all constructors.
  if(ast_child(init_seq) != NULL)
  {
    member = ast_child(members);

    while(member != NULL)
    {
      switch(ast_id(member))
      {
        case TK_NEW:
        {
          AST_GET_CHILDREN(member, n_cap, n_id, n_typeparam, n_params,
            n_result, n_guard, n_partial, n_body);

          pony_assert(ast_id(n_body) == TK_SEQ);

          sugar_docstring(member);

          ast_t* init = ast_child(init_seq);

          while(init != NULL)
          {
            ast_add(n_body, init);
            init = ast_sibling(init);
          }
          break;
        }

        default: {}
      }

      member = ast_sibling(member);
    }
  }

  ast_free_unattached(init_seq);
  return AST_OK;
}


static ast_result_t sugar_typeparam(ast_t* ast)
{
  AST_GET_CHILDREN(ast, id, constraint);

  if(ast_id(constraint) == TK_NONE)
  {
    REPLACE(&constraint,
      NODE(TK_NOMINAL,
        NONE
        TREE(id)
        NONE
        NONE
        NONE));
  }

  return AST_OK;
}


static ast_result_t check_params(pass_opt_t* opt, ast_t* params)
{
  pony_assert(params != NULL);
  ast_result_t result = AST_OK;

  // Check each parameter.
  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_ELLIPSIS)
      continue;

    AST_GET_CHILDREN(p, id, type, def_arg);

    if(ast_id(id) != TK_ID)
    {
      ast_error(opt->check.errors, p, "expected parameter name");
      result = AST_ERROR;
    }
    else if(!is_name_internal_test(ast_name(id)) && !check_id_param(opt, id))
    {
      result = AST_ERROR;
    }

    if(ast_id(type) == TK_NONE)
    {
      ast_error(opt->check.errors, type, "expected parameter type");
      result = AST_ERROR;
    }
  }

  return result;
}


static ast_result_t check_method(pass_opt_t* opt, ast_t* method)
{
  pony_assert(method != NULL);

  ast_result_t result = AST_OK;
  ast_t* params = ast_childidx(method, 3);
  result = check_params(opt, params);

  return result;
}


static ast_result_t sugar_new(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result);

  // Return type default to ref^ for classes, val^ for primitives, and
  // tag^ for actors.
  if(ast_id(result) == TK_NONE)
  {
    token_id tcap = ast_id(cap);

    if(tcap == TK_NONE)
    {
      switch(ast_id(opt->check.frame->type))
      {
        case TK_PRIMITIVE: tcap = TK_VAL; break;
        case TK_ACTOR: tcap = TK_TAG; break;
        default: tcap = TK_REF; break;
      }

      ast_setid(cap, tcap);
    }

    ast_replace(&result, type_for_this(opt, ast, tcap, TK_EPHEMERAL));
  }

  sugar_docstring(ast);
  return check_method(opt, ast);
}


static ast_result_t sugar_be(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;

  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result, guard, can_error,
    body);
  ast_setid(cap, TK_TAG);

  if(ast_id(result) == TK_NONE)
  {
    // Return type is None.
    ast_t* type = type_sugar(ast, NULL, "None", opt);
    ast_replace(&result, type);
  }

  sugar_docstring(ast);
  return check_method(opt, ast);
}


void fun_defaults(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result, guard, can_error,
    body, docstring);

  // If the receiver cap is not specified, set it to box.
  if(ast_id(cap) == TK_NONE)
    ast_setid(cap, TK_BOX);

  // If the return value is not specified, set it to None.
  if(ast_id(result) == TK_NONE)
  {
    ast_t* type = type_sugar(ast, NULL, "None", opt);
    ast_replace(&result, type);
  }

  // If the return type is None, add a None at the end of the body, unless it
  // already ends with an error or return statement
  if(is_none(result) && (ast_id(body) != TK_NONE))
  {
    ast_t* last_cmd = ast_childlast(body);

    if(ast_id(last_cmd) != TK_ERROR && ast_id(last_cmd) != TK_RETURN)
    {
      BUILD(ref, body, NODE(TK_REFERENCE, ID("None")));
      ast_append(body, ref);
    }
  }
}


static ast_result_t sugar_fun(pass_opt_t* opt, ast_t* ast)
{
  fun_defaults(ast, opt);
  sugar_docstring(ast);
  return check_method(opt, ast);
}


// If the given tree is a TK_NONE expand it to a source None
static void expand_none(ast_t* ast, bool is_scope, pass_opt_t* opt)
{
  if(ast_id(ast) != TK_NONE)
    return;

  if(is_scope)
    ast_scope(ast);

  ast_setid(ast, TK_SEQ);
  BUILD(ref, ast, NODE(TK_REFERENCE, ID("None")));
  ast_add(ast, ref);
}


static ast_result_t sugar_return(pass_opt_t* opt, ast_t* ast)
{
  ast_t* return_value = ast_child(ast);

  if((ast_id(ast) == TK_RETURN) && (ast_id(opt->check.frame->method) == TK_NEW))
  {
    pony_assert(ast_id(return_value) == TK_NONE);
    ast_setid(return_value, TK_THIS);
  } else {
    expand_none(return_value, false, opt);
  }

  return AST_OK;
}


static ast_result_t sugar_else(ast_t* ast, size_t index, pass_opt_t* opt)
{
  ast_t* else_clause = ast_childidx(ast, index);
  expand_none(else_clause, true, opt);
  return AST_OK;
}


static ast_result_t sugar_repeat(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast_id(ast) == TK_REPEAT);
  ast_t* else_clause = ast_childidx(ast, 2);

  if(ast_id(else_clause) == TK_NONE)
  {
    expand_none(else_clause, true, opt);
    ast_setflag(else_clause, AST_FLAG_UNREACHED_ELSE);
  }

  return AST_OK;
}


static ast_result_t sugar_try(ast_t* ast, pass_opt_t* opt)
{
  AST_GET_CHILDREN(ast, ignore, else_clause, then_clause);

  if(ast_id(else_clause) == TK_NONE && ast_id(then_clause) != TK_NONE)
    // Then without else means we don't require a throwable in the try block
    ast_setid(ast, TK_TRY_NO_CHECK);

  expand_none(else_clause, true, opt);
  expand_none(then_clause, true, opt);

  return AST_OK;
}


// check_partial_function_call (verify/verify_call.c) relies on the calls built
// here: `has_next()` without `?` and `next()` with `?`, on hygienic receivers.
//
// local_region (pass/refer.c) relies on every local of the `for`, its bindings
// included, staying visible only inside the code that replaces the `for`. If a
// local were visible outside it, an actor literal could consume an outer
// variable that a field initialiser never consumes.
static ast_result_t sugar_for(pass_opt_t* opt, ast_t** astp)
{
  AST_EXTRACT_CHILDREN(*astp, for_idseq, for_iter, for_body, for_else);
  ast_t* annotation = ast_consumeannotation(*astp);

  expand_none(for_else, true, opt);

  // Check if the iterator expression is a tuple (multi-iterator for loop).
  // for_iter is a TK_SEQ; if its sole child is a TK_TUPLE, we have
  // multiple iterators.
  ast_t* iter_child = ast_child(for_iter);
  bool multi = (iter_child != NULL)
    && (ast_sibling(iter_child) == NULL)
    && (ast_id(iter_child) == TK_TUPLE);

  if(multi)
  {
    // Multi-iterator for loop:
    //   for (a, b) in (iter_a, iter_b) do body else else_body end
    // desugars to:
    //   (let $1 = iter_a
    //    let $2 = iter_b
    //    while $1.has_next() and $2.has_next() do
    //      (a, b) = try ($1.next()?, $2.next()?) else break end
    //      body
    //    else else_body end)

    ast_t* iter_tuple = iter_child;
    size_t iter_count = ast_childcount(iter_tuple);
    pony_assert(iter_count >= 2);

    ast_t* outer_seq = ast_from(*astp, TK_SEQ);

    const char** iter_names =
      (const char**)ponyint_pool_alloc_size(iter_count * sizeof(const char*));

    ast_t* iter_expr = ast_child(iter_tuple);
    for(size_t i = 0; i < iter_count; i++)
    {
      iter_names[i] = module_hygienic_id(&opt->check, opt);

      ast_add_internal_annotation(iter_expr, MOVED_SUBEXPR_ANNOTATION,
        opt->strtab);

      BUILD(assign, iter_expr,
        NODE(TK_ASSIGN,
          NODE(TK_LET, NICE_ID(iter_names[i], "for loop iterator") NONE)
          TREE(iter_expr)));

      ast_append(outer_seq, assign);
      iter_expr = ast_sibling(iter_expr);
    }

    //   $1.has_next() and $2.has_next() and ...
    ast_t* first_iter_expr = ast_child(iter_tuple);

    BUILD(condition, first_iter_expr,
      NODE_ERROR_AT(TK_CALL, first_iter_expr,
        NODE(TK_DOT, NODE(TK_REFERENCE, ID(iter_names[0])) ID("has_next"))
        NONE
        NONE
        NONE));

    ast_t* cond_iter_expr = ast_sibling(first_iter_expr);
    for(size_t i = 1; i < iter_count; i++)
    {
      BUILD(next_cond, cond_iter_expr,
        NODE_ERROR_AT(TK_CALL, cond_iter_expr,
          NODE(TK_DOT, NODE(TK_REFERENCE, ID(iter_names[i])) ID("has_next"))
          NONE
          NONE
          NONE));

      BUILD(combined, condition,
        NODE(TK_AND,
          TREE(condition)
          TREE(next_cond)
          NONE));

      condition = combined;
      cond_iter_expr = ast_sibling(cond_iter_expr);
    }

    //   ($1.next()?, $2.next()?)
    ast_t* next_tuple = ast_from(first_iter_expr, TK_TUPLE);

    iter_expr = ast_child(iter_tuple);
    for(size_t i = 0; i < iter_count; i++)
    {
      BUILD(next_call, iter_expr,
        NODE(TK_SEQ,
          NODE(TK_CALL,
            NODE(TK_DOT,
              NODE(TK_REFERENCE, ID(iter_names[i]))
              ID("next"))
            NONE
            NONE
            NODE(TK_QUESTION))));

      ast_append(next_tuple, next_call);
      iter_expr = ast_sibling(iter_expr);
    }

    //   try (tuple of nexts) else break end
    BUILD(try_next, first_iter_expr,
      NODE(TK_TRY_NO_CHECK,
        NODE(TK_SEQ, AST_SCOPE
          TREE(next_tuple))
        NODE(TK_SEQ, AST_SCOPE
          NODE(TK_BREAK, NONE))
        NONE));

    sugar_try(try_next, opt);

    BUILD(while_loop, *astp,
      NODE(TK_WHILE, AST_SCOPE
        ANNOTATE(annotation)
        NODE(TK_SEQ, TREE(condition))
        NODE(TK_SEQ, AST_SCOPE
          NODE_ERROR_AT(TK_ASSIGN, for_idseq,
            TREE(for_idseq)
            TREE(try_next))
          TREE(for_body))
        TREE(for_else)));

    ast_append(outer_seq, while_loop);

    ponyint_pool_free_size(iter_count * sizeof(const char*), iter_names);

    ast_replace(astp, outer_seq);
    ast_free(for_iter);
  }
  else
  {
    const char* iter_name = module_hygienic_id(&opt->check, opt);

    BUILD(try_next, for_iter,
      NODE(TK_TRY_NO_CHECK,
        NODE(TK_SEQ, AST_SCOPE
          NODE(TK_CALL,
            NODE(TK_DOT, NODE(TK_REFERENCE, ID(iter_name)) ID("next"))
            NONE
            NONE
            NODE(TK_QUESTION)))
        NODE(TK_SEQ, AST_SCOPE
          NODE(TK_BREAK, NONE))
        NONE));

    sugar_try(try_next, opt);

    ast_add_internal_annotation(for_iter, MOVED_SUBEXPR_ANNOTATION,
      opt->strtab);

    REPLACE(astp,
      NODE(TK_SEQ,
        NODE(TK_ASSIGN,
          NODE(TK_LET, NICE_ID(iter_name, "for loop iterator") NONE)
          TREE(for_iter))
        NODE(TK_WHILE, AST_SCOPE
          ANNOTATE(annotation)
          NODE(TK_SEQ,
            NODE_ERROR_AT(TK_CALL, for_iter,
              NODE(TK_DOT, NODE(TK_REFERENCE, ID(iter_name)) ID("has_next"))
              NONE
              NONE
              NONE))
          NODE(TK_SEQ, AST_SCOPE
            NODE_ERROR_AT(TK_ASSIGN, for_idseq,
              TREE(for_idseq)
              TREE(try_next))
            TREE(for_body))
          TREE(for_else))));
  }

  return AST_OK;
}


static bool build_with_dispose(pass_opt_t* opt, ast_t* dispose_clause, ast_t* idseq)
{
  pony_assert(dispose_clause != NULL);
  pony_assert(idseq != NULL);

  if(ast_id(idseq) == TK_LET)
  {
    // Just a single variable
    ast_t* id = ast_child(idseq);
    pony_assert(id != NULL);

    // Don't cares aren't allowed
    if(is_name_dontcare(ast_name(id))) {
      ast_error(opt->check.errors, id, "_ isn't allowed for a variable in a with block");
      return false;
    }

    BUILD(dispose, idseq,
      NODE(TK_CALL,
        NODE(TK_DOT, NODE(TK_REFERENCE, TREE(id)) ID("dispose"))
        NONE
        NONE
        NONE));

    ast_add(dispose_clause, dispose);
    return true;
  }


  // We have a list of variables
  pony_assert(ast_id(idseq) == TK_TUPLE);

  bool r = true;

  for(ast_t* p = ast_child(idseq); p != NULL; p = ast_sibling(p))
  {
    pony_assert(ast_id(p) == TK_SEQ);
    ast_t* let = ast_child(p);
    if(!build_with_dispose(opt, dispose_clause, let))
      r = false;
  }

  return r;
}


// local_region (pass/refer.c) relies on every local of the `with`, its
// bindings included, staying visible only inside the code that replaces the
// `with`. If a local were visible outside it, an actor literal could consume an
// outer variable that a field initialiser never consumes.
static ast_result_t sugar_with(pass_opt_t* opt, ast_t** astp)
{
  // Initialisers and bindings run in written order; dispose() calls run in
  // reverse written order.
  ast_t* withexpr_check = ast_child(*astp);
  BUILD(disposes, *astp, NODE(TK_SEQ));
  bool ok = true;

  for(ast_t* p = ast_child(withexpr_check); p != NULL; p = ast_sibling(p))
  {
    pony_assert(ast_id(p) == TK_SEQ);
    ast_t* idseq = ast_child(p);

    if(!build_with_dispose(opt, disposes, idseq))
      ok = false;
  }

  if(!ok)
  {
    ast_free_unattached(disposes);
    return AST_ERROR;
  }

  AST_EXTRACT_CHILDREN(*astp, withexpr, body);
  ast_t* main_annotation = ast_consumeannotation(*astp);

  BUILD(replace, *astp, NODE(TK_SEQ));
  BUILD(dbody, *astp, NODE(TK_SEQ, AST_SCOPE));
  BUILD(dexit, *astp, NODE(TK_SEQ, AST_SCOPE));

  ast_t* replace_tail = NULL;
  ast_t* dbody_tail = NULL;
  ast_t* dexit_tail = NULL;

  for(ast_t* p = ast_child(withexpr); p != NULL; p = ast_sibling(p))
  {
    AST_EXTRACT_CHILDREN(p, idseq, init);
    const char* init_name = module_hygienic_id(&opt->check, opt);

    ast_add_internal_annotation(init, MOVED_SUBEXPR_ANNOTATION, opt->strtab);

    BUILD(assign, idseq,
      NODE(TK_ASSIGN,
        NODE(TK_LET, ID(init_name) NONE)
        TREE(init)));

    BUILD(local, idseq,
      NODE(TK_ASSIGN,
        TREE(idseq)
        NODE(TK_REFERENCE, ID(init_name))));

    ast_list_append(replace, &replace_tail, assign);
    ast_list_append(dbody, &dbody_tail, local);
    ast_list_append(dexit, &dexit_tail, ast_dup(local));
  }

  ast_free_unattached(withexpr);
  ast_list_append(dbody, &dbody_tail, body);

  while(ast_child(disposes) != NULL)
    ast_list_append(dexit, &dexit_tail, ast_pop(disposes));

  ast_free_unattached(disposes);

  BUILD(dblock, *astp,
    NODE(TK_DISPOSING_BLOCK,
      ANNOTATE(main_annotation)
      TREE(dbody)
      TREE(dexit)));
  ast_list_append(replace, &replace_tail, dblock);

  ast_replace(astp, replace);
  return AST_OK;
}


// Find all captures in the given pattern.
//
// local_region (pass/refer.c) relies on a capture staying visible only inside
// its case. If it were visible outside the case, an actor literal could consume
// an outer variable that a field initialiser never consumes.
static bool sugar_match_capture(pass_opt_t* opt, ast_t* pattern)
{
  switch(ast_id(pattern))
  {
    case TK_VAR:
      ast_error(opt->check.errors, pattern,
        "match captures may not be declared with `var`, use `let`");
      return false;

    case TK_LET:
    {
      AST_GET_CHILDREN(pattern, id, capture_type);

      if(ast_id(capture_type) == TK_NONE)
      {
        ast_error(opt->check.errors, pattern,
          "capture types cannot be inferred, please specify type of %s",
          ast_name(id));

        return false;
      }

      // Disallow capturing tuples.
      if(ast_id(capture_type) == TK_TUPLETYPE)
      {
        ast_error(opt->check.errors, capture_type,
          "can't capture a tuple, change this into a tuple of capture "
          "expressions");

        return false;
      }

      // Change this to a capture.
      ast_setid(pattern, TK_MATCH_CAPTURE);

      return true;
    }

    case TK_TUPLE:
    {
      // Check all tuple elements.
      bool r = true;

      for(ast_t* p = ast_child(pattern); p != NULL; p = ast_sibling(p))
      {
        if(!sugar_match_capture(opt, p))
          r = false;
      }

      return r;
    }

    case TK_SEQ:
      // Captures in a sequence must be the only element.
      if(ast_childcount(pattern) != 1)
        return true;

      return sugar_match_capture(opt, ast_child(pattern));

    default:
      // Anything else isn't a capture.
      return true;
  }
}


// local_region (pass/refer.c) relies on a local of a shared body staying
// visible only inside the cases of the `match`. If a copy took the body
// outside them, an actor literal could consume an outer variable that a field
// initialiser never consumes.
static ast_result_t sugar_case(pass_opt_t* opt, ast_t* ast)
{
  ast_result_t r = AST_OK;

  AST_GET_CHILDREN(ast, pattern, guard, body);

  if(!sugar_match_capture(opt, pattern))
    r = AST_ERROR;

  if(ast_id(body) != TK_NONE)
    return r;

  // We have no body, take a copy of the next case with a body
  ast_t* next = ast;
  ast_t* next_body = body;

  while(ast_id(next_body) == TK_NONE)
  {
    next = ast_sibling(next);
    pony_assert(next != NULL);
    pony_assert(ast_id(next) == TK_CASE);
    next_body = ast_childidx(next, 2);
  }

  ast_replace(&body, next_body);
  return r;
}


static ast_result_t sugar_update(ast_t** astp, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_ASSIGN);

  AST_GET_CHILDREN(ast, call, value);

  if(ast_id(call) != TK_CALL)
    return AST_OK;

  // We are of the form:  x(y) = z
  // Replace us with:     x.update(y where value = z)
  AST_EXTRACT_CHILDREN(call, expr, positional, named, question);

  // If there are no named arguments yet, named will be a TK_NONE.
  ast_setid(named, TK_NAMEDARGS);

  // Build a new namedarg.
  BUILD(namedarg, ast,
    NODE(TK_UPDATEARG,
      ID("value")
      NODE(TK_SEQ, TREE(value))));

  // Append the named arg to our existing list.
  ast_append(named, namedarg);

  // Replace with the update call.
  REPLACE(astp,
    NODE(TK_CALL,
      NODE(TK_DOT, TREE(expr) ID("update"))
      TREE(positional)
      TREE(named)
      TREE(question)));

  return AST_OK;
}


static ast_result_t sugar_as(pass_opt_t* opt, ast_t** astp)
{
  (void)opt;
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_AS);
  AST_GET_CHILDREN(ast, expr, type);

  if(ast_id(type) == TK_TUPLETYPE)
  {
    BUILD(new_type, type, NODE(TK_TUPLETYPE));

    for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
    {
      if(ast_id(p) == TK_NOMINAL &&
        is_name_dontcare(ast_name(ast_childidx(p, 1))))
      {
        BUILD(dontcare, new_type, NODE(TK_DONTCARETYPE));
        ast_append(new_type, dontcare);
      }
      else
        ast_append(new_type, p);
    }

    REPLACE(astp,
      NODE(TK_AS, TREE(expr) TREE(new_type)));
  }

  return AST_OK;
}


static ast_result_t sugar_binop(ast_t** astp, const char* fn_name,
  const char* fn_name_partial, pass_opt_t* opt)
{
  AST_GET_CHILDREN(*astp, left, right, question);

  ast_t* positional = ast_from(right, TK_POSITIONALARGS);

  if(ast_id(right) == TK_TUPLE)
  {
    ast_t* value = ast_child(right);

    while(value != NULL)
    {
      BUILD(arg, right, NODE(TK_SEQ, TREE(value)));
      ast_append(positional, arg);
      value = ast_sibling(value);
    }
  } else {
    BUILD(arg, right, NODE(TK_SEQ, TREE(right)));
    ast_add(positional, arg);
  }

  const char* name = fn_name;
  if(fn_name_partial != NULL && ast_id(question) == TK_QUESTION)
    name = fn_name_partial;

  REPLACE(astp,
    NODE(TK_CALL,
      NODE(TK_DOT, TREE(left) ID(name))
      TREE(positional)
      NONE
      TREE(question)));

  ast_add_internal_annotation(*astp, INFIX_BINOP_ANNOTATION, opt->strtab);

  return AST_OK;
}


static ast_result_t sugar_unop(ast_t** astp, const char* fn_name,
  pass_opt_t* opt)
{
  AST_GET_CHILDREN(*astp, expr);

  REPLACE(astp,
    NODE(TK_CALL,
      NODE(TK_DOT, TREE(expr) ID(fn_name))
      NONE
      NONE
      NONE));

  return AST_OK;
}


static ast_result_t sugar_ffi(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, id, typeargs, args, named_args);

  const char* name = ast_name(id);
  size_t len = ast_name_len(id);

  // Check for \0 in ffi name (it may be a string literal)
  if(memchr(name, '\0', len) != NULL)
  {
    ast_error(opt->check.errors, ast,
      "FFI function names cannot include null characters");
    return AST_ERROR;
  }

  // Prefix '@' to the name
  char* new_name = (char*)ponyint_pool_alloc_size(len + 2);
  new_name[0] = '@';
  memcpy(new_name + 1, name, len);
  new_name[len + 1] = '\0';

  ast_t* new_id = ast_from_string(id, stringtab_consume(opt->strtab, new_name, len + 2), opt->strtab);
  ast_replace(&id, new_id);

  return AST_OK;
}


static ast_result_t sugar_ifdef(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(opt != NULL);
  pony_assert(ast != NULL);

  AST_GET_CHILDREN(ast, cond, then_block, else_block, else_cond);

  // Combine parent ifdef condition with ours.
  ast_t* parent_ifdef_cond = opt->check.frame->ifdef_cond;

  if(parent_ifdef_cond != NULL)
  {
    // We have a parent ifdef, combine its condition with ours.
    pony_assert(ast_id(ast_parent(parent_ifdef_cond)) == TK_IFDEF);

    REPLACE(&else_cond,
      NODE(TK_AND,
        TREE(parent_ifdef_cond)
        NODE(TK_NOT, TREE(cond))
        NODE(TK_NONE)));

    REPLACE(&cond,
      NODE(TK_AND,
        TREE(parent_ifdef_cond)
        TREE(cond)
        NODE(TK_NONE)));
  }
  else
  {
    // Make else condition for our children to use.
    REPLACE(&else_cond, NODE(TK_NOT, TREE(cond)));
  }

  // Normalise condition so and, or and not nodes aren't sugared to function
  // calls.
  if(!ifdef_cond_normalise(&cond, opt))
  {
    ast_error(opt->check.errors, ast, "ifdef condition will never be true");
    return AST_ERROR;
  }

  if(!ifdef_cond_normalise(&else_cond, opt))
  {
    ast_error(opt->check.errors, ast, "ifdef condition is always true");
    return AST_ERROR;
  }

  return sugar_else(ast, 2, opt);
}


static ast_result_t sugar_use(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast != NULL);

  // Normalise condition so and, or and not nodes aren't sugared to function
  // calls.
  ast_t* guard = ast_childidx(ast, 2);

  if(!ifdef_cond_normalise(&guard, opt))
  {
    ast_error(opt->check.errors, ast, "use guard condition will never be true");
    return AST_ERROR;
  }

  return AST_OK;
}


static ast_result_t sugar_semi(pass_opt_t* options, ast_t** astp)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_SEMI);

  // Semis are pointless, discard them
  pony_assert(ast_child(ast) == NULL);
  *astp = ast_sibling(ast);
  ast_remove(ast);

  // Since we've effectively replaced ast with its successor we need to process
  // that too
  return pass_sugar(astp, options);
}


static void replace_thistype(ast_t* ast, pass_opt_t* opt)
{
  if(ast == NULL)
    return;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(ast_id(child) == TK_THISTYPE)
    {
      REPLACE(&child,
        NODE(TK_NOMINAL,
          NONE
          ID("$This")
          NONE
          NONE
          NONE));
    } else {
      replace_thistype(child, opt);
    }
  }
}


// Check whether any unresolved TK_NOMINAL or resolved TK_TYPEPARAMREF in the
// subtree has the given name.
static bool subtree_names_param(ast_t* ast, const char* name)
{
  if(ast == NULL)
    return false;

  if(ast_id(ast) == TK_NOMINAL)
  {
    ast_t* pkg = ast_child(ast);
    ast_t* id = ast_sibling(pkg);

    if((ast_id(pkg) == TK_NONE) && (ast_name(id) == name))
      return true;
  }
  else if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    if(ast_name(ast_child(ast)) == name)
      return true;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(subtree_names_param(child, name))
      return true;
  }

  return false;
}

// Remove from `list` every child whose position is in `drop`, a
// boolean array of `count` entries.  When the list ends up empty, reset
// its id to TK_NONE to satisfy the tree checker.
static void filter_list(ast_t* list, bool* drop, size_t count)
{
  size_t pos = 0;
  ast_t* child = ast_child(list);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);

    if((pos < count) && drop[pos])
      ast_remove(child);

    child = next;
    pos++;
  }

  if(ast_childcount(list) == 0)
    ast_setid(list, TK_NONE);
}

static ast_result_t sugar_lambdatype(pass_opt_t* opt, ast_t** astp)
{
  pony_assert(astp != NULL);
  ast_t* ast = *astp;
  pony_assert(ast != NULL);

  AST_EXTRACT_CHILDREN(ast, apply_cap, apply_name, apply_t_params, params,
    ret_type, error, interface_cap, ephemeral);

  bool bare = ast_id(ast) == TK_BARELAMBDATYPE;

  if(bare)
  {
    ast_setid(apply_cap, TK_AT);
    ast_setid(interface_cap, TK_VAL);
  }

  // Check if params or ret_type contain this-> viewpoints.
  // If so, we need to capture the receiver capability via a $This type
  // parameter on the generated interface, rather than preserving this->
  // verbatim (which would refer to the interface's receiver, not the
  // enclosing class's receiver).
  bool has_thistype =
    type_contains_thistype(params) || type_contains_thistype(ret_type);
  const char* entity_name = NULL;
  ast_t* entity_t_params_ast = NULL;

  // Walk enclosing entity and method in collect_type_params order.
  ast_t* entity = ast;

  while(entity != NULL && ast_id(entity) != TK_INTERFACE &&
    ast_id(entity) != TK_TRAIT && ast_id(entity) != TK_PRIMITIVE &&
    ast_id(entity) != TK_STRUCT && ast_id(entity) != TK_CLASS &&
    ast_id(entity) != TK_ACTOR && ast_id(entity) != TK_TYPE)
  {
    entity = ast_parent(entity);
  }

  ast_t* method = ast;

  while(method != NULL && ast_id(method) != TK_FUN &&
    ast_id(method) != TK_NEW && ast_id(method) != TK_BE)
  {
    method = ast_parent(method);
  }

  if(has_thistype)
  {
    pony_assert(entity != NULL);
    entity_name = ast_name(ast_child(entity));
    entity_t_params_ast = ast_childidx(entity, 1);

    // Replace this-> with $This-> in params and ret_type.
    replace_thistype(params, opt);
    replace_thistype(ret_type, opt);
  }

  // Build a positional drop mask so the generated interface captures only the
  // enclosing type parameters that the lambda type references or that a type
  // parameter declared in it shadows, plus those that $This's entity
  // constraint or a retained parameter's constraint references. A shadowed
  // parameter stays so that the scope pass reports the shadowing.
  size_t entity_tp_count = 0;
  size_t method_tp_count = 0;

  if(entity != NULL)
  {
    ast_t* entity_tps = ast_childidx(entity, 1);

    if(ast_id(entity_tps) == TK_TYPEPARAMS)
      entity_tp_count = ast_childcount(entity_tps);
  }

  if(method != NULL)
  {
    ast_t* method_tps = ast_childidx(method, 2);

    if(ast_id(method_tps) == TK_TYPEPARAMS)
      method_tp_count = ast_childcount(method_tps);
  }

  size_t drop_count = entity_tp_count + method_tp_count;
  bool stack_drop[64];
  ast_t* stack_params[64];
  bool* drop_mask = stack_drop;
  ast_t** all_params = stack_params;

  if(drop_count > 64)
  {
    drop_mask = (bool*)ponyint_pool_alloc_size(drop_count * sizeof(bool));
    all_params = (ast_t**)ponyint_pool_alloc_size(drop_count * sizeof(ast_t*));
  }

  if(drop_count > 0)
  {
    size_t idx = 0;

    if(entity_tp_count > 0)
    {
      ast_t* entity_tps = ast_childidx(entity, 1);

      for(ast_t* p = ast_child(entity_tps); p != NULL; p = ast_sibling(p))
      {
        all_params[idx] = p;
        // $This's constraint names every entity type parameter.
        drop_mask[idx] = !has_thistype;
        idx++;
      }
    }

    if(method_tp_count > 0)
    {
      ast_t* method_tps = ast_childidx(method, 2);

      for(ast_t* p = ast_child(method_tps); p != NULL; p = ast_sibling(p))
      {
        all_params[idx] = p;
        drop_mask[idx] = true;
        idx++;
      }
    }

    // Every constructor's body holds the field initialisers, and an
    // initialiser can't see the constructor's type parameters, so in a
    // constructor's body those aren't checked for shadowing.
    size_t shadow_end = drop_count;

    if((method != NULL) && (ast_id(method) == TK_NEW) &&
      ast_is_within(ast, ast_childidx(method, 7)))
      shadow_end = entity_tp_count;

    for(size_t i = 0; i < drop_count; i++)
    {
      if(drop_mask[i])
      {
        const char* name = ast_name(ast_child(all_params[i]));

        if(subtree_names_param(apply_t_params, name) ||
          subtree_names_param(params, name) ||
          subtree_names_param(ret_type, name) ||
          ((i < shadow_end) &&
            (declares_typeparam_named(apply_t_params, name, opt) ||
            declares_typeparam_named(params, name, opt) ||
            declares_typeparam_named(ret_type, name, opt))))
        {
          drop_mask[i] = false;
        }
      }
    }

    // Retain candidates named by a retained param's constraint.
    bool changed = true;

    while(changed)
    {
      changed = false;

      for(size_t i = 0; i < drop_count; i++)
      {
        if(!drop_mask[i])
          continue;

        const char* name = ast_name(ast_child(all_params[i]));

        for(size_t j = 0; j < drop_count; j++)
        {
          if(drop_mask[j])
            continue;

          ast_t* constraint = ast_childidx(all_params[j], 1);

          if(subtree_names_param(constraint, name))
          {
            drop_mask[i] = false;
            changed = true;
            break;
          }
        }
      }
    }
  }

  const char* i_name = module_hygienic_id(&opt->check, opt);

  ast_t* interface_t_params;
  ast_t* t_args;
  collect_type_params(ast, NULL, &t_args, opt);

  if(drop_count > 0)
    filter_list(t_args, drop_mask, drop_count);

  if(has_thistype)
  {
    // Build type argument: this->EntityName[A, B, ...]
    // This defers viewpoint adaptation to the call site, where this->
    // refers to the enclosing method's receiver.
    ast_t* ta_entity_args = ast_from(ast, TK_NONE);

    for(ast_t* p = ast_child(entity_t_params_ast); p != NULL;
      p = ast_sibling(p))
    {
      const char* pname = ast_name(ast_child(p));

      BUILD(arg, ast,
        NODE(TK_NOMINAL,
          NONE
          ID(pname)
          NONE
          NONE
          NONE));

      ast_append(ta_entity_args, arg);
      ast_setid(ta_entity_args, TK_TYPEARGS);
    }

    BUILD(this_arg, ast,
      NODE(TK_ARROW,
        NODE(TK_THISTYPE)
        NODE(TK_NOMINAL,
          NONE
          ID(entity_name)
          TREE(ta_entity_args)
          NONE
          NONE)));

    ast_append(t_args, this_arg);
    ast_setid(t_args, TK_TYPEARGS);
  }

  // We will replace {..} with $0
  REPLACE(astp,
    NODE(TK_NOMINAL,
      NONE  // Module
      ID(i_name)
      TREE(t_args)
      TREE(interface_cap)
      TREE(ephemeral)));

  ast = *astp;

  // Fetch the interface type parameters after we replace the ast, so that if
  // we are an interface type parameter, we get ourselves as the constraint.
  collect_type_params(ast, &interface_t_params, NULL, opt);

  // A lambda type that the compiler builds from the types of expressions
  // holds type parameter references that already point at the enclosing type
  // parameters. Point those references at the interface's own parameters.
  if(ast_id(interface_t_params) == TK_TYPEPARAMS)
  {
    remap_collected_typeparams(params, interface_t_params);
    remap_collected_typeparams(ret_type, interface_t_params);
  }

  own_collected_typeparams(interface_t_params);

  if(drop_count > 0)
    filter_list(interface_t_params, drop_mask, drop_count);

  if(drop_count > 64)
  {
    ponyint_pool_free_size(drop_count * sizeof(bool), drop_mask);
    ponyint_pool_free_size(drop_count * sizeof(ast_t*), all_params);
  }

  if(has_thistype)
  {
    // Build type parameter: $This: EntityName[A, B, ...] #read
    // The #read constraint matches the receiver capability range of fun box
    // methods, which is the only context where this-> is allowed.
    ast_t* tp_entity_args = ast_from(ast, TK_NONE);

    for(ast_t* p = ast_child(entity_t_params_ast); p != NULL;
      p = ast_sibling(p))
    {
      const char* pname = ast_name(ast_child(p));

      BUILD(arg, ast,
        NODE(TK_NOMINAL,
          NONE
          ID(pname)
          NONE
          NONE
          NONE));

      ast_append(tp_entity_args, arg);
      ast_setid(tp_entity_args, TK_TYPEARGS);
    }

    BUILD(this_param, ast,
      NODE(TK_TYPEPARAM,
        ID("$This")
        NODE(TK_NOMINAL,
          NONE
          ID(entity_name)
          TREE(tp_entity_args)
          NODE(TK_CAP_READ)
          NONE)
        NONE));

    ast_append(interface_t_params, this_param);
    ast_setid(interface_t_params, TK_TYPEPARAMS);
  }

  printbuf_t* buf = printbuf_new();

  // Include the receiver capability or the bareness if appropriate.
  if(ast_id(apply_cap) == TK_AT)
    printbuf(buf, "@{(");
  else if(ast_id(apply_cap) != TK_NONE)
    printbuf(buf, "{%s(", ast_print_type(apply_cap, opt->strtab));
  else
    printbuf(buf, "{(");

  // Convert parameter type list to a normal parameter list.
  int p_no = 1;
  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    if(p_no > 1)
      printbuf(buf, ", ");

    printbuf(buf, "%s", ast_print_type(p, opt->strtab));

    char name[13];
    snprintf(name, sizeof(name), "$p%d", p_no);
    char nice[12];
    snprintf(nice, sizeof(nice), "p%d", p_no);

    REPLACE(&p,
      NODE(TK_PARAM,
        NICE_ID(name, nice)
        TREE(p)
        NONE));

    p_no++;
  }

  printbuf(buf, ")");

  if(ast_id(ret_type) != TK_NONE)
    printbuf(buf, ": %s", ast_print_type(ret_type, opt->strtab));

  if(ast_id(error) != TK_NONE)
    printbuf(buf, " ?");

  printbuf(buf, "}");

  const char* fn_name = "apply";

  if(ast_id(apply_name) == TK_ID)
    fn_name = ast_name(apply_name);

  // Attach the nice name to the original lambda.
  ast_setdata(ast_childidx(ast, 1), (void*)stringtab(opt->strtab, buf->m));

  // Create a new anonymous type.
  BUILD(def, ast,
    NODE(TK_INTERFACE, AST_SCOPE
      NICE_ID(i_name, buf->m)
      TREE(interface_t_params)
      NONE  // Cap
      NONE  // Provides
      NODE(TK_MEMBERS,
        NODE(TK_FUN, AST_SCOPE
          TREE(apply_cap)
          ID(fn_name)
          TREE(apply_t_params)
          TREE(params)
          TREE(ret_type)
          NONE  // Guard
          TREE(error)
          NONE  // Body
          NONE))// Doc string
      NONE    // @
      NONE)); // Doc string

  printbuf_free(buf);

  if(bare)
  {
    BUILD(bare_annotation, def,
      NODE(TK_ANNOTATION,
        ID("ponyint_bare")));

    // Record the syntax pass as done to avoid the error about internal
    // annotations.
    ast_pass_record(bare_annotation, PASS_SYNTAX);
    ast_setannotation(def, bare_annotation);
  }

  // Add new type to current file and bring it up to date with passes.
  ast_t* file = ast_nearest(ast, TK_FILE);
  ast_append(file, def);

  if(!ast_passes_type(&def, opt, opt->program_pass))
    return AST_FATAL;

  // Sugar the call.
  if(!ast_passes_subtree(astp, opt, PASS_SUGAR))
    return AST_FATAL;

  return AST_OK;
}


static ast_result_t sugar_barelambda(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;

  pony_assert(ast != NULL);

  AST_GET_CHILDREN(ast, receiver_cap, name, t_params, params, captures,
    ret_type, raises, body, reference_cap);

  ast_setid(receiver_cap, TK_AT);
  ast_setid(reference_cap, TK_VAL);

  return AST_OK;
}


ast_t* expand_location(ast_t* location, pass_opt_t* opt)
{
  pony_assert(location != NULL);

  const char* file_name = ast_source(location)->file;

  if(file_name == NULL)
    file_name = "";

  // Find name of containing method.
  const char* method_name = "";
  for(ast_t* method = location; method != NULL; method = ast_parent(method))
  {
    token_id variety = ast_id(method);

    if(variety == TK_FUN || variety == TK_BE || variety == TK_NEW)
    {
      method_name = ast_name(ast_childidx(method, 1));
      break;
    }
  }

  // Find name of containing type.
  const char* type_name = "";
  for(ast_t* typ = location; typ != NULL; typ = ast_parent(typ))
  {
    token_id variety = ast_id(typ);

    if(variety == TK_INTERFACE || variety == TK_TRAIT ||
      variety == TK_PRIMITIVE || variety == TK_STRUCT ||
      variety == TK_CLASS || variety == TK_ACTOR)
    {
      type_name = ast_name(ast_child(typ));
      break;
    }
  }

  // Create an object literal.
  BUILD(ast, location,
    NODE(TK_OBJECT, DATA("__loc")
      NONE  // Capability
      NONE  // Provides
      NODE(TK_MEMBERS,
        NODE(TK_FUN, AST_SCOPE
          NODE(TK_TAG) ID("file") NONE NONE
          NODE(TK_NOMINAL, NONE ID("String") NONE NONE NONE)
          NONE NONE
          NODE(TK_SEQ, STRING(file_name))
          NONE)
        NODE(TK_FUN, AST_SCOPE
          NODE(TK_TAG) ID("type_name") NONE NONE
          NODE(TK_NOMINAL, NONE ID("String") NONE NONE NONE)
          NONE NONE
          NODE(TK_SEQ, STRING(type_name))
          NONE)
        NODE(TK_FUN, AST_SCOPE
          NODE(TK_TAG) ID("method_name") NONE NONE
          NODE(TK_NOMINAL, NONE ID("String") NONE NONE NONE)
          NONE NONE
          NODE(TK_SEQ, STRING(method_name))
          NONE)
        NODE(TK_FUN, AST_SCOPE
          NODE(TK_TAG) ID("line") NONE NONE
          NODE(TK_NOMINAL, NONE ID("USize") NONE NONE NONE)
          NONE NONE
          NODE(TK_SEQ, INT(ast_line(location)))
          NONE)
        NODE(TK_FUN, AST_SCOPE
          NODE(TK_TAG) ID("pos") NONE NONE
          NODE(TK_NOMINAL, NONE ID("USize") NONE NONE NONE)
          NONE NONE
          NODE(TK_SEQ, INT(ast_pos(location)))
          NONE))));

  ast_add_internal_annotation(ast, LOCATION_ANNOTATION, opt->strtab);

  return ast;
}


static ast_result_t sugar_location(pass_opt_t* opt, ast_t** astp)
{
  pony_assert(astp != NULL);
  ast_t* ast = *astp;
  pony_assert(ast != NULL);

  if(ast_id(ast_parent(ast_parent(ast))) == TK_PARAM)
    // Location is a default argument, do not expand yet.
    return AST_OK;

  ast_t* location = expand_location(ast, opt);
  ast_replace(astp, location);

  // Sugar the expanded object.
  if(!ast_passes_subtree(astp, opt, PASS_SUGAR))
    return AST_FATAL;

  return AST_OK;
}


// If the given AST is a desugared .add() call with a single TK_STRING
// positional argument, return that argument node. Otherwise return NULL.
static ast_t* get_add_string_arg(ast_t* call, pass_opt_t* opt)
{
  pony_assert(ast_id(call) == TK_CALL);

  ast_t* dot = ast_child(call);
  if((dot == NULL) || (ast_id(dot) != TK_DOT))
    return NULL;

  ast_t* method = ast_childidx(dot, 1);
  if((method == NULL) || (ast_id(method) != TK_ID))
    return NULL;

  const char* name = ast_name(method);
  if((name != stringtab(opt->strtab, "add")) &&
    (name != stringtab(opt->strtab, "add_partial")))
    return NULL;

  ast_t* pos_args = ast_childidx(call, 1);
  if((pos_args == NULL) || (ast_id(pos_args) != TK_POSITIONALARGS))
    return NULL;

  ast_t* arg_seq = ast_child(pos_args);
  if((arg_seq == NULL) || (ast_id(arg_seq) != TK_SEQ) ||
    (ast_sibling(arg_seq) != NULL))
    return NULL;

  ast_t* arg = ast_child(arg_seq);
  if((arg == NULL) || (ast_id(arg) != TK_STRING) ||
    (ast_sibling(arg) != NULL))
    return NULL;

  return arg;
}


static bool fold_string_concat(ast_t** astp, pass_opt_t* opt)
{
  AST_GET_CHILDREN(*astp, left, right, question);

  // Case 1: Both operands are string literals — fold directly.
  if((ast_id(left) == TK_STRING) && (ast_id(right) == TK_STRING))
  {
    const char* left_str = ast_name(left);
    size_t left_len = ast_name_len(left);
    const char* right_str = ast_name(right);
    size_t right_len = ast_name_len(right);
    size_t total_len = left_len + right_len;

    char* buf = (char*)ponyint_pool_alloc_size(total_len + 1);
    memcpy(buf, left_str, left_len);
    memcpy(buf + left_len, right_str, right_len);
    buf[total_len] = '\0';

    const char* interned = stringtab_len(opt->strtab, buf, total_len);
    ponyint_pool_free_size(total_len + 1, buf);

    ast_t* result = ast_from(*astp, TK_STRING);
    ast_set_name_len(result, interned, total_len, opt->strtab);
    ast_replace(astp, result);
    return true;
  }

  // Case 2: Left is a desugared .add(string_literal), right is a string
  // literal. Fold the two string args together to handle chains like
  // x + "a" + "b" becoming x.add("ab") instead of x.add("a").add("b").
  if((ast_id(right) == TK_STRING) && (ast_id(left) == TK_CALL))
  {
    ast_t* call_arg = get_add_string_arg(left, opt);
    if(call_arg == NULL)
      return false;

    const char* call_str = ast_name(call_arg);
    size_t call_len = ast_name_len(call_arg);
    const char* right_str = ast_name(right);
    size_t right_len = ast_name_len(right);
    size_t total_len = call_len + right_len;

    char* buf = (char*)ponyint_pool_alloc_size(total_len + 1);
    memcpy(buf, call_str, call_len);
    memcpy(buf + call_len, right_str, right_len);
    buf[total_len] = '\0';

    const char* interned = stringtab_len(opt->strtab, buf, total_len);
    ponyint_pool_free_size(total_len + 1, buf);

    ast_t* new_arg = ast_from(call_arg, TK_STRING);
    ast_set_name_len(new_arg, interned, total_len, opt->strtab);
    ast_swap(call_arg, new_arg);
    ast_free(call_arg);
    ast_replace(astp, left);
    return true;
  }

  return false;
}


ast_result_t pass_sugar(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;
  pony_assert(ast != NULL);

  switch(ast_id(ast))
  {
    case TK_FILE:              return sugar_file(options, ast);
    case TK_PRIMITIVE:           return sugar_entity(options, ast, true, TK_VAL);
    case TK_STRUCT:              return sugar_entity(options, ast, true, TK_REF);
    case TK_CLASS:               return sugar_entity(options, ast, true, TK_REF);
    case TK_ACTOR:               return sugar_entity(options, ast, true, TK_TAG);
    case TK_TRAIT:
    case TK_INTERFACE:           return sugar_entity(options, ast, false, TK_REF);
    case TK_TYPEPARAM:           return sugar_typeparam(ast);
    case TK_NEW:                 return sugar_new(options, ast);
    case TK_BE:                  return sugar_be(options, ast);
    case TK_FUN:                 return sugar_fun(options, ast);
    case TK_RETURN:              return sugar_return(options, ast);
    case TK_IF:
    case TK_WHILE:               return sugar_else(ast, 2, options);
    case TK_REPEAT:              return sugar_repeat(ast, options);
    case TK_IFTYPE_SET:          return sugar_else(ast, 1, options);
    case TK_TRY:                 return sugar_try(ast, options);
    case TK_FOR:                 return sugar_for(options, astp);
    case TK_WITH:                return sugar_with(options, astp);
    case TK_CASE:                return sugar_case(options, ast);
    case TK_ASSIGN:              return sugar_update(astp, options);
    case TK_AS:                  return sugar_as(options, astp);
    // TK_PLUS handled in pass_sugar_post for compile-time string folding
    case TK_MINUS:               return sugar_binop(astp, "sub", "sub_partial", options);
    case TK_MULTIPLY:            return sugar_binop(astp, "mul", "mul_partial", options);
    case TK_DIVIDE:              return sugar_binop(astp, "div", "div_partial", options);
    case TK_REM:                 return sugar_binop(astp, "rem", "rem_partial", options);
    case TK_MOD:                 return sugar_binop(astp, "mod", "mod_partial", options);
    case TK_PLUS_TILDE:          return sugar_binop(astp, "add_unsafe", NULL, options);
    case TK_MINUS_TILDE:         return sugar_binop(astp, "sub_unsafe", NULL, options);
    case TK_MULTIPLY_TILDE:      return sugar_binop(astp, "mul_unsafe", NULL, options);
    case TK_DIVIDE_TILDE:        return sugar_binop(astp, "div_unsafe", NULL, options);
    case TK_REM_TILDE:           return sugar_binop(astp, "rem_unsafe", NULL, options);
    case TK_MOD_TILDE:           return sugar_binop(astp, "mod_unsafe", NULL, options);
    case TK_LSHIFT:              return sugar_binop(astp, "shl", NULL, options);
    case TK_RSHIFT:              return sugar_binop(astp, "shr", NULL, options);
    case TK_LSHIFT_TILDE:        return sugar_binop(astp, "shl_unsafe", NULL, options);
    case TK_RSHIFT_TILDE:        return sugar_binop(astp, "shr_unsafe", NULL, options);
    case TK_AND:                 return sugar_binop(astp, "op_and", NULL, options);
    case TK_OR:                  return sugar_binop(astp, "op_or", NULL, options);
    case TK_XOR:                 return sugar_binop(astp, "op_xor", NULL, options);
    case TK_EQ:                  return sugar_binop(astp, "eq", NULL, options);
    case TK_NE:                  return sugar_binop(astp, "ne", NULL, options);
    case TK_LT:                  return sugar_binop(astp, "lt", NULL, options);
    case TK_LE:                  return sugar_binop(astp, "le", NULL, options);
    case TK_GE:                  return sugar_binop(astp, "ge", NULL, options);
    case TK_GT:                  return sugar_binop(astp, "gt", NULL, options);
    case TK_EQ_TILDE:            return sugar_binop(astp, "eq_unsafe", NULL, options);
    case TK_NE_TILDE:            return sugar_binop(astp, "ne_unsafe", NULL, options);
    case TK_LT_TILDE:            return sugar_binop(astp, "lt_unsafe", NULL, options);
    case TK_LE_TILDE:            return sugar_binop(astp, "le_unsafe", NULL, options);
    case TK_GE_TILDE:            return sugar_binop(astp, "ge_unsafe", NULL, options);
    case TK_GT_TILDE:            return sugar_binop(astp, "gt_unsafe", NULL, options);
    case TK_UNARY_MINUS:         return sugar_unop(astp, "neg", options);
    case TK_UNARY_MINUS_TILDE:   return sugar_unop(astp, "neg_unsafe", options);
    case TK_NOT:                 return sugar_unop(astp, "op_not", options);
    case TK_FFIDECL:
    case TK_FFICALL:             return sugar_ffi(options, ast);
    case TK_IFDEF:               return sugar_ifdef(options, ast);
    case TK_USE:                 return sugar_use(options, ast);
    case TK_SEMI:                return sugar_semi(options, astp);
    case TK_LAMBDATYPE:
    case TK_BARELAMBDATYPE:      return sugar_lambdatype(options, astp);
    case TK_BARELAMBDA:          return sugar_barelambda(options, ast);
    case TK_LOCATION:            return sugar_location(options, astp);
    default:                     return AST_OK;
  }
}


ast_result_t pass_sugar_post(ast_t** astp, pass_opt_t* options)
{
  switch(ast_id(*astp))
  {
    case TK_PLUS:
      if(!fold_string_concat(astp, options))
        return sugar_binop(astp, "add", "add_partial", options);
      return AST_OK;

    default:
      return AST_OK;
  }
}
