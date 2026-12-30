#include "sugar.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/printbuf.h"
#include "../pass/scope.h"
#include "../pass/syntax.h"
#include "../pass/traits.h"
#include "../pkg/ifdef.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/sanitise.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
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


// Marks code that this pass copies to several places. The pass visits outer
// code first, so if this code is already part of a copy, that copy's kind
// stays: whatever makes the outer copies differ makes this code differ too. A
// capture in a field initialiser can then have an error for only one of its
// types.
static void mark_copied(ast_t* ast, copy_kind_t copy_kind)
{
  if(ast_copy_kind(ast) == COPY_NONE)
    ast_set_copy_kind(ast, copy_kind);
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

  // Build a reverse sequence of all field initialisers. FieldInitializer in
  // tools/pony-lsp/field_initializer.pony finds them at the start of a
  // constructor, at the position of the field. If the two differ, pony-lsp has
  // wrong ranges for fields and constructors.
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
          // copied into.
          BUILD(marked_init, f_init,
            NODE(TK_SEQ,
              TREE(f_init)));
          ast_setflag(marked_init, AST_FLAG_TYPE_FIELD_INIT);

          // id = init
          BUILD(init, member,
            NODE(TK_ASSIGN,
              NODE(TK_REFERENCE, TREE(f_id))
              TREE(marked_init)));
          mark_copied(init, COPY_SAME);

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

  // `#any` alone limits nothing, so [A: #any] is [A].
  if((ast_id(constraint) == TK_NONE) || (ast_id(constraint) == TK_CAP_ANY))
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


// Replace a capability set without a type, such as the `#send` in `[A: #send]`,
// `iftype A <: #send`, or a method guard, with the type that is_bare_cap_set
// finds.
static ast_result_t sugar_cap_set(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;

  switch(ast_id(ast_parent(ast)))
  {
    case TK_TYPEPARAM:
    case TK_IFTYPE:
    case TK_IFTYPEGUARD:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      break;

    default:
      return AST_OK;
  }

  ast_t* eph = ast_child(ast);

  if(eph == NULL)
    eph = ast_from(ast, TK_NONE);

  REPLACE(astp,
    NODE(TK_NOMINAL,
      ID("$0")
      ID(BARE_CAP_SET_NAME)
      NONE
      NODE(ast_id(ast))
      TREE(eph)));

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
  AST_GET_CHILDREN(ast, cap, id, typeparams, params, result);

  // If the receiver cap is not specified, set it to box.
  if(ast_id(cap) == TK_NONE)
    ast_setid(cap, TK_BOX);

  // If the return value is not specified, set it to None.
  if(ast_id(result) == TK_NONE)
  {
    ast_t* type = type_sugar(ast, NULL, "None", opt);
    ast_replace(&result, type);
  }
}


// Whether `result` is None, directly or through an alias, and a None val is a
// subtype of it. A None val isn't a subtype of None iso, trn or ref, so a
// function that returns one of these returns the value of its body.
static bool result_is_none(ast_t* result)
{
  if(ast_id(result) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(result);
    bool r = (unfolded != NULL) && result_is_none(unfolded);
    ast_free_unattached(unfolded);
    return r;
  }

  if(!is_none(result))
    return false;

  // Before name resolution, an unwritten capability is TK_NONE. Name resolution
  // makes it val.
  token_id cap = type_cap(result);
  return (cap == TK_NONE) ||
    is_cap_sub_cap(TK_VAL, TK_NONE, cap, type_eph(result));
}


void sugar_fun_body_with_result(ast_t* ast, ast_t* result, pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  pony_assert(result != NULL);
  AST_GET_CHILDREN(ast, cap, id, typeparams, params, fn_result, guard,
    can_error, body);
  (void)fn_result;

  if(result_is_none(result) && (ast_id(body) != TK_NONE))
  {
    ast_t* last_cmd = ast_childlast(body);

    if((ast_id(last_cmd) != TK_ERROR) && (ast_id(last_cmd) != TK_RETURN) &&
      (ast_id(last_cmd) != TK_COMPILE_INTRINSIC) &&
      !ast_checkflag(last_cmd, AST_FLAG_APPENDED_NONE))
    {
      BUILD(ref, body, NODE(TK_REFERENCE, ID("None")));
      ast_setflag(ref, AST_FLAG_APPENDED_NONE);
      ast_append(body, ref);
    }
  }

  sugar_docstring(ast);
}


void sugar_fun_body(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  sugar_fun_body_with_result(ast, ast_childidx(ast, 4), opt);
}


static ast_result_t sugar_fun(pass_opt_t* opt, ast_t* ast)
{
  fun_defaults(ast, opt);
  sugar_fun_body(ast, opt);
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
  ast_add_internal_annotation(ast, ADDED_NONE_ANNOTATION, opt->strtab);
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
    ast_setflag(else_clause, AST_FLAG_IMPLICIT_ELSE);
  }

  return AST_OK;
}


