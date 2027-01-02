#include "frame.h"
#include "ast.h"
#include "error.h"
#include "../pkg/program.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

static bool push_frame(typecheck_t* t)
{
  typecheck_frame_t* f = POOL_ALLOC(typecheck_frame_t);

  if(t->frame != NULL)
  {
    memcpy(f, t->frame, sizeof(typecheck_frame_t));
    f->prev = t->frame;
  } else {
    memset(f, 0, sizeof(typecheck_frame_t));
  }

  t->frame = f;
  return true;
}

static void clear_type_context(typecheck_frame_t* f)
{
  f->method_type = NULL;
  f->ffi_type = NULL;
  f->local_type = NULL;
  f->constraint = NULL;
  f->iftype_constraint = NULL;
}

bool frame_push(typecheck_t* t, ast_t* ast)
{
  bool pop = false;

  if(ast == NULL)
  {
    typecheck_frame_t* f = POOL_ALLOC(typecheck_frame_t);
    memset(f, 0, sizeof(typecheck_frame_t));
    f->prev = t->frame;
    t->frame = f;

    return true;
  }

  switch(ast_id(ast))
  {
    case TK_PROGRAM:
      pop = push_frame(t);
      t->frame->module = NULL;
      t->frame->file = NULL;
      break;

    case TK_MODULE:
      pop = push_frame(t);
      t->frame->module = ast;
      t->frame->file = NULL;
      break;

    case TK_FILE:
      pop = push_frame(t);
      t->frame->file = ast;
      t->frame->ifdef_cond = NULL;
      t->frame->ifdef_clause = ast;
      t->frame->literal_ifdef_cond = NULL;
      break;

    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
    {
      pop = push_frame(t);
      t->frame->type = ast;

      // An object literal's type isn't in the `ifdef` that the literal is in.
      ast_t* literal_ifdef = ast_checkflag(ast, AST_FLAG_OBJECT_LITERAL) ?
        program_literal_ifdef(ast) : NULL;

      if(literal_ifdef != NULL)
      {
        t->frame->literal_ifdef_cond = ast_child(literal_ifdef);
        t->frame->ifdef_clause = literal_ifdef;
      }
      break;
    }

    case TK_PROVIDES:
      pop = push_frame(t);
      t->frame->provides = ast;
      break;

    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      pop = push_frame(t);
      t->frame->method = ast;
      // The method of an object literal can be in the body of another method.
      t->frame->method_body = NULL;
      t->frame->method_guard = NULL;
      break;

    case TK_TYPEARGS:
      pop = push_frame(t);
      clear_type_context(t->frame);
      break;

    case TK_CASE:
      pop = push_frame(t);
      t->frame->the_case = ast;
      break;

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      pop = push_frame(t);
      t->frame->try_expr = ast;
      break;

    case TK_DISPOSING_BLOCK:
      pop = push_frame(t);
      break;

    case TK_RECOVER:
      pop = push_frame(t);
      t->frame->recover = ast;
      break;

    default:
    {
      ast_t* parent = ast_parent(ast);

      if(parent == NULL)
        return pop;

      switch(ast_id(parent))
      {
        case TK_TYPEPARAM:
        {
          AST_GET_CHILDREN(parent, id, constraint, def_type);

          if(constraint == ast)
          {
            pop = push_frame(t);
            t->frame->constraint = ast;
          }
          break;
        }

        case TK_LAMBDATYPE:
        case TK_BARELAMBDATYPE:
        {
          AST_GET_CHILDREN(parent, apply_cap, apply_name, apply_t_params,
            params, ret_type, error, interface_cap, ephemeral);

          if((ast_id(ast) != TK_NONE) &&
            ((apply_t_params == ast) || (params == ast) || (ret_type == ast)))
          {
            pop = push_frame(t);
            clear_type_context(t->frame);
          }
          break;
        }

        case TK_NEW:
        case TK_BE:
        case TK_FUN:
        {
          AST_GET_CHILDREN(parent,
            cap, id, typeparams, params, result, guard, error, body);

          if(params == ast)
          {
            pop = push_frame(t);
            t->frame->method_params = ast;
          } else if(result == ast) {
            pop = push_frame(t);
            t->frame->method_type = ast;
          } else if((guard == ast) && (ast_id(ast) != TK_NONE)) {
            pop = push_frame(t);
            t->frame->method_guard = ast;
          } else if(body == ast) {
            pop = push_frame(t);
            t->frame->method_body = ast;

            if(ast_under_method_guard(parent, ast))
              t->frame->iftype_body = ast;
          }
          break;
        }

        case TK_TYPEARGS:
        {
          switch(ast_id(ast_parent(parent)))
          {
            case TK_FFIDECL:
            case TK_FFICALL:
              pop = push_frame(t);
              t->frame->ffi_type = ast;
              break;

            default: {}
          }
          break;
        }

        case TK_PARAM:
        {
          AST_GET_CHILDREN(parent, id, type, def_arg);

          if(type == ast)
          {
            pop = push_frame(t);
            t->frame->local_type = ast;
          } else if(def_arg == ast) {
            pop = push_frame(t);
            t->frame->def_arg = ast;

            if(ast_under_method_guard(ast_parent(ast_parent(parent)), ast))
              t->frame->iftype_body = ast;
          }
          break;
        }

        case TK_VAR:
        case TK_LET:
          if(ast_childidx(parent, 1) == ast)
          {
            pop = push_frame(t);
            t->frame->local_type = ast;
          }
          break;

        case TK_CASE:
          if(ast_child(parent) == ast)
          {
            pop = push_frame(t);
            t->frame->pattern = ast;
          }
          break;

        case TK_AS:
        {
          AST_GET_CHILDREN(parent, expr, type);

          if(type == ast)
          {
            pop = push_frame(t);
            t->frame->as_type = ast;
          }
          break;
        }

        case TK_WHILE:
        {
          AST_GET_CHILDREN(parent, cond, body, else_clause);

          if(cond == ast)
          {
            pop = push_frame(t);
            t->frame->loop = parent;
            t->frame->loop_cond = ast;
          } else if(body == ast) {
            pop = push_frame(t);
            t->frame->loop = parent;
            t->frame->loop_body = ast;
          } else if(else_clause == ast) {
            pop = push_frame(t);
            t->frame->loop_else = ast;
          }
          break;
        }

        case TK_REPEAT:
        {
          AST_GET_CHILDREN(parent, body, cond, else_clause);

          if(body == ast)
          {
            pop = push_frame(t);
            t->frame->loop = parent;
            t->frame->loop_body = ast;
          } else if(cond == ast) {
            pop = push_frame(t);
            t->frame->loop = parent;
            t->frame->loop_cond = ast;
          } else if(else_clause == ast) {
            pop = push_frame(t);
            t->frame->loop_else = ast;
          }
          break;
        }

        case TK_IFDEF:
        {
          AST_GET_CHILDREN(parent, cond, body, else_clause, else_cond);

          if(body == ast)
          {
            pop = push_frame(t);
            t->frame->ifdef_cond = cond;
            t->frame->ifdef_clause = body;
          } else if(else_clause == ast) {
            pop = push_frame(t);
            t->frame->ifdef_cond = else_cond;
            t->frame->ifdef_clause = else_clause;
          }
          break;
        }

        case TK_IFTYPE:
        {
          AST_GET_CHILDREN(parent, l_type, r_type, body);

          pop = push_frame(t);
          if(r_type == ast)
          {
            t->frame->iftype_constraint = ast;
          } else if(body == ast) {
            t->frame->iftype_body = ast;
          }
          break;
        }

        case TK_IFTYPEGUARD:
        {
          AST_GET_CHILDREN(parent, l_type, r_type);

          if(r_type == ast)
          {
            pop = push_frame(t);
            t->frame->iftype_constraint = ast;
          }
          break;
        }

        default: {}
      }
      break;
    }
  }

  return pop;
}