static ast_result_t sugar_try(ast_t* ast, pass_opt_t* opt)
{
  AST_GET_CHILDREN(ast, ignore, else_clause, then_clause);

  if(ast_id(else_clause) == TK_NONE && ast_id(then_clause) != TK_NONE)
  {
    // Then without else means we don't require a throwable in the try block
    ast_setid(ast, TK_TRY_NO_CHECK);
    ast_setflag(else_clause, AST_FLAG_IMPLICIT_ELSE);
  }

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

      ast_add_internal_annotation(ast_child(assign), FOR_ITERATOR_ANNOTATION,
        opt->strtab);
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

    ast_add_internal_annotation(ast_child(ast_child(*astp)),
      FOR_ITERATOR_ANNOTATION, opt->strtab);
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
    ast_add_internal_annotation(init, WITH_INITIALISER_ANNOTATION,
      opt->strtab);

    BUILD(assign, idseq,
      NODE(TK_ASSIGN,
        NODE(TK_LET, ID(init_name) NONE)
        TREE(init)));

    BUILD(local, idseq,
      NODE(TK_ASSIGN,
        TREE(idseq)
        NODE(TK_REFERENCE, ID(init_name))));
    mark_copied(local, COPY_SAME);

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


// local_visible_at (pass/refer.c) relies on a shared body being copied into
// each case just before it that has no body, and into no other case. If one of
// those cases got no copy, an actor literal could consume an outer variable
// that a field initialiser never consumes. If another case got one, a valid use
// of the outer variable could be an error.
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

  // Each pattern can capture a variable that the body uses, with a different
  // type.
  mark_copied(next_body, COPY_RETYPED);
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


static void sugar_as_tuple(ast_t* type)
{
  pony_assert(ast_id(type) == TK_TUPLETYPE);

  for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_TUPLETYPE)
    {
      sugar_as_tuple(p);
    } else if((ast_id(p) == TK_NOMINAL) &&
      is_name_dontcare(ast_name(ast_childidx(p, 1))))
    {
      ast_replace(&p, ast_from(p, TK_DONTCARETYPE));
    }
  }
}


static ast_result_t sugar_as(ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_AS);
  AST_GET_CHILDREN(ast, expr, type);

  if(ast_id(type) == TK_TUPLETYPE)
    sugar_as_tuple(type);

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

  // Adding a node that has a parent copies it, so a chain of operators would
  // copy its left side once for each operator.
  ast_take(left);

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
          NICE_ID("$This", "this")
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

typedef struct lambdatype_t
{
  struct lambdatype_t* next;

  // The lambda type. After replace_lambdatype, the nominal type that replaced
  // it.
  ast_t* ast;

  ast_t* apply_cap;
  ast_t* apply_name;
  ast_t* apply_t_params;
  ast_t* params;
  ast_t* ret_type;
  ast_t* error;
  ast_t* interface_cap;
  ast_t* ephemeral;

  // The new interface, its internal name, and the name that errors show.
  ast_t* def;
  const char* i_name;
  const char* nice_name;

  // For each type parameter of the enclosing entity and then of the enclosing
  // method, whether the interface leaves it out.
  bool* drop_mask;
  size_t drop_count;
  size_t entity_tp_count;

  bool bare;
  bool is_addressof;
  bool has_thistype;
  bool is_fun_box;
  bool this_never_ref;
} lambdatype_t;


// Find what the interface for a lambda type needs from the enclosing type
// parameters. Call this for all lambda types of a list before replacing any of
// them.
static void read_lambdatype(pass_opt_t* opt, ast_t* ast, lambdatype_t* lt)
{
  AST_GET_CHILDREN(ast, apply_cap, apply_name, apply_t_params, params,
    ret_type, error, interface_cap, ephemeral);

  bool bare = ast_id(ast) == TK_BARELAMBDATYPE;

  if(bare)
  {
    ast_setid(apply_cap, TK_AT);
    ast_setid(interface_cap, TK_VAL);
  }

  // expr_addressof attaches the type before it runs this pass.
  bool is_addressof = (ast_parent(ast) != NULL) &&
    (ast_id(ast_parent(ast)) == TK_ADDRESS);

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

  // A field initialiser isn't nested in the constructor it was copied into.
  if(ast_in_type_field_init(ast))
    method = NULL;

  // Build a positional drop mask so the generated interface captures only the
  // enclosing type parameters that the lambda type references or that a type
  // parameter declared in it shadows, plus those that a retained parameter's
  // constraint references. A shadowed parameter stays so that the scope pass
  // reports the shadowing.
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
  bool* drop_mask = NULL;
  ast_t** all_params = NULL;

  if(drop_count > 0)
  {
    drop_mask = (bool*)ponyint_pool_alloc_size(drop_count * sizeof(bool));
    all_params = (ast_t**)ponyint_pool_alloc_size(drop_count * sizeof(ast_t*));
    size_t idx = 0;

    if(entity_tp_count > 0)
    {
      ast_t* entity_tps = ast_childidx(entity, 1);

      for(ast_t* p = ast_child(entity_tps); p != NULL; p = ast_sibling(p))
      {
        all_params[idx] = p;
        drop_mask[idx] = true;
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

    for(size_t i = 0; i < drop_count; i++)
    {
      if(drop_mask[i])
      {
        const char* name = ast_name(ast_child(all_params[i]));

        if(subtree_names_param(apply_t_params, name) ||
          subtree_names_param(params, name) ||
          subtree_names_param(ret_type, name) ||
          declares_typeparam_named(apply_t_params, name, opt) ||
          declares_typeparam_named(params, name, opt) ||
          declares_typeparam_named(ret_type, name, opt))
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

  // Capture the enclosing receiver capability in $This so this-> refers to
  // the enclosing method's receiver rather than the generated interface's.
  bool has_thistype =
    type_contains_thistype(apply_t_params) ||
    type_contains_thistype(params) ||
    type_contains_thistype(ret_type);

  // Only an enclosing fun box's own method type parameters bind their this->
  // to this method; entity type parameters on an anonymous type can carry a
  // this-> copied from an outer fun box.
  bool is_fun_box = (method != NULL) && (ast_id(method) == TK_FUN) &&
    (ast_id(ast_child(method)) == TK_BOX);

  if(is_fun_box)
  {
    for(size_t i = entity_tp_count; !has_thistype && (i < drop_count); i++)
    {
      if(!drop_mask[i] &&
        type_contains_thistype(ast_childidx(all_params[i], 1)))
        has_thistype = true;
    }
  }

  bool this_never_ref = false;

  if(has_thistype && is_fun_box && (entity != NULL) &&
    (ast_id(entity) == TK_PRIMITIVE))
  {
    // Exclude `ref` only for a lambda type in a method declared directly on
    // `entity` (not on an object literal or trait), outside the method's
    // specialization guard and with no intervening regular lambda binding
    // `this->`.
    if((method_entity(method) == entity) &&
      !method_written_in_trait(entity, method))
    {
      bool in_lambda = false;
      ast_t* child = ast;

      for(ast_t* p = ast_parent(ast); (p != NULL) && (p != method);
        p = ast_parent(p))
      {
        if((ast_id(p) == TK_LAMBDA) && (ast_id(child) != TK_LAMBDACAPTURES))
        {
          in_lambda = true;
          break;
        }

        child = p;
      }

      this_never_ref = !in_lambda && (child != ast_childidx(method, 5));
    }
  }

  if(all_params != NULL)
    ponyint_pool_free_size(drop_count * sizeof(ast_t*), all_params);

  lt->next = NULL;
  lt->ast = ast;
  lt->apply_cap = apply_cap;
  lt->apply_name = apply_name;
  lt->apply_t_params = apply_t_params;
  lt->params = params;
  lt->ret_type = ret_type;
  lt->error = error;
  lt->interface_cap = interface_cap;
  lt->ephemeral = ephemeral;
  lt->def = NULL;
  lt->i_name = NULL;
  lt->nice_name = NULL;
  lt->drop_mask = drop_mask;
  lt->drop_count = drop_count;
  lt->entity_tp_count = entity_tp_count;
  lt->bare = bare;
  lt->is_addressof = is_addressof;
  lt->has_thistype = has_thistype;
  lt->is_fun_box = is_fun_box;
  lt->this_never_ref = this_never_ref;
}


static void replace_lambdatype(pass_opt_t* opt, lambdatype_t* lt)
{
  ast_t* ast = lt->ast;

  if(lt->has_thistype)
  {
    replace_thistype(lt->apply_t_params, opt);
    replace_thistype(lt->params, opt);
    replace_thistype(lt->ret_type, opt);
  }

  lt->nice_name = ast_print_type_no_cap(ast, opt->strtab);
  lt->i_name = module_hygienic_id(&opt->check, opt);

  // REPLACE frees the lambda type, and its children are used after that.
  while(ast_child(ast) != NULL)
    ast_pop(ast);

  ast_t* t_args;
  collect_type_params(ast, NULL, &t_args, opt);

  if(lt->drop_count > 0)
    filter_list(t_args, lt->drop_mask, lt->drop_count);

  if(lt->has_thistype)
  {
    // Pass this->String ref to carry the enclosing receiver's capability
    // regardless of the enclosing entity's kind or default capability. String
    // has no special role: a viewpoint through $This needs a class in its
    // constraint, and every class would do.
    BUILD(this_arg, ast,
      NODE(TK_ARROW,
        NODE(TK_THISTYPE)
        NODE(TK_NOMINAL,
          NONE
          ID("String")
          NONE
          NODE(TK_REF)
          NONE)));

    ast_append(t_args, this_arg);
    ast_setid(t_args, TK_TYPEARGS);
  }

  // We will replace {..} with $0
  REPLACE(&ast,
    NODE(TK_NOMINAL,
      NONE  // Module
      ID(lt->i_name)
      TREE(t_args)
      TREE(lt->interface_cap)
      TREE(lt->ephemeral)));

  ast_setdata(ast_childidx(ast, 1), (void*)lt->nice_name);
  lt->ast = ast;
}


static bool is_inside_alias_body(ast_t* ast, ast_t* enclosing_alias)
{
  ast_t* alias_tparams = ast_childidx(enclosing_alias, 1);
  ast_t* prev = NULL;
  ast_t* prev2 = NULL;

  for(ast_t* p = ast; (p != NULL) && (p != enclosing_alias); p = ast_parent(p))
  {
    if(p == alias_tparams)
      return (prev != NULL) && (prev2 == ast_childidx(prev, 2));

    prev2 = prev;
    prev = p;
  }

  return true;
}


static void declare_lambdatype(pass_opt_t* opt, lambdatype_t* lt)
{
  ast_t* ast = lt->ast;
  ast_t* params = lt->params;

  // Fetch the interface type parameters after we replace the ast, so that if
  // we are an interface type parameter, we get ourselves as the constraint.
  ast_t* interface_t_params;
  collect_type_params(ast, &interface_t_params, NULL, opt);

  // A lambda type built by the compiler or lowered inside an anonymous
  // literal can hold type parameter references that already point at the
  // enclosing type parameters. Point them at the interface's own parameters.
  if(ast_id(interface_t_params) == TK_TYPEPARAMS)
  {
    remap_collected_typeparams(lt->apply_t_params, interface_t_params);
    remap_collected_typeparams(params, interface_t_params);
    remap_collected_typeparams(lt->ret_type, interface_t_params);
  }

  ast_t* enclosing_alias = ast_nearest(ast, TK_TYPE);
  ast_t* alias_tparams = ((enclosing_alias != NULL) &&
    is_inside_alias_body(ast, enclosing_alias)) ?
    ast_childidx(enclosing_alias, 1) : NULL;

  if(ast_id(interface_t_params) == TK_TYPEPARAMS)
  {
    for(ast_t* p = ast_child(interface_t_params); p != NULL;
      p = ast_sibling(p))
    {
      ast_t* orig = (ast_t*)ast_data(p);

      if((orig != NULL) &&
        (((alias_tparams != NULL) && (ast_parent(orig) == alias_tparams)) ||
          ast_checkflag(orig, AST_FLAG_ALIAS_TYPEPARAM)))
        ast_setflag(p, AST_FLAG_ALIAS_TYPEPARAM);
    }
  }

  own_collected_typeparams(interface_t_params);

  if(lt->has_thistype && lt->is_fun_box &&
    (ast_id(interface_t_params) == TK_TYPEPARAMS))
  {
    size_t idx = 0;

    for(ast_t* p = ast_child(interface_t_params); p != NULL;
      p = ast_sibling(p), idx++)
    {
      if((idx >= lt->entity_tp_count) && (idx < lt->drop_count) &&
        !lt->drop_mask[idx])
        replace_thistype(p, opt);
    }
  }

  if(lt->drop_count > 0)
    filter_list(interface_t_params, lt->drop_mask, lt->drop_count);

  if(lt->drop_mask != NULL)
  {
    ponyint_pool_free_size(lt->drop_count * sizeof(bool), lt->drop_mask);
    lt->drop_mask = NULL;
  }

  if(lt->has_thistype)
  {
    // #read matches the receiver capability range of fun box methods.
    BUILD(this_param, ast,
      NODE(TK_TYPEPARAM,
        NICE_ID("$This", "this")
        NODE(TK_NOMINAL,
          NONE
          ID("String")
          NONE
          NODE(TK_CAP_READ)
          NONE)
        NONE));

    if(lt->this_never_ref)
      ast_setflag(this_param, AST_FLAG_THIS_NEVER_REF);

    ast_append(interface_t_params, this_param);
    ast_setid(interface_t_params, TK_TYPEPARAMS);
  }

  const char* fn_name = "apply";

  if(ast_id(lt->apply_name) == TK_ID)
    fn_name = ast_name(lt->apply_name);

  // Convert parameter type list to a normal parameter list.
  int p_no = 1;
  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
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

  // Create a new anonymous type.
  BUILD(def, ast,
    NODE(TK_INTERFACE, AST_SCOPE
      NICE_ID(lt->i_name, lt->nice_name)
      TREE(interface_t_params)
      NONE  // Cap
      NONE  // Provides
      NODE(TK_MEMBERS,
        NODE(TK_FUN, AST_SCOPE
          TREE(lt->apply_cap)
          ID(fn_name)
          TREE(lt->apply_t_params)
          TREE(params)
          TREE(lt->ret_type)
          NONE  // Guard
          TREE(lt->error)
          NONE  // Body
          NONE))// Doc string
      NONE    // @
      NONE)); // Doc string

  if(lt->bare)
  {
    BUILD(bare_annotation, def,
      NODE(TK_ANNOTATION,
        ID("ponyint_bare")));

    // Record the syntax pass as done to avoid the error about internal
    // annotations.
    ast_pass_record(bare_annotation, PASS_SYNTAX);
    ast_setannotation(def, bare_annotation);
  }

  if(lt->is_addressof)
    ast_add_internal_annotation(def, ADDRESSOF_TYPE_ANNOTATION, opt->strtab);

  // `ast` can already be in the interface for the lambda type around it.
  bool in_alias = (enclosing_alias != NULL) &&
    is_inside_alias_body(ast, enclosing_alias);

  if(in_alias || is_alias_lambda_type(ast_nearest(ast, TK_INTERFACE), opt))
    ast_add_internal_annotation(def, ALIAS_LAMBDA_ANNOTATION, opt->strtab);

  ast_t* file = ast_nearest(ast, TK_FILE);
  ast_append(file, def);
  program_record_anon(def, ast);
  lt->def = def;
}


static ast_result_t lower_lambdatypes(pass_opt_t* opt, lambdatype_t* list)
{
  // Each interface copies the constraints of the enclosing type parameters. So
  // replace all lambda types before the first copy. A lambda type in a copy
  // would need another interface.
  for(lambdatype_t* lt = list; lt != NULL; lt = lt->next)
    replace_lambdatype(opt, lt);

  for(lambdatype_t* lt = list; lt != NULL; lt = lt->next)
    declare_lambdatype(opt, lt);

  // These are the last types in the file.
  if(!ast_passes_types(list->def, opt, opt->program_pass))
    return AST_FATAL;

  for(lambdatype_t* lt = list; lt != NULL; lt = lt->next)
  {
    if(!ast_passes_subtree(&lt->ast, opt, PASS_SUGAR))
      return AST_FATAL;
  }

  return AST_OK;
}


static ast_result_t sugar_lambdatype(pass_opt_t* opt, ast_t** astp)
{
  pony_assert(astp != NULL);
  pony_assert(*astp != NULL);

  lambdatype_t lt;
  read_lambdatype(opt, *astp, &lt);
  ast_result_t r = lower_lambdatypes(opt, &lt);
  *astp = lt.ast;
  return r;
}


// Append the lambda types in a type to the list that ends at end, without the
// ones inside other lambda types. Return the new end.
static lambdatype_t** find_lambdatypes(pass_opt_t* opt, ast_t* type,
  lambdatype_t** end)
{
  if((ast_id(type) == TK_LAMBDATYPE) || (ast_id(type) == TK_BARELAMBDATYPE))
  {
    *end = POOL_ALLOC(lambdatype_t);
    read_lambdatype(opt, type, *end);
    return &(*end)->next;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    end = find_lambdatypes(opt, child, end);

  return end;
}


// Replace the lambda types in the constraints together, so that the order in
// which they are written makes no difference to their interfaces.
static ast_result_t sugar_typeparams(pass_opt_t* opt, ast_t* ast)
{
  lambdatype_t* list = NULL;
  lambdatype_t** end = &list;

  for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
    end = find_lambdatypes(opt, ast_childidx(p, 1), end);

  if(list == NULL)
    return AST_OK;

  ast_result_t r = lower_lambdatypes(opt, list);

  while(list != NULL)
  {
    lambdatype_t* next = list->next;
    POOL_FREE(lambdatype_t, list);
    list = next;
  }

  return r;
}


static ast_result_t sugar_barelambda(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;

  pony_assert(ast != NULL);

  AST_GET_CHILDREN(ast, receiver_cap, name, t_params, params, captures,
    ret_type, raises, body, reference_cap);

  ast_setid(receiver_cap, TK_AT);

  // A capability that isn't written has the position of the token before it.
  // With that, the lambda's folds in pony-lsp hide the `}`. See `Literals.code`
  // in tools/pony-lsp/literals.pony.
  if(ast_id(reference_cap) == TK_NONE)
    ast_setpos(reference_cap, ast_source(ast), ast_line(ast), ast_pos(ast));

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


// A string literal is always a String, so this fold can run before type
// checking. When the receiver isn't a literal, the fold needs its type:
// fold_string_concat_chain in expr/call.c does that one.
static bool fold_string_concat(ast_t** astp, pass_opt_t* opt)
{
  AST_GET_CHILDREN(*astp, left, right, question);

  if((ast_id(left) != TK_STRING) || (ast_id(right) != TK_STRING) ||
    (ast_id(question) != TK_NONE))
    return false;

  ast_t* result = ast_from(*astp, TK_STRING);
  ast_set_name_concat(result, left, right, opt->strtab);
  ast_replace(astp, result);
  return true;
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
    case TK_TYPEPARAMS:          return sugar_typeparams(options, ast);
    case TK_TYPEPARAM:           return sugar_typeparam(ast);
    case TK_CAP_READ:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:        return sugar_cap_set(options, astp);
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
    case TK_AS:                  return sugar_as(ast);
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