void frame_pop(typecheck_t* t)
{
  typecheck_frame_t* f = t->frame;
  pony_assert(f != NULL);

  t->frame = f->prev;
  POOL_FREE(typecheck_frame_t, f);
}

void typecheck_reset(typecheck_t* t)
{
  astlist_free(t->trait_checks);
  t->trait_checks = NULL;
  astlist_free(t->deferred);
  t->deferred = NULL;
  astlist_free(t->default_checks);
  t->default_checks = NULL;
  t->draining = false;
  t->expr_fatal = false;
}

void typecheck_trait_check_begin(typecheck_t* t, ast_t* entity)
{
  t->trait_checks = astlist_push(t->trait_checks, entity);
}

void typecheck_trait_check_end(typecheck_t* t, ast_t* entity)
{
  ast_t* top = NULL;
  t->trait_checks = astlist_pop(t->trait_checks, &top);
  pony_assert(top == entity);
  (void)top;
  (void)entity;
}

bool typecheck_trait_check_in_progress(typecheck_t* t, ast_t* entity)
{
  return astlist_find(t->trait_checks, entity) != NULL;
}

void typecheck_default_check_begin(typecheck_t* t, ast_t* param)
{
  t->default_checks = astlist_push(t->default_checks, param);
}

bool typecheck_default_check_end(typecheck_t* t, ast_t* param)
{
  if((t->default_checks == NULL) ||
    (astlist_data(t->default_checks) != param))
    return false;

  ast_t* top = NULL;
  t->default_checks = astlist_pop(t->default_checks, &top);
  return true;
}

bool typecheck_default_check_in_progress(typecheck_t* t, ast_t* param)
{
  return astlist_find(t->default_checks, param) != NULL;
}

bool typecheck_any_default_check(typecheck_t* t)
{
  return t->default_checks != NULL;
}

astlist_t* typecheck_default_checks(typecheck_t* t)
{
  return t->default_checks;
}

void typecheck_defer_class(typecheck_t* t, ast_t* entity)
{
  t->deferred = astlist_append(t->deferred, entity);
}

ast_t* typecheck_next_deferred(typecheck_t* t)
{
  if(t->deferred == NULL)
    return NULL;

  ast_t* entity = NULL;
  t->deferred = astlist_pop(t->deferred, &entity);
  return entity;
}

bool typecheck_draining(typecheck_t* t)
{
  return t->draining;
}

void typecheck_set_draining(typecheck_t* t, bool draining)
{
  t->draining = draining;
}

ast_t* frame_loop_cond(ast_t* loop)
{
  return (ast_id(loop) == TK_WHILE) ? ast_child(loop) : ast_childidx(loop, 1);
}

ast_t* frame_loop_part(typecheck_t* t)
{
  ast_t* loop = t->frame->loop;

  if(loop == NULL)
    return NULL;

  // The fields that the frame for one part of a loop doesn't set keep their
  // values from enclosing frames, so compare with the loop's own condition.
  ast_t* cond = frame_loop_cond(loop);

  if(t->frame->loop_cond == cond)
    return cond;

  return t->frame->loop_body;
}
