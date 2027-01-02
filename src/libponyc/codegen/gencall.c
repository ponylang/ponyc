#include "gencall.h"
#include "gengc.h"
#include "genmutate.h"
#include "genoperator.h"
#include "genreference.h"
#include "genexpr.h"
#include "gendesc.h"
#include "genfun.h"
#include "genname.h"
#include "gentagged.h"
#include "gentype.h"
#include "genopt.h"
#include "gentrace.h"
#include "../pkg/ifdef.h"
#include "../pkg/platformfuns.h"
#include "../../common/lto_attributes.h"
#include "../../common/lto_metadata.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../ast/stringtab.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "../pass/expr.h"
#include "../pass/sugar.h"
#include "../pass/traits.h"
#include "../../libponyrt/mem/pool.h"
#include "../../libponyrt/mem/heap.h"
#include "ponyassert.h"
#include <string.h>

struct ffi_decl_t
{
  LLVMValueRef func;
  // First declaration encountered
  ast_t* decl;
  // First call encountered
  ast_t* call;
};

static size_t ffi_decl_hash(ffi_decl_t* d)
{
  return ponyint_hash_ptr(d->func);
}

static bool ffi_decl_cmp(ffi_decl_t* a, ffi_decl_t* b)
{
  return a->func == b->func;
}

static void ffi_decl_free(ffi_decl_t* d)
{
  POOL_FREE(ffi_decl_t, d);
}

DEFINE_HASHMAP(ffi_decls, ffi_decls_t, ffi_decl_t, ffi_decl_hash, ffi_decl_cmp,
  ffi_decl_free);

typedef enum
{
  INLINE_NONE,
  INLINE_PLATFORM,
  INLINE_ADD,
  INLINE_SUB,
  INLINE_MUL,
  INLINE_DIV,
  INLINE_REM,
  INLINE_NEG,
  INLINE_ADD_UNSAFE,
  INLINE_SUB_UNSAFE,
  INLINE_MUL_UNSAFE,
  INLINE_DIV_UNSAFE,
  INLINE_REM_UNSAFE,
  INLINE_NEG_UNSAFE,
  INLINE_AND_SC,
  INLINE_OR_SC,
  INLINE_AND,
  INLINE_OR,
  INLINE_XOR,
  INLINE_NOT,
  INLINE_SHL,
  INLINE_SHR,
  INLINE_SHL_UNSAFE,
  INLINE_SHR_UNSAFE,
  INLINE_EQ,
  INLINE_NE,
  INLINE_LT,
  INLINE_LE,
  INLINE_GE,
  INLINE_GT,
  INLINE_EQ_UNSAFE,
  INLINE_NE_UNSAFE,
  INLINE_LT_UNSAFE,
  INLINE_LE_UNSAFE,
  INLINE_GE_UNSAFE,
  INLINE_GT_UNSAFE
} inline_call_t;

static inline_call_t inline_operator(const char* name, bool native128)
{
  static const struct
  {
    const char* name;
    inline_call_t op;
    bool needs_native128;
  } operators[] =
  {
    {"add", INLINE_ADD, false},
    {"sub", INLINE_SUB, false},
    {"mul", INLINE_MUL, true},
    {"div", INLINE_DIV, true},
    {"rem", INLINE_REM, true},
    {"neg", INLINE_NEG, false},
    {"add_unsafe", INLINE_ADD_UNSAFE, false},
    {"sub_unsafe", INLINE_SUB_UNSAFE, false},
    {"mul_unsafe", INLINE_MUL_UNSAFE, true},
    {"div_unsafe", INLINE_DIV_UNSAFE, true},
    {"rem_unsafe", INLINE_REM_UNSAFE, true},
    {"neg_unsafe", INLINE_NEG_UNSAFE, false},
    {"op_and", INLINE_AND, false},
    {"op_or", INLINE_OR, false},
    {"op_xor", INLINE_XOR, false},
    {"op_not", INLINE_NOT, false},
    {"shl", INLINE_SHL, false},
    {"shr", INLINE_SHR, false},
    {"shl_unsafe", INLINE_SHL_UNSAFE, false},
    {"shr_unsafe", INLINE_SHR_UNSAFE, false},
    {"eq", INLINE_EQ, false},
    {"ne", INLINE_NE, false},
    {"lt", INLINE_LT, false},
    {"le", INLINE_LE, false},
    {"ge", INLINE_GE, false},
    {"gt", INLINE_GT, false},
    {"eq_unsafe", INLINE_EQ_UNSAFE, false},
    {"ne_unsafe", INLINE_NE_UNSAFE, false},
    {"lt_unsafe", INLINE_LT_UNSAFE, false},
    {"le_unsafe", INLINE_LE_UNSAFE, false},
    {"ge_unsafe", INLINE_GE_UNSAFE, false},
    {"gt_unsafe", INLINE_GT_UNSAFE, false}
  };

  for(size_t i = 0; i < sizeof(operators) / sizeof(operators[0]); i++)
  {
    if(strcmp(name, operators[i].name) == 0)
    {
      if(operators[i].needs_native128 && !native128)
        return INLINE_NONE;

      return operators[i].op;
    }
  }

  return INLINE_NONE;
}

// Which inline instructions gen_call compiles this call to, or INLINE_NONE if
// it compiles to a method call.
static inline_call_t inline_call(pass_opt_t* opt,
  deferred_reification_t* reify, ast_t* ast)
{
  AST_GET_CHILDREN(ast, postfix, positional, named, question);

  if((ast_id(postfix) != TK_FUNREF) || (ast_id(named) != TK_NONE))
    return INLINE_NONE;

  AST_GET_CHILDREN(postfix, receiver, method);

  if(ast_id(method) != TK_ID)
    return INLINE_NONE;

  const char* method_name = ast_name(method);

  // Only calls marked by PASS_EXPR short-circuit; reified generic
  // instantiations and explicit op_and/op_or calls do not.
  if(ast_has_annotation(ast, SHORT_CIRCUIT_ANNOTATION, opt->strtab))
  {
    if(strcmp(method_name, "op_and") == 0)
      return INLINE_AND_SC;

    if(strcmp(method_name, "op_or") == 0)
      return INLINE_OR_SC;

    pony_assert(0);
    return INLINE_NONE;
  }

  ast_t* receiver_type = deferred_reify(reify, ast_type(receiver), opt);

  if(ast_id(receiver_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(receiver_type);

    if(unfolded != NULL)
    {
      ast_free_unattached(receiver_type);
      receiver_type = unfolded;
    }
  }

  const char* name = NULL;

  if(ast_id(receiver_type) == TK_NOMINAL)
  {
    AST_GET_CHILDREN(receiver_type, module, id);

    if(strcmp(ast_name(module), "$0") == 0) // Builtin module.
      name = ast_name(id);
  }

  ast_free_unattached(receiver_type);

  if(name == NULL)
    return INLINE_NONE;

  if(strcmp(name, "Bool") == 0)
    return inline_operator(method_name, true);

  static const char* const numbers[] =
  {
    "I8", "I16", "I32", "I64", "ILong", "ISize",
    "U8", "U16", "U32", "U64", "ULong", "USize",
    "F32", "F64"
  };

  for(size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++)
  {
    if(strcmp(name, numbers[i]) == 0)
      return inline_operator(method_name, true);
  }

  if((strcmp(name, "I128") == 0) || (strcmp(name, "U128") == 0))
    return inline_operator(method_name, target_is_native128(opt->triple));

  if(strcmp(name, "Platform") == 0)
    return INLINE_PLATFORM;

  return INLINE_NONE;
}

bool gencall_is_inline(pass_opt_t* opt, deferred_reification_t* reify,
  ast_t* call)
{
  return inline_call(opt, reify, call) != INLINE_NONE;
}

bool gencall_creates_primitive(pass_opt_t* opt, ast_t* call)
{
  AST_GET_CHILDREN(call, postfix, positional, named, question);
  // The receiver must be a type name. Any other receiver is an expression that
  // runs before the constructor.
  ast_t* type = ast_type(call);
  if((ast_id(postfix) != TK_NEWREF) ||
    (ast_id(ast_child(postfix)) != TK_TYPEREF) ||
    (ast_id(positional) != TK_NONE) || (ast_id(named) != TK_NONE) ||
    (type == NULL) || (ast_id(type) != TK_NOMINAL))
    return false;

  const char* name = stringtab(opt->strtab, "create");
  ast_t* def = (ast_t*)ast_data(type);
  if((ast_id(def) != TK_PRIMITIVE) ||
    (ast_name(ast_childidx(postfix, 1)) != name))
    return false;

  ast_t* create = ast_get(def, name);
  if((create == NULL) || (ast_id(create) != TK_NEW))
    return false;

  // The default constructor that sugar adds has the body `true`.
  ast_t* body = ast_childidx(create, 7);
  return (ast_childcount(body) == 1) && (ast_id(ast_child(body)) == TK_TRUE);
}

// Calls m on a receiver of type t, with a collecting call if gengc_call makes
// one. The arguments are those of gengc_call.
static LLVMValueRef call_method(compile_t* c, ast_t* site, reach_type_t* t,
  reach_method_t* m, const char* method_name, LLVMValueRef* args, unsigned n)
{
  LLVMValueRef r = gengc_call(c, site, t, m, method_name, args, n);
  return (r != NULL) ? r : gencall_ordinary(c, t, m, method_name, args, n);
}

LLVMValueRef gencall_default_arg(compile_t* c, reach_type_t* t,
  reach_method_t* m, size_t index)
{
  pony_assert((m->default_args != NULL) && (m->default_args[index] != NULL));
  reach_method_t* default_arg = m->default_args[index];

  // A default argument can't read the receiver. A constructor has no receiver
  // yet, and a bare method never has one.
  LLVMValueRef receiver = LLVMConstNull(((compile_type_t*)t->c_type)->use_type);
  LLVMValueRef value = call_method(c, NULL, t, default_arg, default_arg->name,
    &receiver, 1);
  // Another default argument can collect before the call gets this value.
  return gengc_owned_value(c, value, m->params[index].ast);
}

bool gencall_gc_routable(reach_type_t* t, reach_method_t* m)
{
  // gen_call traps if the members of a type have conflicting methods.
  if((m == NULL) || (m->fun == NULL) || (m->cap == TK_AT) || m->conflict)
    return false;

  // A behavior has no collecting copy, because its call only sends a message.
  // But the sender evaluates its default arguments, and those can collect. And
  // the method that runs for an interface's behavior can be a function.
  token_id kind = ast_id(m->fun->ast);
  if((kind != TK_FUN) && (kind != TK_BE))
    return false;

  switch(t->underlying)
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return true;

    default:
      return false;
  }
}

// Convert a call result to the call's static type, or leave it unboxed when
// narrow is non-NULL and the result is a machine word or tuple. When
// narrow_reify is NULL, copy declared_result_ast into *narrow; otherwise reify
// declared_result_ast through narrow_reify. Use type_use_storage for how a
// value of *narrow is stored. Caller owns *narrow.
static LLVMValueRef finish_call_result(compile_t* c, ast_t* ast,
  LLVMValueRef r, reach_type_t* result_type, ast_t* declared_result_ast,
  deferred_reification_t* narrow_reify, ast_t** narrow)
{
  if((r == NULL) || (r == GEN_NOVALUE) || !is_result_needed(ast, c->opt))
    return r;

  ast_t* call_type = deferred_reify_for_check(c->frame->reify, ast_type(ast),
    c->opt);
  reach_type_t* rt = reach_type(c->reach, call_type, c->opt);

  compile_type_t* result_c = (compile_type_t*)result_type->c_type;
  bool boxed = (result_c->primitive != NULL) ||
    (result_type->underlying == TK_TUPLETYPE);

  // meet_types in reach.c can't always give a combined result that is a subtype
  // of what each member's method returns.
  if((narrow != NULL) && boxed && (rt != NULL) && (rt != result_type) &&
    ((narrow_reify != NULL) ||
      is_subtype(declared_result_ast, call_type, NULL, c->opt)))
  {
    *narrow = (narrow_reify != NULL) ?
      deferred_reify_for_check(narrow_reify, declared_result_ast, c->opt) :
      ast_dup(declared_result_ast);
  }
  else if(rt != NULL)
  {
    r = gen_assign_cast(c, ((compile_type_t*)rt->c_type)->use_type, r,
      result_type->ast_cap);
  }

  ast_free_unattached(call_type);
  return r;
}

static bool inline_op_returns_bool(inline_call_t op)
{
  switch(op)
  {
    case INLINE_AND_SC:
    case INLINE_OR_SC:
    case INLINE_EQ:
    case INLINE_NE:
    case INLINE_LT:
    case INLINE_LE:
    case INLINE_GE:
    case INLINE_GT:
    case INLINE_EQ_UNSAFE:
    case INLINE_NE_UNSAFE:
    case INLINE_LT_UNSAFE:
    case INLINE_LE_UNSAFE:
    case INLINE_GE_UNSAFE:
    case INLINE_GT_UNSAFE:
      return true;

    default:
      return false;
  }
}

static LLVMValueRef special_case_operator(compile_t* c, ast_t* ast,
  inline_call_t op, ast_t** narrow)
{
  AST_GET_CHILDREN(ast, postfix, positional, named, question);
  AST_GET_CHILDREN(postfix, left, method);

  ast_t* right = ast_child(positional);
  // Call evaluation order must match verify/shortcircuit.c (sc_walk_call),
  // verify/exits.c (exits_call) and gen_call_maybe_narrow below: infix binary
  // operators evaluate left before right; explicit calls evaluate provided
  // right before left. If these disagree, codegen can read a variable before it
  // is assigned or after it is consumed. No operator that is inlined has a
  // default argument.
  pony_assert((right == NULL) || !arg_is_omitted(right, c->opt->strtab));
  bool left_first = ast_has_annotation(ast, INFIX_BINOP_ANNOTATION,
    c->opt->strtab);
  LLVMValueRef value = NULL;

  codegen_debugloc(c, ast);
  ast_t* saved_mutate_ast = c->frame->mutate_ast;
  c->frame->mutate_ast = ast;

  switch(op)
  {
    case INLINE_ADD:
      value = gen_add(c, ast, left, right, true, left_first);
      break;
    case INLINE_SUB:
      value = gen_sub(c, ast, left, right, true, left_first);
      break;
    case INLINE_MUL:
      value = gen_mul(c, ast, left, right, true, left_first);
      break;
    case INLINE_DIV:
      value = gen_div(c, ast, left, right, true, left_first);
      break;
    case INLINE_REM:
      value = gen_rem(c, ast, left, right, true, left_first);
      break;
    case INLINE_NEG:
      value = gen_neg(c, left, true);
      break;
    case INLINE_ADD_UNSAFE:
      value = gen_add(c, ast, left, right, false, left_first);
      break;
    case INLINE_SUB_UNSAFE:
      value = gen_sub(c, ast, left, right, false, left_first);
      break;
    case INLINE_MUL_UNSAFE:
      value = gen_mul(c, ast, left, right, false, left_first);
      break;
    case INLINE_DIV_UNSAFE:
      value = gen_div(c, ast, left, right, false, left_first);
      break;
    case INLINE_REM_UNSAFE:
      value = gen_rem(c, ast, left, right, false, left_first);
      break;
    case INLINE_NEG_UNSAFE:
      value = gen_neg(c, left, false);
      break;
    case INLINE_AND_SC:
      value = gen_and_sc(c, ast, left, right);
      break;
    case INLINE_OR_SC:
      value = gen_or_sc(c, ast, left, right);
      break;
    case INLINE_AND:
      value = gen_and(c, ast, left, right, left_first);
      break;
    case INLINE_OR:
      value = gen_or(c, ast, left, right, left_first);
      break;
    case INLINE_XOR:
      value = gen_xor(c, ast, left, right, left_first);
      break;
    case INLINE_NOT:
      value = gen_not(c, left);
      break;
    case INLINE_SHL:
      value = gen_shl(c, ast, left, right, true, left_first);
      break;
    case INLINE_SHR:
      value = gen_shr(c, ast, left, right, true, left_first);
      break;
    case INLINE_SHL_UNSAFE:
      value = gen_shl(c, ast, left, right, false, left_first);
      break;
    case INLINE_SHR_UNSAFE:
      value = gen_shr(c, ast, left, right, false, left_first);
      break;
    case INLINE_EQ:
      value = gen_eq(c, ast, left, right, true, left_first);
      break;
    case INLINE_NE:
      value = gen_ne(c, ast, left, right, true, left_first);
      break;
    case INLINE_LT:
      value = gen_lt(c, ast, left, right, true, left_first);
      break;
    case INLINE_LE:
      value = gen_le(c, ast, left, right, true, left_first);
      break;
    case INLINE_GE:
      value = gen_ge(c, ast, left, right, true, left_first);
      break;
    case INLINE_GT:
      value = gen_gt(c, ast, left, right, true, left_first);
      break;
    case INLINE_EQ_UNSAFE:
      value = gen_eq(c, ast, left, right, false, left_first);
      break;
    case INLINE_NE_UNSAFE:
      value = gen_ne(c, ast, left, right, false, left_first);
      break;
    case INLINE_LT_UNSAFE:
      value = gen_lt(c, ast, left, right, false, left_first);
      break;
    case INLINE_LE_UNSAFE:
      value = gen_le(c, ast, left, right, false, left_first);
      break;
    case INLINE_GE_UNSAFE:
      value = gen_ge(c, ast, left, right, false, left_first);
      break;
    case INLINE_GT_UNSAFE:
      value = gen_gt(c, ast, left, right, false, left_first);
      break;
    default:
      pony_assert(0);
  }

  c->frame->mutate_ast = saved_mutate_ast;

  if((value != NULL) && (value != GEN_NOVALUE) &&
    is_result_needed(ast, c->opt))
  {
    ast_t* res_ast;
    ast_t* declared_ast;

    if(inline_op_returns_bool(op))
    {
      res_ast = type_builtin(c->opt, ast, "Bool");
      declared_ast = res_ast;
    }
    else
    {
      res_ast = deferred_reify(c->frame->reify, ast_type(left), c->opt);
      declared_ast = replace_cap_and_ephemeral(res_ast, TK_VAL, TK_NONE);
    }

    reach_type_t* res_type = reach_type(c->reach, res_ast, c->opt);
    pony_assert(res_type != NULL);

    value = finish_call_result(c, ast, value, res_type, declared_ast,
      NULL, narrow);

    if(declared_ast != res_ast)
      ast_free_unattached(declared_ast);
    ast_free_unattached(res_ast);
  }

  codegen_debugloc(c, NULL);

  return value;
}

// A constructor's receiver that names a local or a field can name storage that
// isn't set yet or is consumed: pass/refer.c (refer_def_names_constructor)
// allows an unassigned or consumed local or field as the receiver of a
// constructor on its type, and verify/shortcircuit.c (sc_field_use_error,
// SC_USE_CTOR_RECEIVER) allows a consumed `this.f` inside the expression that
// reassigns it. Such a receiver must not be read at runtime, or codegen reads
// uninitialized or consumed storage. A receiver that names a type, this, a
// local, a parameter, or a field of one of those has no side effects, so
// skipping it is safe.
static bool receiver_has_no_effects(ast_t* receiver)
{
  switch(ast_id(receiver))
  {
    case TK_TYPEREF:
    case TK_THIS:
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      return true;

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
      return receiver_has_no_effects(ast_child(receiver));

    default:
      return false;
  }
}

typedef enum
{
  CALL_EVAL_OK,
  CALL_EVAL_NOVALUE,
  CALL_EVAL_ERR
} call_eval_t;

static LLVMValueRef call_eval_abort_value(call_eval_t status)
{
  pony_assert(status != CALL_EVAL_OK);
  return (status == CALL_EVAL_NOVALUE) ? GEN_NOVALUE : NULL;
}

// Generates a receiver that the call doesn't use, so that its side effects
// happen. Skips a receiver that only names something.
static call_eval_t gen_unused_receiver(compile_t* c, ast_t* receiver)
{
  if(receiver_has_no_effects(receiver))
    return CALL_EVAL_OK;

  LLVMValueRef value = gen_expr(c, receiver);

  if(value == NULL)
    return CALL_EVAL_ERR;

  if(value == GEN_NOVALUE)
    return CALL_EVAL_NOVALUE;

  return CALL_EVAL_OK;
}

static LLVMValueRef special_case_platform(compile_t* c, ast_t* ast)
{
  AST_GET_CHILDREN(ast, postfix, positional, named, question);
  AST_GET_CHILDREN(postfix, receiver, method);

  call_eval_t recv_status = gen_unused_receiver(c, receiver);

  if(recv_status != CALL_EVAL_OK)
    return call_eval_abort_value(recv_status);

  const char* method_name = ast_name(method);
  bool is_target;

  if(os_is_target(method_name, c->opt->release, &is_target, c->opt))
    return LLVMConstInt(c->i1, is_target ? 1 : 0, false);

  ast_error(c->opt->check.errors, ast, "unknown Platform setting");
  return NULL;
}

static bool special_case_call(compile_t* c, ast_t* ast, LLVMValueRef* value,
  ast_t** narrow)
{
  inline_call_t op = inline_call(c->opt, c->frame->reify, ast);

  switch(op)
  {
    case INLINE_NONE:
      return false;

    case INLINE_PLATFORM:
      *value = special_case_platform(c, ast);
      return true;

    default:
      *value = special_case_operator(c, ast, op, narrow);
      return true;
  }
}

static bool contains_boxable(ast_t* type);

static bool is_boxed_mismatch(reach_type_t* param, reach_type_t* sub_param)
{
  if(!param->can_be_boxed)
    return false;

  if(!sub_param->can_be_boxed)
    return true;

  if(param->underlying == TK_TUPLETYPE)
  {
    ast_t* child = ast_child(param->ast);
    while(child != NULL)
    {
      if(contains_boxable(child))
        return true;

      child = ast_sibling(child);
    }
  }

  return false;
}

static bool has_boxed_param_mismatch(reach_method_t* m,
  reach_method_t* m_sub)
{
  // A direct call only passes the arguments that m has.
  if(m->param_count != m_sub->param_count)
    return true;

  for(size_t i = 0; i < m->param_count; i++)
  {
    if(is_boxed_mismatch(m->params[i].type, m_sub->params[i].type))
      return true;
  }

  return false;
}

// Returns `sub`'s own method if it can be called directly with `m`'s
// signature, or NULL if a direct call must try the vtable slot method instead.
static reach_method_t* devirt_candidate_method(compile_t* c,
  reach_type_t* sub, reach_method_t* m, const char* method_name)
{
  if(sub->can_be_boxed)
    return NULL;

  reach_method_t* m_sub = reach_method(sub, m->cap, method_name,
    m->typeargs, c->opt);

  if(m_sub == NULL)
    return NULL;

  // Differences like partiality change the representation name and may require
  // a forwarding wrapper with a different calling convention. The types of
  // tuples in the mangled name don't matter: a direct call boxes nothing.
  if(m_sub->representation_name != m->representation_name)
    return NULL;

  if(has_boxed_param_mismatch(m, m_sub))
    return NULL;

  compile_method_t* c_m_sub = (compile_method_t*)m_sub->c_method;

  if((c_m_sub == NULL) || (c_m_sub->func == NULL))
    return NULL;

  return m_sub;
}

// Whether struct_cast can convert a value of type `from` to `to`.
static bool same_shape(LLVMTypeRef from, LLVMTypeRef to)
{
  if(from == to)
    return true;

  if((LLVMGetTypeKind(from) != LLVMStructTypeKind) ||
    (LLVMGetTypeKind(to) != LLVMStructTypeKind) ||
    LLVMIsOpaqueStruct(from) || LLVMIsOpaqueStruct(to) ||
    (LLVMCountStructElementTypes(from) != LLVMCountStructElementTypes(to)))
    return false;

  for(unsigned i = 0; i < LLVMCountStructElementTypes(from); i++)
  {
    if(!same_shape(LLVMStructGetTypeAtIndex(from, i),
      LLVMStructGetTypeAtIndex(to, i)))
      return false;
  }

  return true;
}

static bool same_signature_shape(LLVMTypeRef from, LLVMTypeRef to)
{
  unsigned count = LLVMCountParamTypes(from);

  if((count != LLVMCountParamTypes(to)) ||
    !same_shape(LLVMGetReturnType(from), LLVMGetReturnType(to)))
    return false;

  if(count == 0)
    return true;

  size_t size = count * 2 * sizeof(LLVMTypeRef);
  LLVMTypeRef* params = (LLVMTypeRef*)ponyint_pool_alloc_size(size);
  LLVMGetParamTypes(from, params);
  LLVMGetParamTypes(to, params + count);
  bool same = true;

  for(unsigned i = 0; same && (i < count); i++)
    same = same_shape(params[i], params[count + i]);

  ponyint_pool_free_size(size, params);
  return same;
}

static LLVMValueRef struct_cast(compile_t* c, LLVMValueRef value,
  LLVMTypeRef type)
{
  if(LLVMTypeOf(value) == type)
    return value;

  LLVMValueRef result = LLVMGetUndef(type);

  for(unsigned i = 0; i < LLVMCountStructElementTypes(type); i++)
  {
    LLVMValueRef element = struct_cast(c,
      LLVMBuildExtractValue(c->builder, value, i, ""),
      LLVMStructGetTypeAtIndex(type, i));
    result = LLVMBuildInsertValue(c->builder, result, element, i, "");
  }

  return result;
}

// Calls `func` with its own LLVM function type, converting struct-shaped
// arguments and the return value to match `type`. Each tuple type has its own
// LLVM struct type, and LLVM can fail to inline a call whose type differs from
// the callee's.
static LLVMValueRef call_candidate(compile_t* c, LLVMTypeRef type,
  LLVMValueRef func, LLVMValueRef* args, size_t count, bool pony_abi)
{
  LLVMTypeRef func_type = LLVMGlobalGetValueType(func);

  if(func_type == type)
    return codegen_call(c, type, func, args, count, pony_abi);

  pony_assert(same_signature_shape(func_type, type));

  size_t size = count * sizeof(LLVMValueRef);
  LLVMValueRef* values = (LLVMValueRef*)ponyint_pool_alloc_size(size);
  LLVMTypeRef* params = (LLVMTypeRef*)ponyint_pool_alloc_size(size);
  LLVMGetParamTypes(func_type, params);

  for(size_t i = 0; i < count; i++)
    values[i] = struct_cast(c, args[i], params[i]);

  LLVMValueRef result = codegen_call(c, func_type, func, values, count,
    pony_abi);
  ponyint_pool_free_size(size, params);
  ponyint_pool_free_size(size, values);
  return struct_cast(c, result, LLVMGetReturnType(type));
}

// The function that a direct call to method m runs on an object of the type
// `sub`, or NULL if the call must go through the vtable. Sets `needs_test` to
// true if the caller has to test that the receiver is a `sub`, and leaves it
// alone otherwise.
static LLVMValueRef devirt_candidate_func(compile_t* c, reach_type_t* sub,
  reach_method_t* m, const char* method_name, bool* needs_test)
{
  LLVMTypeRef type = ((compile_method_t*)m->c_method)->func_type;
  reach_method_t* m_sub = m->omits ? NULL :
    devirt_candidate_method(c, sub, m, method_name);

  if(m_sub != NULL)
  {
    LLVMValueRef raw_func = ((compile_method_t*)m_sub->c_method)->func;

    if((m->cap == TK_AT) ||
      same_signature_shape(LLVMGlobalGetValueType(raw_func), type))
      return codegen_resolve_function(c, raw_func);
  }

  // The vtable of a boxed value has a wrapper that unboxes the receiver. A bare
  // method has no receiver.
  if(sub->can_be_boxed && (m->cap != TK_AT))
    return NULL;

  reach_method_t* slot = reach_method_for_slot(sub, method_name, m);
  compile_method_t* c_slot = (slot != NULL) ?
    (compile_method_t*)slot->c_method : NULL;

  if((c_slot == NULL) || (c_slot->func == NULL))
    return NULL;

  if(m->cap == TK_AT)
  {
    return (m->omits ||
      (slot->representation_name == m->representation_name)) ?
      codegen_resolve_function(c, c_slot->func) : NULL;
  }

  if(!same_signature_shape(LLVMGlobalGetValueType(c_slot->func), type))
    return NULL;

  // c_slot->func is a forwarding method, or the type's own method if m has a
  // tuple parameter. LLVM can inline a direct call to a forwarding method, and
  // then HeapToStack can remove a box that only the conversion needs.
  if(!m->omits)
    *needs_test = true;

  return codegen_resolve_function(c, c_slot->func);
}

static void return_call(compile_t* c, LLVMValueRef call)
{
  LLVMTypeRef type = LLVMGetReturnType(
    LLVMGlobalGetValueType(codegen_fun(c)));
  if(type == c->void_type)
    LLVMBuildRetVoid(c->builder);
  else if(LLVMTypeOf(call) == c->void_type)
    LLVMBuildRet(c->builder, codegen_resolve_global(c, c->none_instance));
  else
    LLVMBuildRet(c->builder, call);
}

#define GUARDED_DEVIRT_MAX 4

static size_t devirt_count(reach_type_t* t)
{
  size_t count = 0;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;
  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(gencall_is_concrete(sub) && (++count > GUARDED_DEVIRT_MAX))
      break;
  }
  return count;
}

bool gencall_is_concrete(reach_type_t* t)
{
  return (t->underlying == TK_CLASS) || (t->underlying == TK_ACTOR) ||
    (t->underlying == TK_PRIMITIVE);
}

// Whether a function with m's signature can call `target`, which reach_runs_for
// gave for m and which can have more parameters, without converting an argument
// or the result.
static bool same_present_types(reach_method_t* m, reach_method_t* target)
{
  compile_method_t* c_m = (compile_method_t*)m->c_method;
  compile_method_t* c_target = (compile_method_t*)target->c_method;
  pony_assert(target->param_count >= m->param_count);

  if((c_m->is_partial != c_target->is_partial) ||
    (LLVMGetReturnType(c_m->func_type) !=
      LLVMGetReturnType(c_target->func_type)))
    return false;

  for(size_t i = 0; i < m->param_count; i++)
  {
    reach_type_t* from = m->params[i].type;
    reach_type_t* to = target->params[reach_target_index(m, target, i)].type;

    if((((compile_type_t*)from->c_type)->use_type !=
      ((compile_type_t*)to->c_type)->use_type) || is_boxed_mismatch(from, to))
      return false;
  }

  return true;
}

reach_method_t* gencall_gc_default(reach_method_t* m, reach_method_t* target,
  size_t index)
{
  return (reach_source_index(m, target, index) == REACH_OMITTED) ?
    target->default_args[index] : NULL;
}

reach_method_t* gencall_gc_concrete(compile_t* c, reach_type_t* sub,
  reach_method_t* m)
{
  if(!gencall_is_concrete(sub))
    return NULL;
  const char* method_name = ast_name(ast_childidx(m->fun->ast, 1));

  reach_method_t* own = sub->can_be_boxed ? NULL :
    reach_method(sub, m->cap, method_name, m->typeargs, c->opt);
  reach_method_t* target = reach_runs_for(own, m, c->opt);

  if((target == NULL) || (target->fun == NULL) ||
    !same_present_types(m, target))
    return NULL;
  return target;
}

static void mark_virtual_call(compile_t* c, reach_type_t* t,
  reach_method_t* m, const char* method_name, LLVMValueRef func,
  LLVMValueRef call);

// Whether a default argument that a dispatch for m evaluates to call target, a
// method of sub, has a collecting copy.
static bool has_collecting_default(compile_t* c, reach_type_t* sub,
  reach_method_t* m, reach_method_t* target)
{
  for(size_t i = 0; i < target->param_count; i++)
  {
    reach_method_t* default_arg = gencall_gc_default(m, target, i);
    if((default_arg != NULL) && gengc_method_has_copy(c, sub, default_arg))
      return true;
  }
  return false;
}

// What a collecting dispatch does for one type.
typedef struct dispatch_arm_t
{
  // What gencall_gc_concrete gives.
  reach_method_t* target;
  // Whether the arm calls the collecting copy of target.
  bool calls_copy;
  // Whether the actor can collect in target or in a default argument.
  bool collects;
} dispatch_arm_t;

static dispatch_arm_t dispatch_arm(compile_t* c, reach_type_t* sub,
  reach_method_t* m)
{
  dispatch_arm_t arm = {gencall_gc_concrete(c, sub, m), false, false};
  if(arm.target != NULL)
  {
    arm.calls_copy = gengc_arm_copy(c, sub, m) != NULL;
    arm.collects = arm.calls_copy ||
      has_collecting_default(c, sub, m, arm.target);
  }
  return arm;
}

// Calls fun, which is what arm calls, from a collecting dispatch for m. Fills
// in the parameters that m doesn't have with their default arguments. `args` is
// the dispatch's parameters. The last one is the parent frame, which only a
// collecting copy takes.
static LLVMValueRef call_with_defaults(compile_t* c, reach_type_t* sub,
  dispatch_arm_t* arm, reach_method_t* m, LLVMValueRef fun,
  LLVMValueRef* args)
{
  reach_method_t* own = arm->target;
  size_t count = own->param_count + (arm->calls_copy ? 2 : 1);
  size_t size = count * sizeof(LLVMValueRef);
  LLVMValueRef* values = (LLVMValueRef*)ponyint_pool_alloc_size(size);

  // The caller of this dispatch roots the receiver and an argument only if it
  // uses them after the call. So this dispatch has to root them while a default
  // argument runs. They get the types that `own` declares and not those of m,
  // because the methods of several types can share m and declare different
  // types.
  values[0] = gengc_owned_receiver(c, args[0], sub, own);
  for(size_t i = 0; i < own->param_count; i++)
  {
    size_t index = reach_source_index(m, own, i);
    values[i + 1] = (index == REACH_OMITTED) ? NULL :
      gengc_owned_value(c, args[index + 1], own->params[i].ast);
  }

  for(size_t i = 0; i < own->param_count; i++)
  {
    if(values[i + 1] == NULL)
      values[i + 1] = gencall_default_arg(c, sub, own, i);
  }

  if(arm->calls_copy)
    values[count - 1] = args[m->param_count + 1];

  LLVMValueRef call = codegen_call(c, LLVMGlobalGetValueType(fun), fun, values,
    count, true);
  ponyint_pool_free_size(size, values);
  return call;
}

// Calls arm's target, which isn't NULL, from a collecting dispatch for m.
// `args` is the dispatch's parameters.
static LLVMValueRef call_target(compile_t* c, reach_type_t* sub,
  dispatch_arm_t* arm, reach_method_t* m, LLVMValueRef* args)
{
  LLVMValueRef fun = arm->calls_copy ? genfun_gc_target(c, sub, arm->target) :
    codegen_resolve_function(c,
      ((compile_method_t*)arm->target->c_method)->func);
  LLVMTypeRef type = LLVMGlobalGetValueType(fun);
  size_t count = arm->target->param_count + (arm->calls_copy ? 2 : 1);
  pony_assert(count == LLVMCountParamTypes(type));
  if(reach_fills_defaults(m, arm->target))
    return call_with_defaults(c, sub, arm, m, fun, args);

  return codegen_call(c, type, fun, args, count, true);
}

// Ends an arm of a collecting dispatch for m with call's result. polls is true
// if the arm has to poll first.
static void return_arm(compile_t* c, LLVMValueRef call, reach_method_t* m,
  bool polls)
{
  if(polls)
    call = gengc_dispatch_poll(c, call, m);
  return_call(c, call);
}

// Whether the actor can collect in an arm of a collecting dispatch for (t, m).
static bool dispatch_collects(compile_t* c, reach_type_t* t, reach_method_t* m)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;
  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(dispatch_arm(c, sub, m).collects)
      return true;
  }
  return false;
}

LLVMValueRef gencall_gc_dispatch(compile_t* c, reach_type_t* t,
  reach_method_t* m, bool loop_polls, bool tail)
{
  // A loop with its own poll can collect between virtual calls. Keep the
  // ordinary vtable call when selecting collecting targets needs more
  // branches than guarded devirtualization allows.
  bool few = devirt_count(t) <= GUARDED_DEVIRT_MAX;
  if(loop_polls && !few)
    return NULL;
  const char* name = genname_program_fn(m->full_name,
    tail ? ".gc.tail_dispatch" : ".gc.dispatch", c->opt->strtab);
  LLVMValueRef fun = LLVMGetNamedFunction(c->module, name);
  if(fun != NULL)
    return fun;
  if(!dispatch_collects(c, t, m))
    return NULL;

  LLVMTypeRef ordinary = ((compile_method_t*)m->c_method)->func_type;
  unsigned n = LLVMCountParamTypes(ordinary);
  size_t bytes = (n + 1) * sizeof(LLVMValueRef);
  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(bytes);
  LLVMBasicBlockRef caller = LLVMGetInsertBlock(c->builder);
  LLVMMetadataRef location = LLVMGetCurrentDebugLocation2(c->builder);

  LLVMTypeRef* params = (LLVMTypeRef*)args;
  LLVMGetParamTypes(ordinary, params);
  params[n] = c->ptr;
  LLVMTypeRef result = genfun_gc_returns_nothing(m) ? c->void_type :
    LLVMGetReturnType(ordinary);
  fun = codegen_addfun(c, name,
    LLVMFunctionType(result, params, n + 1, false), true);
  LLVMSetLinkage(fun, LLVMPrivateLinkage);
  LLVMAttributeRef collecting = LLVMCreateStringAttribute(c->context,
    PONY_ATTR_GC_COLLECTING, sizeof(PONY_ATTR_GC_COLLECTING) - 1, "", 0);
  LLVMAddAttributeAtIndex(fun, LLVMAttributeFunctionIndex, collecting);
  if(tail)
  {
    LLVMAttributeRef tail_dispatch = LLVMCreateStringAttribute(c->context,
      PONY_ATTR_GC_TAIL_DISPATCH, sizeof(PONY_ATTR_GC_TAIL_DISPATCH) - 1,
      "", 0);
    LLVMAddAttributeAtIndex(fun, LLVMAttributeFunctionIndex, tail_dispatch);
  }
  LLVMSetCurrentDebugLocation2(c->builder, NULL);
  codegen_startfun(c, fun, NULL, NULL, NULL, false);
  LLVMGetParams(fun, args);
  gengc_start_dispatch(c, args[n]);
  LLVMValueRef desc = gentagged_fetch_desc_or_heap(c, args[0], t,
    "gc_dispatch");
  LLVMBasicBlockRef fallback = codegen_block(c, "ordinary");
  LLVMValueRef dispatch = LLVMBuildSwitch(c->builder, gendesc_typeid(c, desc),
    fallback, 0);

  // A direct call names the function that it runs, so LLVM can use that
  // function's attributes. A call through the vtable doesn't name it. If this
  // dispatch has a vtable call, RemoveIdlePolls (src/libponylto/idle_polls.cc)
  // keeps the polls of every copy that calls the dispatch.
  const char* method_name = ast_name(ast_childidx(m->fun->ast, 1));
  // With few subtypes, no type outside t->subtypes should get here. See
  // gen_guarded_devirt_call. With more, ordinary calls use the vtable, so here
  // it stays the default.
  bool needs_vtable = !few;
  bool needs_test = false;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;
  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    if(!gencall_is_concrete(sub))
      continue;
    dispatch_arm_t arm = dispatch_arm(c, sub, m);
    if(!few && !arm.collects)
      continue;
    // If gencall_gc_concrete gives no method, the type's forwarding method for
    // m can still have a function to call directly.
    LLVMValueRef slot = (arm.target == NULL) ?
      devirt_candidate_func(c, sub, m, method_name, &needs_test) : NULL;
    if((arm.target == NULL) && (slot == NULL))
    {
      needs_vtable = true;
      continue;
    }

    LLVMBasicBlockRef branch = codegen_block(c, arm.collects ? "collecting" :
      "direct");
    LLVMAddCase(dispatch, LLVMConstInt(c->i32, sub->type_id, false), branch);
    LLVMPositionBuilderAtEnd(c->builder, branch);
    LLVMValueRef call = (arm.target != NULL) ?
      call_target(c, sub, &arm, m, args) :
      call_candidate(c, ordinary, slot, args, n, true);
    // A recursive copy polls before it returns.
    bool polled = arm.calls_copy && gengc_method_recursive(arm.target);
    // If the dispatch is inlined, this becomes the caller's tail call.
    if(tail && polled && c->opt->release)
      LLVMSetTailCall(call, true);
    return_arm(c, call, m, tail && !polled);
  }

  LLVMPositionBuilderAtEnd(c->builder, fallback);
  if(needs_vtable)
  {
    LLVMValueRef fn = gendesc_vtable(c, desc, m->vtable_index);
    LLVMValueRef call = codegen_call(c, ordinary, fn, args, n, true);
    mark_virtual_call(c, t, m, method_name, fn, call);
    return_arm(c, call, m, tail);
  } else if(needs_test) {
    codegen_trap(c);
  } else {
    LLVMBuildUnreachable(c->builder);
  }
  codegen_finishfun(c);
  ponyint_pool_free_size(bytes, args);
  LLVMPositionBuilderAtEnd(c->builder, caller);
  LLVMSetCurrentDebugLocation2(c->builder, location);
  return fun;
}

static LLVMValueRef try_single_subtype_devirt(compile_t* c,
  reach_type_t* t, reach_method_t* m, const char* method_name)
{
  size_t concrete_count = 0;
  reach_type_t* only_sub = NULL;
  size_t si = HASHMAP_BEGIN;
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&t->subtypes, &si)) != NULL)
  {
    switch(sub->underlying)
    {
      case TK_PRIMITIVE:
      case TK_CLASS:
      case TK_ACTOR:
        concrete_count++;
        only_sub = sub;

        if(concrete_count > 1)
          return NULL;

        break;

      default:
        break;
    }
  }

  if((concrete_count != 1) || (only_sub == NULL))
    return NULL;

  bool needs_test = false;
  LLVMValueRef func = devirt_candidate_func(c, only_sub, m, method_name,
    &needs_test);

  // Nothing tests the type of the receiver before func runs.
  return needs_test ? NULL : func;
}


typedef struct guarded_devirt_candidate_t
{
  reach_type_t* sub;
  LLVMValueRef func;
} guarded_devirt_candidate_t;

// Collect concrete subtypes eligible for guarded devirtualization. Returns
// the number of candidates found (0 means guarded devirt should not fire). Sets
// `needs_test` to true if devirt_candidate_func does so for one of them.
static size_t collect_guarded_devirt_candidates(compile_t* c,
  reach_type_t* t, reach_method_t* m, const char* method_name,
  guarded_devirt_candidate_t* candidates, bool* needs_test)
{
  size_t concrete_count = devirt_count(t);
  size_t candidate_count = 0;
  size_t si;
  reach_type_t* sub;
  if((concrete_count == 0) || (concrete_count > GUARDED_DEVIRT_MAX))
    return 0;

  si = HASHMAP_BEGIN;

  while((sub = reach_type_cache_next(&t->subtypes, &si)) != NULL)
  {
    switch(sub->underlying)
    {
      case TK_PRIMITIVE:
      case TK_CLASS:
      case TK_ACTOR:
      {
        LLVMValueRef func = devirt_candidate_func(c, sub, m, method_name,
          needs_test);

        if(func == NULL)
          return 0;

        candidates[candidate_count].sub = sub;
        candidates[candidate_count].func = func;
        candidate_count++;
        break;
      }

      default:
        break;
    }
  }

  return candidate_count;
}

// Emit a guarded devirtualization cascade for 2–GUARDED_DEVIRT_MAX concrete
// subtypes, or for one if devirt_candidate_func sets `needs_test`. Returns the
// call result, or NULL if guarded devirt is not applicable.
//
// Every type of the receiver should be in t's subtypes. But if is_subtype is
// wrong, a type can be missing. If `needs_test` is true, each candidate has a
// guard, and the call traps for a missing type. Otherwise the last candidate
// has no guard, and its method runs.
static LLVMValueRef gen_guarded_devirt_call(compile_t* c, reach_type_t* t,
  reach_method_t* m, LLVMValueRef l_value, const char* method_name,
  LLVMTypeRef func_type, LLVMValueRef* args, size_t arg_count, bool set_noalias)
{
  guarded_devirt_candidate_t candidates[GUARDED_DEVIRT_MAX];

  bool needs_test = false;
  size_t count = collect_guarded_devirt_candidates(c, t, m, method_name,
    candidates, &needs_test);

  // try_single_subtype_devirt makes a direct call without a guard.
  if((count == 0) || ((count == 1) && !needs_test))
    return NULL;

  LLVMValueRef desc = gentagged_fetch_desc_or_heap(c, l_value, t, "gdevirt");
  LLVMTypeRef ret_type = LLVMGetReturnType(func_type);

  LLVMBasicBlockRef merge_block = codegen_block(c, "gdevirt_merge");

  LLVMValueRef results[GUARDED_DEVIRT_MAX];
  LLVMBasicBlockRef from_blocks[GUARDED_DEVIRT_MAX];

  for(size_t i = 0; i < count; i++)
  {
    LLVMBasicBlockRef call_block = codegen_block(c, "gdevirt_hit");

    if(needs_test || (i < (count - 1)))
    {
      LLVMBasicBlockRef next_block = codegen_block(c, "gdevirt_next");

      compile_type_t* c_sub = (compile_type_t*)candidates[i].sub->c_type;
      LLVMValueRef is_match = LLVMBuildICmp(c->builder, LLVMIntEQ, desc,
        codegen_resolve_global(c, c_sub->desc), "");
      LLVMBuildCondBr(c->builder, is_match, call_block, next_block);

      LLVMMoveBasicBlockAfter(call_block,
        LLVMGetInsertBlock(c->builder));
      LLVMPositionBuilderAtEnd(c->builder, call_block);
      results[i] = call_candidate(c, func_type, candidates[i].func, args,
        arg_count, set_noalias);
      from_blocks[i] = LLVMGetInsertBlock(c->builder);
      LLVMBuildBr(c->builder, merge_block);

      LLVMMoveBasicBlockAfter(next_block, from_blocks[i]);
      LLVMPositionBuilderAtEnd(c->builder, next_block);
    }
    else
    {
      // Last candidate: no guard.
      LLVMBuildBr(c->builder, call_block);

      LLVMMoveBasicBlockAfter(call_block,
        LLVMGetInsertBlock(c->builder));
      LLVMPositionBuilderAtEnd(c->builder, call_block);
      results[i] = call_candidate(c, func_type, candidates[i].func, args,
        arg_count, set_noalias);
      from_blocks[i] = LLVMGetInsertBlock(c->builder);
      LLVMBuildBr(c->builder, merge_block);
    }
  }

  if(needs_test)
    codegen_trap(c);

  LLVMMoveBasicBlockAfter(merge_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, merge_block);

  LLVMValueRef result;

  if(ret_type != c->void_type)
  {
    result = LLVMBuildPhi(c->builder, ret_type, "");
    LLVMAddIncoming(result, results, from_blocks, (unsigned int)count);
  }
  else
  {
    result = LLVMConstNull(c->ptr);
  }

  // Guarded devirt cascades inflate the function's inline cost past LLVM's
  // default threshold. Raise the threshold for these functions so LTO inlines
  // them into callers where concrete types become visible.
  // Skip in sanitizer builds — the extra inlining is a performance
  // optimization that multiplies compile time under instrumentation.
#if !defined(PONY_SANITIZER)
  // Skip if the user already set an inline annotation (\inline\, \inline(N)\,
  // or \noinline\) — those take precedence.
  LLVMValueRef fn = codegen_fun(c);
  unsigned always_kind =
    LLVMGetEnumAttributeKindForName("alwaysinline", 12);
  unsigned noinline_kind =
    LLVMGetEnumAttributeKindForName("noinline", 8);

  bool has_user_inline =
    (LLVMGetEnumAttributeAtIndex(fn, LLVMAttributeFunctionIndex,
      always_kind) != NULL) ||
    (LLVMGetEnumAttributeAtIndex(fn, LLVMAttributeFunctionIndex,
      noinline_kind) != NULL) ||
    (LLVMGetStringAttributeAtIndex(fn, LLVMAttributeFunctionIndex,
      "function-inline-threshold",
      strlen("function-inline-threshold")) != NULL);

  if(!has_user_inline)
  {
    LLVMAttributeRef threshold_attr = LLVMCreateStringAttribute(
      c->context, "function-inline-threshold",
      strlen("function-inline-threshold"), "500", 3);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, threshold_attr);
  }
#endif

  return result;
}

// Whether the definition def lists the trait after `is`, directly or through
// another definition.
static bool provides_trait(ast_t* def, ast_t* trait)
{
  ast_t* provides = ast_childidx(def, 3);

  for(ast_t* p = ast_child(provides); p != NULL; p = ast_sibling(p))
  {
    ast_t* provided = (ast_t*)ast_data(p);

    if((provided == trait) || provides_trait(provided, trait))
      return true;
  }

  return false;
}

// False if no object of the concrete nominal reach type `sub` can have the type
// `type`.
//
// A false here holds only while subtype.c's nominal_provides_trait,
// is_interface_sub_trait and is_nominal_sub_entity have the same rules. If a
// type can become a subtype in another way, mark_virtual_call can mark a call
// that allocates.
static bool can_have_type(ast_t* sub, ast_t* type, pass_opt_t* opt)
{
  pony_assert(ast_id(sub) == TK_NOMINAL);
  ast_t* def = (ast_t*)ast_data(sub);

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* type_def = (ast_t*)ast_data(type);

      switch(ast_id(type_def))
      {
        case TK_INTERFACE:
          return !reach_subtype_never_related(sub, type, opt);

        case TK_TRAIT:
          if(!provides_trait(def, type_def))
            return false;
          break;

        default:
          if(def != type_def)
            return false;
          break;
      }

      if((ast_id(ast_childidx(type, 2)) != TK_NONE) &&
        reach_subtype_never_related(sub, type, opt))
        return false;

      return true;
    }

    case TK_UNIONTYPE:
    {
      for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
      {
        if(can_have_type(sub, p, opt))
          return true;
      }

      return false;
    }

    case TK_ISECTTYPE:
    {
      // Check cheap non-interface nominal members before interfaces and
      // compound types so (I & T) rejects non-T concretes without structural
      // subtyping.
      for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
      {
        if((ast_id(p) == TK_NOMINAL) &&
          (ast_id((ast_t*)ast_data(p)) != TK_INTERFACE) &&
          !can_have_type(sub, p, opt))
          return false;
      }

      for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
      {
        if(((ast_id(p) != TK_NOMINAL) ||
          (ast_id((ast_t*)ast_data(p)) == TK_INTERFACE)) &&
          !can_have_type(sub, p, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool ok = (unfolded == NULL) || can_have_type(sub, unfolded, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return true;
  }
}

static bool has_function_attr(LLVMValueRef func, const char* name)
{
  return LLVMGetStringAttributeAtIndex(func, LLVMAttributeFunctionIndex, name,
    (unsigned)strlen(name)) != NULL;
}

// The function that a call to method m runs on an object of the type `sub`, if
// `noalloc` says whether it has PONY_ATTR_NOALLOC. NULL if not, if there's no
// such function, if it only traps, or if it has PONY_ATTR_NEEDS_FFI.
static LLVMValueRef virtual_target(reach_type_t* sub, reach_method_t* m,
  const char* method_name, bool noalloc)
{
  // An object doesn't have the type of a trait, and a struct has no vtable.
  if(sub->is_trait || (sub->underlying == TK_STRUCT))
    return NULL;

  reach_method_name_t* n = reach_method_name(sub, method_name);

  if(n == NULL)
    return NULL;

  size_t index = HASHMAP_UNKNOWN;
  reach_method_t* target = reach_mangled_get(&n->r_mangled, m, &index);

  if(target == NULL)
    return NULL;

  compile_method_t* c_target = (compile_method_t*)target->c_method;

  if(c_target->traps_only)
    return NULL;

  if((has_function_attr(c_target->func, PONY_ATTR_NOALLOC) != noalloc) ||
    has_function_attr(c_target->func, PONY_ATTR_NEEDS_FFI))
    return NULL;

  return c_target->func;
}

// The next function that a call to method m of a t can run, or NULL if there
// are no more. `noalloc` selects the functions as in virtual_target.
// NoAllocCheck has to look into the ones without PONY_ATTR_NOALLOC. `i` is the
// position in the program's concrete types.
static LLVMValueRef next_virtual_target(compile_t* c, reach_type_t* t,
  reach_method_t* m, const char* method_name, bool noalloc, size_t* i)
{
  reach_type_t* sub;

  while((sub = reach_type_cache_next(&c->reach->concretes, i)) != NULL)
  {
    LLVMValueRef func = virtual_target(sub, m, method_name, noalloc);

    if(func == NULL)
      continue;

    // t's subtypes can leave out a type of the receiver, because is_subtype can
    // return false for a type that is a subtype. But the call can only run a
    // function that a concrete type has in the vtable slot.
    size_t index = HASHMAP_UNKNOWN;

    if((reach_type_cache_get(&t->subtypes, sub, &index) != NULL) ||
      (ast_id(sub->ast) != TK_NOMINAL) ||
      can_have_type(sub->ast, t->ast, c->opt))
      return func;
  }

  return NULL;
}

// Adds a table of concrete virtual targets for a call to method m of a t to
// the current module, unless the module already has it. `noalloc` selects
// PONY_MD_NOALLOC_VIRTUAL_TARGETS (for ThinLTO summary imports of
// \noalloc\ targets) vs PONY_MD_VIRTUAL_TARGETS (for non-\noalloc\ targets that
// NoAllocCheck inspects).
static void add_virtual_targets(compile_t* c, reach_type_t* t,
  reach_method_t* m, const char* method_name, bool noalloc)
{
  const char* suffix = noalloc ? ".noalloc_virtual_targets" :
    ".virtual_targets";
  const char* md_kind = noalloc ? PONY_MD_NOALLOC_VIRTUAL_TARGETS :
    PONY_MD_VIRTUAL_TARGETS;
  const char* name = genname_program_fn(m->full_name, suffix, c->opt->strtab);

  if(LLVMGetNamedGlobal(c->module, name) != NULL)
    return;

  size_t count = 0;
  size_t i = HASHMAP_BEGIN;

  while(next_virtual_target(c, t, m, method_name, noalloc, &i) != NULL)
    count++;

  size_t size = count * sizeof(LLVMValueRef);
  LLVMValueRef* targets = (LLVMValueRef*)ponyint_pool_alloc_size(size);
  size_t names_size = (count + 1) * sizeof(LLVMMetadataRef);
  LLVMMetadataRef* names =
    (LLVMMetadataRef*)ponyint_pool_alloc_size(names_size);
  names[0] = LLVMMDStringInContext2(c->context, m->full_name,
    strlen(m->full_name));
  size_t n = 0;
  i = HASHMAP_BEGIN;

  for(LLVMValueRef func =
    next_virtual_target(c, t, m, method_name, noalloc, &i);
    func != NULL;
    func = next_virtual_target(c, t, m, method_name, noalloc, &i))
  {
    size_t length;
    const char* func_name = LLVMGetValueName2(func, &length);
    targets[n++] = codegen_resolve_function(c, func);
    names[n] = LLVMMDStringInContext2(c->context, func_name, length);
  }

  LLVMValueRef list = LLVMConstArray2(c->ptr, targets, count);
  ponyint_pool_free_size(size, targets);

  LLVMValueRef table = LLVMAddGlobal(c->module, LLVMTypeOf(list), name);
  LLVMSetInitializer(table, list);
  LLVMSetGlobalConstant(table, true);
  LLVMSetLinkage(table, LLVMPrivateLinkage);

  LLVMGlobalSetMetadata(table, LLVMGetMDKindIDInContext(c->context, md_kind,
    (unsigned)strlen(md_kind)),
    LLVMMDNodeInContext2(c->context, names, count + 1));
  ponyint_pool_free_size(names_size, names);
}

// Tells NoAllocCheck (src/libponylto/noalloc_check.cc) about `call`, which
// calls method m of a t through the vtable of its receiver. The check can't
// follow such a call by itself. If it has nothing to look into, it can skip the
// call. If it has, a table lists the functions. That is decided when linking,
// and not here, because the optimizer can remove an allocation.
static void mark_virtual_call(compile_t* c, reach_type_t* t,
  reach_method_t* m, const char* method_name, LLVMValueRef func,
  LLVMValueRef call)
{
  // Only release builds with at least one non-intrinsic \noalloc\ method can
  // reach a virtual call from a checked function. A direct call needs no mark,
  // and nothing is known about what a bare lambda runs.
  if(!c->opt->release || !c->has_noalloc || (LLVMIsAFunction(func) != NULL) ||
    (t->bare_method == m))
    return;

  compile_method_t* c_m = (compile_method_t*)m->c_method;

  if(c_m->virtual_call_kind == VIRTUAL_CALL_UNCHECKED)
  {
    size_t i = HASHMAP_BEGIN;
    size_t j = HASHMAP_BEGIN;

    c_m->virtual_call_kind =
      (next_virtual_target(c, t, m, method_name, false, &i) == NULL) ?
      VIRTUAL_CALL_NOALLOC : VIRTUAL_CALL_LISTED;
    c_m->can_run_noalloc =
      next_virtual_target(c, t, m, method_name, true, &j) != NULL;
  }

  bool thin_multi_module = !c->opt->fat_lto && (c->per_module_count > 0);

  if(c_m->can_run_noalloc)
  {
    LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
      PONY_ATTR_CAN_RUN_NOALLOC, sizeof(PONY_ATTR_CAN_RUN_NOALLOC) - 1, "", 0);
    LLVMAddCallSiteAttribute(call, LLVMAttributeFunctionIndex, attr);

    if(thin_multi_module)
      add_virtual_targets(c, t, m, method_name, true);
  }

  if(c_m->virtual_call_kind == VIRTUAL_CALL_NOALLOC)
  {
    codegen_mark_noalloc_call(c, call);

    if(thin_multi_module && c_m->can_run_noalloc)
    {
      LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
        PONY_ATTR_NOALLOC_VIRTUAL_CALL,
        sizeof(PONY_ATTR_NOALLOC_VIRTUAL_CALL) - 1, m->full_name,
        (unsigned)strlen(m->full_name));
      LLVMAddCallSiteAttribute(call, LLVMAttributeFunctionIndex, attr);
    }

    return;
  }

  add_virtual_targets(c, t, m, method_name, false);
  LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
    PONY_ATTR_VIRTUAL_CALL, sizeof(PONY_ATTR_VIRTUAL_CALL) - 1, m->full_name,
    (unsigned)strlen(m->full_name));
  LLVMAddCallSiteAttribute(call, LLVMAttributeFunctionIndex, attr);
}

// If the callee is partial, extract the error flag from r, branch to the
// error target (or propagate), and unwrap the result on the non-error path.
// final_object is the object a class constructor call allocated with a
// finaliser, or NULL. If the constructor raises an error, the object's
// finaliser must not run.
static LLVMValueRef handle_partial_call(compile_t* c, reach_method_t* m,
  LLVMTypeRef func_type, LLVMValueRef r, LLVMValueRef final_object)
{
  compile_method_t* c_m = (compile_method_t*)m->c_method;

  if(!c_m->is_partial)
    return r;

  // Callee returns {T, i1} or i1. Extract the error flag and branch.
  LLVMValueRef error_flag = unwrap_error(c, r);
  LLVMBasicBlockRef error_block = codegen_block(c, "call_error");
  LLVMBasicBlockRef continue_block = codegen_block(c, "call_continue");
  LLVMBuildCondBr(c->builder, error_flag, error_block, continue_block);

  LLVMPositionBuilderAtEnd(c->builder, error_block);

  if(final_object != NULL)
  {
    LLVMValueRef cancel[] = {codegen_ctx(c), final_object};
    gencall_runtime(c, "ponyint_gc_final_cancel", cancel, 2, "");
  }

  if(c->frame->error_target != NULL)
  {
    LLVMBuildBr(c->builder, c->frame->error_target);
  }
  else
  {
    // Propagate error return. This path is only valid when the
    // enclosing function is partial.
    pony_assert(c->frame->is_partial);

    LLVMTypeRef f_type = LLVMGlobalGetValueType(codegen_fun(c));
    LLVMTypeRef ret_type = LLVMGetReturnType(f_type);

    if(ret_type == c->i1)
    {
      genfun_build_ret(c, LLVMConstInt(c->i1, 1, false));
    }
    else
    {
      LLVMValueRef undef_val =
        LLVMGetUndef(LLVMStructGetTypeAtIndex(ret_type, 0));
      LLVMValueRef err_ret = wrap_result(c, undef_val,
        LLVMConstInt(c->i1, 1, false));
      genfun_build_ret(c, err_ret);
    }
  }

  LLVMPositionBuilderAtEnd(c->builder, continue_block);

  // Extract the real value from the non-error return.
  LLVMTypeRef callee_ret = LLVMGetReturnType(func_type);
  if(callee_ret != c->i1)
    r = unwrap_result(c, r);

  return r;
}

static LLVMValueRef dispatch_function(compile_t* c, reach_type_t* t,
  reach_method_t* m, LLVMValueRef l_value, const char* method_name)
{
  compile_method_t* c_m = (compile_method_t*)m->c_method;

  if(t->bare_method == m)
    return l_value;

  switch(t->underlying)
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    {
      pony_assert(t->bare_method == NULL);

      LLVMValueRef func = try_single_subtype_devirt(c, t, m, method_name);

      if(func != NULL)
        return func;

      // Fall back to the vtable lookup.
      {
        LLVMValueRef desc = gentagged_fetch_desc_or_heap(c, l_value, t,
          "dispatch");
        func = gendesc_vtable(c, desc, m->vtable_index);
      }

      return func;
    }

    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
    {
      // Static, get the actual function.
      return codegen_resolve_function(c, c_m->func);
    }

    default: {}
  }

  pony_assert(0);
  return NULL;
}

LLVMValueRef gencall_ordinary(compile_t* c, reach_type_t* t, reach_method_t* m,
  const char* method_name, LLVMValueRef* args, unsigned n)
{
  LLVMTypeRef func_type = ((compile_method_t*)m->c_method)->func_type;

  switch(t->underlying)
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    {
      LLVMValueRef r = gen_guarded_devirt_call(c, t, m, args[0], method_name,
        func_type, args, n, true);

      if(r != NULL)
        return r;

      break;
    }

    default: {}
  }

  LLVMMetadataRef location = LLVMGetCurrentDebugLocation2(c->builder);
  LLVMSetCurrentDebugLocation2(c->builder, NULL);
  LLVMValueRef func = dispatch_function(c, t, m, args[0], method_name);
  LLVMSetCurrentDebugLocation2(c->builder, location);

  if(LLVMIsAFunction(func) != NULL)
    return call_candidate(c, func_type, func, args, n, true);

  LLVMValueRef r = codegen_call(c, func_type, func, args, n, true);
  mark_virtual_call(c, t, m, method_name, func, r);
  return r;
}

static bool constructor_needs_receiver(reach_type_t* t)
{
  // No receiver if a new primitive.
  if(((compile_type_t*)t->c_type)->primitive != NULL)
    return false;

  // No receiver if a new Pointer or NullablePointer.
  if(is_pointer(t->ast) || is_nullable_pointer(t->ast))
    return false;

  return true;
}

static void set_descriptor(compile_t* c, reach_type_t* t, LLVMValueRef value)
{
  if(t->underlying == TK_STRUCT)
    return;

  compile_type_t* c_t = (compile_type_t*) t->c_type;

  LLVMValueRef desc_ptr = LLVMBuildStructGEP2(c->builder, c_t->structure,
    value, 0, "");
  LLVMValueRef store = LLVMBuildStore(c->builder,
    codegen_resolve_global(c, c_t->desc), desc_ptr);
  LLVMSetVolatile(store, true);
}

static LLVMValueRef gen_constructor_receiver(compile_t* c, reach_type_t* t,
  ast_t* call, const char* embed_field)
{
  if(embed_field != NULL)
  {
    LLVMValueRef receiver = gen_this_fieldptr(c, embed_field);
    set_descriptor(c, t, receiver);
    return receiver;
  } else {
    return gencall_alloc(c, t, call);
  }
}

LLVMValueRef gen_funptr(compile_t* c, ast_t* address)
{
  ast_t* ast = ast_child(address);
  pony_assert((ast_id(ast) == TK_FUNREF) || (ast_id(ast) == TK_BEREF));
  reach_method_ref_t ref = reach_method_ref(c->frame->reify, ast, c->opt);

  // Generate the receiver.
  LLVMValueRef value = gen_expr(c, ref.receiver);

  if((value == NULL) || (value == GEN_NOVALUE))
  {
    reach_method_ref_free(&ref);
    return value;
  }

  reach_type_t* t = reach_type(c->reach, ref.receiver_type, c->opt);
  pony_assert(t != NULL);

  reach_method_t* m = reach_method(t, ref.this_cap, ref.name, ref.typeargs,
    c->opt);
  bool returns_none;
  m = reach_funptr_method(c->reach, t, m, c->frame->reify, address,
    &returns_none, c->opt);
  LLVMValueRef funptr;
  uint32_t callback_index = returns_none ?
    m->void_callback_index : m->c_callback_index;

  // make_vtable does this for the methods of a trait's subtypes.
  if(!t->is_trait && (t->bare_method != m))
    gencall_extend_c_result(c, ((compile_method_t*)m->c_method)->func,
      m->result->ast);

  if(t->is_trait && (t->bare_method != m) &&
    (callback_index != UINT32_MAX))
  {
    LLVMValueRef desc = gentagged_fetch_desc_or_heap(c, value, t, "dispatch");
    funptr = gendesc_vtable(c, desc, callback_index);
  }
  else if(!t->is_trait && (t->bare_method != m))
  {
    compile_method_t* c_m = (compile_method_t*)m->c_method;
    funptr = codegen_c_callback(c, c_m->func, returns_none);
  }
  else
  {
    funptr = dispatch_function(c, t, m, value, ref.name);
  }

  reach_method_ref_free(&ref);

  return funptr;
}

void gen_send_message(compile_t* c, reach_method_t* m, LLVMValueRef args[],
  ast_t* args_ast)
{
  // Allocate the message, setting its size and ID.
  compile_method_t* c_m = (compile_method_t*)m->c_method;
  size_t msg_size = (size_t)LLVMABISizeOfType(c->target_data, c_m->msg_type);

  size_t params_buf_size = (m->param_count + 3) * sizeof(LLVMTypeRef);
  LLVMTypeRef* param_types =
    (LLVMTypeRef*)ponyint_pool_alloc_size(params_buf_size);
  LLVMGetStructElementTypes(c_m->msg_type, param_types);
  size_t args_buf_size = (m->param_count + 1) * sizeof(LLVMValueRef);
  LLVMValueRef* cast_args =
    (LLVMValueRef*)ponyint_pool_alloc_size(args_buf_size);
  size_t arg_types_buf_size = m->param_count * sizeof(ast_t*);
  ast_t** arg_types = (ast_t**)ponyint_pool_alloc_size(arg_types_buf_size);

  ast_t* arg_ast = ast_child(args_ast);

  deferred_reification_t* reify = c->frame->reify;

  for(size_t i = 0; i < m->param_count; i++)
  {
    // An omitted argument's value has the parameter's type.
    bool omitted = (arg_ast == NULL) || (ast_id(arg_ast) == TK_OMITTEDARG);
    ast_t* taken = omitted ? NULL :
      iftype_taken_branch_value(reify, arg_ast, NULL, c->opt);
    arg_types[i] = omitted ? ast_dup(m->params[i].ast) :
      deferred_reify(reify, ast_type(taken), c->opt);
    cast_args[i+1] = gen_assign_cast(c, param_types[i+3], args[i+1],
      arg_types[i]);

    if(arg_ast != NULL)
      arg_ast = ast_sibling(arg_ast);
  }

  LLVMValueRef msg_args[5];

  msg_args[0] = LLVMConstInt(c->i32, ponyint_pool_index(msg_size), false);
  msg_args[1] = LLVMConstInt(c->i32, m->vtable_index, false);
  LLVMValueRef msg = gencall_runtime(c, "pony_alloc_msg", msg_args, 2, "");
  LLVMValueRef md = LLVMMDNodeInContext(c->context, NULL, 0);
  LLVMSetMetadataStr(msg, PONY_MD_MSGSEND, md);

  for(unsigned int i = 0; i < m->param_count; i++)
  {
    LLVMValueRef arg_ptr = LLVMBuildStructGEP2(c->builder, c_m->msg_type, msg,
      i + 3, "");
    LLVMBuildStore(c->builder, cast_args[i+1], arg_ptr);
  }

  // Trace while populating the message contents.
  bool need_trace = gentrace_params_needed(c, m->params, m->param_count);
  LLVMValueRef ctx = codegen_ctx(c);

  if(need_trace)
  {
    // Pass the destination actor (args[0]) so the send-trace can recognise a
    // self-send and pin objects that round-trip through the actor's own queue
    // against the local GC sweep (avoids redundant owner acquire traffic).
    LLVMValueRef gc_args[2];
    gc_args[0] = ctx;
    gc_args[1] = args[0];
    LLVMValueRef gc = gencall_runtime(c, "pony_gc_send", gc_args, 2, "");
    LLVMSetMetadataStr(gc, PONY_MD_MSGSEND, md);

    for(size_t i = 0; i < m->param_count; i++)
    {
      gentrace_send(c, ctx, cast_args[i+1], m->params[i].ast);
    }

    gc = gencall_runtime(c, "pony_send_done", &ctx, 1, "");
    LLVMSetMetadataStr(gc, PONY_MD_MSGSEND, md);
  }

  // Send the message.
  msg_args[0] = ctx;
  msg_args[1] = args[0];
  msg_args[2] = msg;
  msg_args[3] = msg;
  msg_args[4] = LLVMConstInt(c->i1, 1, false);
  LLVMValueRef send;

  if(ast_id(m->fun->ast) == TK_NEW)
    send = gencall_runtime(c, "pony_sendv_single", msg_args, 5, "");
  else
    send = gencall_runtime(c, "pony_sendv", msg_args, 5, "");

  LLVMSetMetadataStr(send, PONY_MD_MSGSEND, md);

  ponyint_pool_free_size(params_buf_size, param_types);
  ponyint_pool_free_size(args_buf_size, cast_args);

  for(size_t i = 0; i < m->param_count; i++)
    ast_free_unattached(arg_types[i]);

  ponyint_pool_free_size(arg_types_buf_size, arg_types);
}

static bool contains_boxable(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return true;

    case TK_NOMINAL:
      return is_machine_word(type);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);
      while(child != NULL)
      {
        if(contains_boxable(child))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);

      bool ok = contains_boxable(unfolded);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      pony_assert(0);
      return false;
  }
}

// Whether an actor of type `sub` handles a message that a send traces and packs
// as m's parameters. `m_sub` is the actor's own method for the call. If this is
// false, the send has to call the sender in the actor's vtable.
static bool actor_handles_message(compile_t* c, reach_method_t* m,
  reach_type_t* sub, reach_method_t* m_sub, const char* method_name)
{
  if(has_boxed_param_mismatch(m, m_sub))
    return false;

  // If the actor's own behaviour has the same mangled name, its dispatch case
  // receives the message. Otherwise a forwarding method's does. genfun_forward
  // adds that case only if the parameters have the same representations as the
  // actor's own. A message with no case is undefined behaviour.
  reach_method_t* receiver = reach_method_for_slot(sub, method_name, m);
  pony_assert(receiver != NULL);

  if((receiver != m_sub) &&
    !reach_params_same_representation(receiver, m_sub))
    return false;

  // The dispatch case traces the message as its method's parameter types.
  // Those can differ from m's. The actor can declare wider types, which can
  // trace an object with another mode. One forwarding method can stand for
  // several traits, so its types can be another class.
  return gentrace_params_agree(c, m, receiver);
}

bool gencall_linked_actors_handle_message(compile_t* c, reach_type_t* t,
  reach_method_t* m, const char* method_name)
{
  for(reach_type_t* s = t->next_same; s != t; s = s->next_same)
  {
    reach_method_t* m_s = reach_method(s, m->cap, method_name, m->typeargs,
      c->opt);
    pony_assert(m_s != NULL);

    if(!actor_handles_message(c, m, s, m_s, method_name))
      return false;
  }

  return true;
}

static bool can_inline_message_send(reach_type_t* t, reach_method_t* m,
  const char* method_name, compile_t* c)
{
  switch(t->underlying)
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
      break;

    default:
      pony_assert(0);
      return false;
  }

  size_t i = HASHMAP_BEGIN;
  reach_type_t* sub;
  while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
  {
    reach_method_t* m_sub = reach_method(sub, m->cap, method_name, m->typeargs, c->opt);

    if(m_sub == NULL)
      continue;

    switch(sub->underlying)
    {
      case TK_CLASS:
      case TK_PRIMITIVE:
        return false;

      case TK_ACTOR:
        if(ast_id(m_sub->fun->ast) == TK_FUN)
          return false;
        break;

      default: {}
    }

    if(!actor_handles_message(c, m, sub, m_sub, method_name))
      return false;
  }

  return true;
}

LLVMValueRef gencall_arg(compile_t* c, ast_t* call, ast_t* arg)
{
  // A default argument is written where the method is declared, which can
  // be in a different file from the call.
  bool other_source = ast_source(arg) != ast_source(call);
  if(other_source)
    codegen_pushscope_in_source(c, arg);

  LLVMValueRef value = gen_expr(c, arg);

  if(other_source)
    codegen_popscope(c);

  return value;
}

static call_eval_t gen_call_receiver(compile_t* c, ast_t* postfix,
  ast_t* receiver, bool is_constructor, LLVMValueRef* out)
{
  if(is_constructor)
    return gen_unused_receiver(c, receiver);

  pony_assert((ast_id(postfix) == TK_BEREF) ||
    (ast_id(postfix) == TK_FUNREF) ||
    (ast_id(postfix) == TK_BECHAIN) ||
    (ast_id(postfix) == TK_FUNCHAIN));

  LLVMValueRef value = gen_expr(c, receiver);

  if(value == NULL)
    return CALL_EVAL_ERR;

  if(value == GEN_NOVALUE)
    return CALL_EVAL_NOVALUE;

  *out = value;
  return CALL_EVAL_OK;
}

static call_eval_t gen_call_provided_args(compile_t* c, ast_t* ast,
  ast_t** arg_nodes, size_t param_count, LLVMValueRef* args)
{
  // Omitted `= __loc` defaults lower to a fieldless constant primitive
  // singleton without COPIED_DEFAULT_ANNOTATION, so evaluating them here
  // has no observable side effects or allocations.
  for(size_t idx = 0; idx < param_count; idx++)
  {
    if(arg_is_omitted(arg_nodes[idx], c->opt->strtab))
      continue;

    LLVMValueRef value = gencall_arg(c, ast, arg_nodes[idx]);

    if(value == NULL)
      return CALL_EVAL_ERR;

    if(value == GEN_NOVALUE)
      return CALL_EVAL_NOVALUE;

    args[idx + 1] = value;
  }

  return CALL_EVAL_OK;
}

static LLVMAttributeRef extension_attribute(compile_t* c, const char* name)
{
  unsigned kind = LLVMGetEnumAttributeKindForName(name, strlen(name));
  return LLVMCreateEnumAttribute(c->context, kind, 0);
}

// Returns the LLVM attribute for the way that C extends an int or an unsigned
// int in its register, or NULL if it doesn't.
static LLVMAttributeRef c_int_extension(compile_t* c)
{
  // The RISC-V psABI extends according to signedness up to 32 bits,
  // then sign-extends from 32 bits to XLEN.
  if((c->intptr == c->i64) && target_is_riscv(c->opt->triple))
    return extension_attribute(c, "signext");

  return NULL;
}

// Whether C converts a value of this type to an int after `...`.
static bool is_smaller_than_int(ast_t* type)
{
  return is_bool(type) || is_literal(type, "U8") || is_literal(type, "I8") ||
    is_literal(type, "U16") || is_literal(type, "I16");
}

// Returns the LLVM attribute for the way that C extends a value of the Pony
// type `type` in its register, or NULL if it doesn't. ir_type is the LLVM type
// of the value.
static LLVMAttributeRef c_extension(compile_t* c, ast_t* type,
  LLVMTypeRef ir_type)
{
  if(((ir_type == c->i1) && is_bool(type)) ||
    ((ir_type == c->i8) && is_literal(type, "U8")) ||
    ((ir_type == c->i16) && is_literal(type, "U16")))
    return extension_attribute(c, "zeroext");

  if(((ir_type == c->i8) && is_literal(type, "I8")) ||
    ((ir_type == c->i16) && is_literal(type, "I16")))
    return extension_attribute(c, "signext");

  if((ir_type == c->i32) &&
    (is_literal(type, "I32") || is_literal(type, "U32")))
    return c_int_extension(c);

  return NULL;
}

// Extends argument `index` of a call to code that a C compiler can have
// compiled. type is the Pony type of the parameter, or of the argument if it
// comes after `...`. Some C ABIs don't require the extension, but all of them
// allow it.
static void extend_c_arg(compile_t* c, LLVMValueRef call, unsigned index,
  ast_t* type)
{
  LLVMTypeRef ir_type = LLVMTypeOf(LLVMGetOperand(call, index));

  // promote_c_arg made this argument an int, which has its own extension.
  bool promoted = (ir_type == c->i32) && is_smaller_than_int(type);
  LLVMAttributeRef attr = promoted ? c_int_extension(c) :
    c_extension(c, type, ir_type);

  if(attr != NULL)
    LLVMAddCallSiteAttribute(call, index + 1, attr);
}

// Extends the arguments of a call to the bare method m.
static void extend_bare_args(compile_t* c, LLVMValueRef call, reach_method_t* m)
{
  for(size_t i = 0; i < m->param_count; i++)
    extend_c_arg(c, call, (unsigned)i, m->params[i].type->ast);
}

// Converts an argument after `...` as C does. A Bool or an integer that's
// smaller than an int becomes an int, and an F32 becomes a double. LLVM doesn't
// do this on every platform. type is the Pony type of the argument.
static LLVMValueRef promote_c_arg(compile_t* c, LLVMValueRef value, ast_t* type)
{
  LLVMTypeRef ir_type = LLVMTypeOf(value);

  if(ir_type == c->f32)
    return LLVMBuildFPExt(c->builder, value, c->f64, "");

  if((ir_type != c->i1) && (ir_type != c->i8) && (ir_type != c->i16))
    return value;

  pony_assert(is_smaller_than_int(type));

  if(is_signed(type))
    return LLVMBuildSExt(c->builder, value, c->i32, "");

  return LLVMBuildZExt(c->builder, value, c->i32, "");
}

void gencall_extend_c_result(compile_t* c, LLVMValueRef func, ast_t* type)
{
  LLVMAttributeRef attr = c_extension(c, type,
    LLVMGetReturnType(LLVMGlobalGetValueType(func)));

  if(attr != NULL)
    LLVMAddAttributeAtIndex(func, LLVMAttributeReturnIndex, attr);
}

// See gen_call_narrow for `narrow`.
static LLVMValueRef gen_call_maybe_narrow(compile_t* c, ast_t* ast,
  ast_t** narrow)
{
  // Special case calls.
  LLVMValueRef special;

  if(special_case_call(c, ast, &special, narrow))
    return special;

  AST_GET_CHILDREN(ast, postfix, positional, named, question);

  deferred_reification_t* reify = c->frame->reify;
  reach_method_ref_t ref = reach_method_ref(reify, postfix, c->opt);
  ast_t* receiver = ref.receiver;
  const char* method_name = ref.name;

  reach_type_t* t = reach_type(c->reach, ref.receiver_type, c->opt);
  pony_assert(t != NULL);

  reach_method_t* m = reach_method(t, ref.this_cap, method_name, ref.typeargs,
    c->opt);
  pony_assert(m != NULL);
  m = reach_bare_call_method(c->reach, t, m, reify, ast, c->opt);
  m = reach_call_method(c->reach, t, m, positional, c->opt);

  reach_method_ref_free(&ref);

  bool is_constructor =
    (ast_id(postfix) == TK_NEWREF) || (ast_id(postfix) == TK_NEWBEREF);
  if(is_constructor && t->underlying == TK_STRUCT &&
    ast_name(ast_child(t->ast)) == c->str_builtin)
  {
    const char* name = ast_name(ast_childidx(t->ast, 1));
    if((name == c->str_Pointer && method_name == c->str_create) ||
      (name == c->str_NullablePointer && strcmp(method_name, "none") == 0))
    {
      call_eval_t recv_status = gen_unused_receiver(c, receiver);

      if(recv_status != CALL_EVAL_OK)
        return call_eval_abort_value(recv_status);

      return LLVMConstNull(c->ptr);
    }
  }

  // VCR: skip None-returning calls when the mutant is active. Placed before
  // arg/receiver generation so the skip path bypasses evaluating them.
  bool is_chain =
    (ast_id(postfix) == TK_BECHAIN) || (ast_id(postfix) == TK_FUNCHAIN);
  bool vcr_active = false;
  LLVMBasicBlockRef vcr_skip = NULL;
  LLVMBasicBlockRef vcr_merge = NULL;

  if(c->opt->mutate && !is_constructor && !is_chain
    && !m->conflict && is_none(m->result->ast)
    && !mutate_subtree_has_definition(receiver, c->opt->strtab)
    && !mutate_subtree_has_definition(positional, c->opt->strtab)
    && mutate_call_can_complete(c, ast))
  {
    vcr_active = mutate_vcr_begin(c, ast, &vcr_skip, &vcr_merge);
  }

  // The call can have fewer arguments than `m` has parameters, or more if `m`
  // omits some.
  size_t given_count = ast_childcount(positional);
  pony_assert(m->conflict || m->omits || (given_count <= m->param_count));
  size_t param_count = (given_count > m->param_count) ? given_count :
    m->param_count;

  size_t count = param_count + 1;
  size_t buf_size = count * sizeof(void*);
  size_t arg_nodes_size = param_count * sizeof(ast_t*);

  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(buf_size);
  memset(args, 0, buf_size);

  ast_t** arg_nodes = NULL;
  if(param_count > 0)
  {
    arg_nodes = (ast_t**)ponyint_pool_alloc_size(arg_nodes_size);
    memset(arg_nodes, 0, arg_nodes_size);
    size_t idx = 0;

    for(ast_t* arg = ast_child(positional); arg != NULL;
      arg = ast_sibling(arg), idx++)
      arg_nodes[idx] = arg;
  }

  bool is_infix = ast_has_annotation(ast, INFIX_BINOP_ANNOTATION,
    c->opt->strtab);
  bool is_new_call = false;
  LLVMValueRef final_object = NULL;
  const char* embed_field = (const char*)ast_data(ast);

  // On Windows this file compiles as C++, where a goto can't jump past a
  // declaration that has an initializer.
  LLVMTypeRef func_type;
  bool is_message;
  bool bare;
  LLVMValueRef r;
  call_eval_t status;
  LLVMValueRef chained = NULL;

  // Call evaluation order must match verify/shortcircuit.c (sc_walk_call),
  // verify/exits.c (exits_call) and special_case_operator above:
  // - Infix binary operators: receiver first, then provided right-operand
  //   arguments left-to-right, then omitted callee defaults in parameter order.
  // - All other calls: provided arguments in written order, then receiver,
  //   then omitted callee defaults in parameter order.
  // If these disagree, codegen can read a variable before it is assigned or
  // after it is consumed.
  if(is_infix)
  {
    pony_assert(ast_id(named) == TK_NONE);

    status = gen_call_receiver(c, postfix, receiver, is_constructor, &args[0]);
    if(status != CALL_EVAL_OK)
      goto abort_call;

    status = gen_call_provided_args(c, ast, arg_nodes, given_count, args);
    if(status != CALL_EVAL_OK)
      goto abort_call;
  }
  else
  {
    if(ast_id(named) == TK_ARGORDER)
    {
      for(ast_t* ord = ast_child(named); ord != NULL; ord = ast_sibling(ord))
      {
        size_t idx = (size_t)ast_int(ord)->low;
        pony_assert(idx < param_count);
        pony_assert(args[idx + 1] == NULL);
        pony_assert(!arg_is_omitted(arg_nodes[idx], c->opt->strtab));

        LLVMValueRef value = gencall_arg(c, ast, arg_nodes[idx]);

        if(value == NULL)
        {
          status = CALL_EVAL_ERR;
          goto abort_call;
        }

        if(value == GEN_NOVALUE)
        {
          status = CALL_EVAL_NOVALUE;
          goto abort_call;
        }

        args[idx + 1] = value;
      }
    }
    else
    {
      pony_assert(ast_id(named) == TK_NONE);

      status = gen_call_provided_args(c, ast, arg_nodes, given_count, args);
      if(status != CALL_EVAL_OK)
        goto abort_call;
    }

    status = gen_call_receiver(c, postfix, receiver, is_constructor, &args[0]);
    if(status != CALL_EVAL_OK)
      goto abort_call;
  }

  // No object can have the method, so evaluating the receiver can't give a
  // value.
  if(m->conflict)
  {
    codegen_trap(c);
    LLVMPositionBuilderAtEnd(c->builder, codegen_block(c, "unreachable"));

    if(is_chain)
    {
      r = args[0];
    } else {
      ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
      reach_type_t* r_t = reach_type(c->reach, type, c->opt);
      ast_free_unattached(type);
      r = LLVMConstNull((r_t != NULL) ?
        ((compile_type_t*)r_t->c_type)->use_type : c->ptr);
    }

    if(arg_nodes != NULL)
      ponyint_pool_free_size(arg_nodes_size, arg_nodes);

    ponyint_pool_free_size(buf_size, args);
    return r;
  }

  // Evaluate omitted callee default arguments in parameter order.
  for(size_t idx = 0; idx < param_count; idx++)
  {
    if(args[idx + 1] != NULL)
      continue;

    if((arg_nodes[idx] == NULL) || (ast_id(arg_nodes[idx]) == TK_OMITTEDARG))
    {
      // If `m` omits the argument too, this call doesn't evaluate it. See
      // `omits` in reach.h.
      if(!m->omits)
      {
        codegen_debugloc(c, ast);
        args[idx + 1] = gencall_default_arg(c, t, m, idx);
        codegen_debugloc(c, NULL);
      }

      continue;
    }

    LLVMValueRef value = gencall_arg(c, ast, arg_nodes[idx]);

    if(value == NULL)
    {
      status = CALL_EVAL_ERR;
      goto abort_call;
    }

    if(value == GEN_NOVALUE)
    {
      status = CALL_EVAL_NOVALUE;
      goto abort_call;
    }

    args[idx + 1] = value;
  }

  if(m->omits)
  {
    for(size_t i = 0; i < m->param_count; i++)
      args[i + 1] = args[m->present[i] + 1];
  }

  if(arg_nodes != NULL)
  {
    ponyint_pool_free_size(arg_nodes_size, arg_nodes);
    arg_nodes = NULL;
  }

  // Allocate constructor receivers after all arguments (including omitted
  // defaults) so no code runs between allocation and the constructor call:
  // HeapToStack::canStackAlloc in src/libponylto/heap_to_stack.cc relies on
  // this order, and a GC poll in an argument could otherwise trace an
  // unconstructed object.
  if(is_constructor)
  {
    if(constructor_needs_receiver(t))
    {
      args[0] = gen_constructor_receiver(c, t, ast, embed_field);
      is_new_call = true;

      if((t->underlying == TK_CLASS) &&
        (((compile_type_t*)t->c_type)->final_fn != NULL) &&
        (embed_field == NULL))
        final_object = args[0];
    }
    else
    {
      args[0] = LLVMConstNull(((compile_type_t*)t->c_type)->use_type);
    }
  }

  if(is_chain)
    chained = gengc_chain_result(c, args[0]);

  func_type = ((compile_method_t*)m->c_method)->func_type;

  is_message = false;

  // A TK_BEREF or a TK_BECHAIN was checked against a behavior, but m can be a
  // function that provides the behavior. That happens in a generic body, in a
  // default body from an interface or a trait, or when another member of a
  // union or an intersection has the behavior. A function has no message.
  // A call that omits arguments has the sender in the vtable or a collecting
  // dispatch fill them in.
  if(!m->omits && ((ast_id(postfix) == TK_NEWBEREF) ||
    (((ast_id(postfix) == TK_BEREF) || (ast_id(postfix) == TK_BECHAIN)) &&
      (ast_id(m->fun->ast) == TK_BE))))
  {
    switch(t->underlying)
    {
      case TK_ACTOR:
        // A new actor is a t. Otherwise it can be of another reach type that is
        // the same type. If one of those doesn't handle the message, the call
        // below goes to t's sender, which checks the actor's descriptor.
        is_message = (ast_id(postfix) == TK_NEWBEREF) ||
          gencall_linked_actors_handle_message(c, t, m, method_name);
        break;

      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
      case TK_INTERFACE:
      case TK_TRAIT:
        if(m->cap == TK_TAG)
          is_message = can_inline_message_send(t, m, method_name, c);
        break;

      default: {}
    }
  }

  bare = m->cap == TK_AT;
  r = NULL;

  if(is_message)
  {
    // If we're sending a message, trace and send here instead of calling the
    // sender. The trace uses the parameter types, as the receiver's does.
    codegen_debugloc(c, ast);
    gen_send_message(c, m, args, positional);
    codegen_debugloc(c, NULL);
    switch(ast_id(postfix))
    {
      case TK_NEWREF:
      case TK_NEWBEREF:
        r = args[0];
        break;

      default:
        r = codegen_resolve_global(c, c->none_instance);
        break;
    }
  } else {
    LLVMTypeRef* params = (LLVMTypeRef*)ponyint_pool_alloc_size(buf_size);
    LLVMGetParamTypes(func_type, params + (bare ? 1 : 0));

    // We also need to cast the rest of the arguments, using the same casting
    // semantics as assignment.
    ast_t* arg = ast_child(positional);
    int i = 1;

    while(arg != NULL)
    {
      if(ast_id(arg) == TK_OMITTEDARG)
      {
        // Its value has the parameter's type, or this call doesn't evaluate it.
        arg = ast_sibling(arg);
        i += m->omits ? 0 : 1;
        continue;
      }

      ast_t* taken = iftype_taken_branch_value(reify, arg, NULL, c->opt);
      ast_t* arg_type = deferred_reify(reify, ast_type(taken), c->opt);
      args[i] = gen_assign_cast(c, params[i], args[i], arg_type);
      ast_free_unattached(arg_type);
      arg = ast_sibling(arg);
      i++;
    }

    // The default arguments after the call's own arguments.
    if(!m->omits)
      i = (int)m->param_count + 1;

    uintptr_t arg_offset = 0;
    if(bare)
    {
      arg_offset = 1;
      i--;
    }

    codegen_debugloc(c, ast);

    if(bare)
    {
      LLVMValueRef func = dispatch_function(c, t, m, args[0], method_name);

      if(t->bare_method == m && (LLVMIsAFunction(func) == NULL ||
        !LLVMHasMetadataStr(func, PONY_MD_ABI)))
        gencall_runtime(c, "ponyint_gc_native_alias", NULL, 0, "");

      r = codegen_call(c, func_type, func, args + arg_offset, i, false);
      mark_virtual_call(c, t, m, method_name, func, r);
      extend_bare_args(c, r, m);
    } else {
      r = call_method(c, ast, t, m, method_name, args, (unsigned)i);

      if(is_new_call)
      {
        LLVMValueRef md = LLVMMDNodeInContext(c->context, NULL, 0);
        LLVMSetMetadataStr(r, PONY_MD_NEWCALL, md);
      }
    }

    r = handle_partial_call(c, m, func_type, r, final_object);
    codegen_debugloc(c, NULL);
    ponyint_pool_free_size(buf_size, params);
  }

  // Bare methods with None return type return void, special case a None return
  // value.
  if(reach_method_is_bare_void(m))
    r = codegen_resolve_global(c, c->none_instance);

  // The value of a class or struct constructor call is the receiver. A class
  // constructor returns void. A struct constructor returns the receiver, but
  // its result hides from RemoveNativeStoreChecksOfNewObjects that a later
  // store goes to the new object.
  if(is_new_call &&
    ((t->underlying == TK_CLASS) || (t->underlying == TK_STRUCT)))
  {
    r = args[0];
    if(final_object != NULL)
    {
      LLVMValueRef ready[] = {codegen_ctx(c), final_object};
      gencall_runtime(c, "ponyint_gc_final_ready", ready, 2, "");
    }
  }

  // Chained methods forward their receiver.
  if(is_chain)
    r = chained;

  // The call was type-checked with the result type its receiver's type
  // declares. The method reached can have a narrower one (an override, a type
  // argument that narrows the declared result, or the combined results of the
  // members of a union or an intersection), so finish_call_result converts the
  // value to the call's own type unless the caller asked for the narrow value
  // (gen_call_narrow). reachable_call (reach/reach.c) reaches that type;
  // without it, rt in finish_call_result is NULL and the value isn't converted.
  if((r != NULL) && !is_constructor && !is_chain &&
    (ast_id(postfix) != TK_BEREF) && !reach_method_is_bare_void(m))
  {
    if(m->combined_result != NULL)
      r = finish_call_result(c, ast, r, m->result, m->combined_result, NULL,
        narrow);
    else
      r = finish_call_result(c, ast, r, m->result,
        ast_childidx(m->fun->ast, 4), m->fun, narrow);
  }

  if(vcr_active && (r != NULL))
    r = mutate_vcr_end(c, r, vcr_skip, vcr_merge);

  ponyint_pool_free_size(buf_size, args);
  return r;

abort_call:
  if(arg_nodes != NULL)
    ponyint_pool_free_size(arg_nodes_size, arg_nodes);
  ponyint_pool_free_size(buf_size, args);
  if(vcr_active && (status == CALL_EVAL_NOVALUE))
    return mutate_vcr_end(c, GEN_NOVALUE, vcr_skip, vcr_merge);
  return call_eval_abort_value(status);
}

LLVMValueRef gen_call(compile_t* c, ast_t* ast)
{
  return gen_call_maybe_narrow(c, ast, NULL);
}

LLVMValueRef gen_call_narrow(compile_t* c, ast_t* ast, ast_t** narrow)
{
  *narrow = NULL;
  return gen_call_maybe_narrow(c, ast, narrow);
}

LLVMValueRef gen_pattern_eq(compile_t* c, ast_t* pattern, LLVMValueRef r_value,
  ast_t* r_type, bool emit_ror)
{
  // This is used for structural equality in pattern matching.
  ast_t* pattern_type = deferred_reify(c->frame->reify, ast_type(pattern),
    c->opt);

  if(ast_id(pattern_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(pattern_type);

    if(unfolded != NULL)
    {
      ast_free_unattached(pattern_type);
      pattern_type = unfolded;
    }
  }

  if(ast_id(pattern_type) == TK_NOMINAL)
  {
    AST_GET_CHILDREN(pattern_type, module, id);

    // Special case equality on primitive types.
    if(ast_name(module) == c->str_builtin)
    {
      const char* name = ast_name(id);

      if((name == c->str_Bool) ||
        (name == c->str_I8) ||
        (name == c->str_I16) ||
        (name == c->str_I32) ||
        (name == c->str_I64) ||
        (name == c->str_I128) ||
        (name == c->str_ILong) ||
        (name == c->str_ISize) ||
        (name == c->str_U8) ||
        (name == c->str_U16) ||
        (name == c->str_U32) ||
        (name == c->str_U64) ||
        (name == c->str_U128) ||
        (name == c->str_ULong) ||
        (name == c->str_USize) ||
        (name == c->str_F32) ||
        (name == c->str_F64)
        )
      {
        ast_free_unattached(pattern_type);
        ast_t* saved_mutate_ast = c->frame->mutate_ast;
        if(emit_ror)
          c->frame->mutate_ast = pattern;
        LLVMValueRef result = gen_eq_rvalue(c, pattern, r_value, true);
        if(emit_ror)
          c->frame->mutate_ast = saved_mutate_ast;
        return result;
      }
    }
  }

  // Generate the receiver.
  LLVMValueRef l_value = gen_expr(c, pattern);

  if((l_value == NULL) || (l_value == GEN_NOVALUE))
  {
    ast_free_unattached(pattern_type);
    return l_value;
  }

  reach_type_t* t = reach_type(c->reach, pattern_type, c->opt);
  pony_assert(t != NULL);

  // Static or virtual dispatch.
  token_id cap = reach_pattern_eq_cap(c->frame->reify, pattern, c->opt);
  reach_method_t* m = reach_pattern_eq_method(c->reach, t, cap,
    c->frame->reify, pattern, c->opt);

  if(m->conflict)
  {
    ast_free_unattached(pattern_type);
    codegen_trap(c);
    LLVMPositionBuilderAtEnd(c->builder, codegen_block(c, "unreachable"));
    return LLVMConstNull(c->i1);
  }

  ast_free_unattached(pattern_type);

  size_t args_size = (m->param_count + 1) * sizeof(LLVMValueRef);
  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(args_size);
  args[0] = l_value;
  args[1] = gen_assign_cast(c,
    ((compile_type_t*)m->params[0].type->c_type)->use_type, r_value, r_type);

  // A bare eq takes only the operand and has the C calling convention.
  bool bare = m->cap == TK_AT;

  codegen_debugloc(c, pattern);

  // Like a call, this evaluates the default arguments of a method that has more
  // parameters than the pattern has arguments.
  for(size_t i = 1; i < m->param_count; i++)
    args[i + 1] = gencall_default_arg(c, t, m, i);

  unsigned int count = (unsigned int)m->param_count;
  LLVMValueRef result;

  if(bare)
  {
    LLVMValueRef func = dispatch_function(c, t, m, l_value, c->str_eq);
    result = codegen_call(c, ((compile_method_t*)m->c_method)->func_type, func,
      &args[1], count, false);
    mark_virtual_call(c, t, m, c->str_eq, func, result);
    extend_bare_args(c, result, m);
  } else {
    result = call_method(c, NULL, t, m, c->str_eq, args, count + 1);
  }

  ponyint_pool_free_size(args_size, args);
  codegen_debugloc(c, NULL);

  // `eq` can't raise an error, so the result needs no check.
  return result;
}

static LLVMTypeRef ffi_return_type(compile_t* c, reach_type_t* t,
  bool intrinsic)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  if(t->underlying == TK_TUPLETYPE)
  {
    (void)intrinsic;
    pony_assert(intrinsic);

    // Can't use the named type. Build an unnamed type with the same elements.
    unsigned int count = LLVMCountStructElementTypes(c_t->use_type);
    size_t buf_size = count * sizeof(LLVMTypeRef);
    LLVMTypeRef* e_types = (LLVMTypeRef*)ponyint_pool_alloc_size(buf_size);
    LLVMGetStructElementTypes(c_t->use_type, e_types);

    ast_t* child = ast_child(t->ast);
    size_t i = 0;

    while(child != NULL)
    {
      // A Bool in an intrinsic tuple return type is an i1.
      if(is_bool(child))
        e_types[i] = c->i1;

      child = ast_sibling(child);
      i++;
    }

    LLVMTypeRef r_type = LLVMStructTypeInContext(c->context, e_types, count,
      false);
    ponyint_pool_free_size(buf_size, e_types);
    return r_type;
  } else if(is_none(t->ast_cap)) {
    return c->void_type;
  } else {
    return c_t->use_type;
  }
}

static void add_riscv_ffi_extension(compile_t* c, LLVMValueRef func,
  LLVMAttributeIndex index, ast_t* type, LLVMTypeRef ir_type)
{
  LLVMAttributeRef attr = c_extension(c, type, ir_type);

  if(attr != NULL)
    LLVMAddAttributeAtIndex(func, index, attr);
}

static LLVMAttributeRef ffi_extension_at(LLVMValueRef func,
  LLVMAttributeIndex index)
{
  unsigned zeroext = LLVMGetEnumAttributeKindForName("zeroext", 7);
  LLVMAttributeRef attr = LLVMGetEnumAttributeAtIndex(func, index, zeroext);

  if(attr != NULL)
    return attr;

  unsigned signext = LLVMGetEnumAttributeKindForName("signext", 7);
  return LLVMGetEnumAttributeAtIndex(func, index, signext);
}

static bool ffi_extensions_match(LLVMValueRef func, LLVMValueRef other_func,
  unsigned param_count)
{
  for(LLVMAttributeIndex index = 0; index <= param_count; index++)
  {
    if(ffi_extension_at(func, index) != ffi_extension_at(other_func, index))
      return false;
  }

  return true;
}

static LLVMValueRef build_ffi_call(compile_t* c, LLVMTypeRef type,
  LLVMValueRef func, LLVMValueRef* args, unsigned count, bool riscv_c_abi)
{
  LLVMValueRef call = LLVMBuildCall2(c->builder, type, func, args, count, "");

  if(riscv_c_abi)
  {
    // LLVM uses the call-site attributes to lower RISC-V arguments and results.
    unsigned param_count = LLVMCountParamTypes(type);
    for(LLVMAttributeIndex index = 0; index <= param_count; index++)
    {
      LLVMAttributeRef attr = ffi_extension_at(func, index);
      if(attr != NULL)
        LLVMAddCallSiteAttribute(call, index, attr);
    }
  }

  return call;
}

static LLVMValueRef declare_ffi(compile_t* c, const char* f_name,
  reach_type_t* t, ast_t* decl, bool intrinsic, bool riscv_c_abi)
{
  AST_GET_CHILDREN(decl, decl_id, decl_ret, args, decl_named, decl_err);

  bool is_varargs = false;
  ast_t* last_arg = ast_childlast(args);
  int param_count = (int)ast_childcount(args);

  if((last_arg != NULL) && (ast_id(last_arg) == TK_ELLIPSIS))
  {
    is_varargs = true;
    param_count--;
  }

  size_t buf_size = 0;
  LLVMTypeRef* f_params = NULL;
  // Don't allocate argument list if all arguments are optional
  if(param_count != 0)
  {
    buf_size = param_count * sizeof(LLVMTypeRef);
    f_params = (LLVMTypeRef*)ponyint_pool_alloc_size(buf_size);
    param_count = 0;

    ast_t* arg = ast_child(args);

    deferred_reification_t* reify = c->frame->reify;

    while((arg != NULL) && (ast_id(arg) != TK_ELLIPSIS))
    {
      ast_t* p_type = ast_type(arg);

      if(p_type == NULL)
        p_type = ast_childidx(arg, 1);

      p_type = deferred_reify(reify, p_type, c->opt);
      reach_type_t* pt = reach_type(c->reach, p_type, c->opt);
      pony_assert(pt != NULL);
      f_params[param_count++] = ((compile_type_t*)pt->c_type)->use_type;
      ast_free_unattached(p_type);
      arg = ast_sibling(arg);
    }
  }

  LLVMTypeRef r_type = ffi_return_type(c, t, intrinsic);
  LLVMTypeRef f_type = LLVMFunctionType(r_type, f_params, param_count, is_varargs);
  LLVMValueRef func = LLVMAddFunction(c->module, f_name, f_type);

  if(riscv_c_abi)
  {
    // A same-width Pony result override does not change the C ABI.
    add_riscv_ffi_extension(c, func, LLVMAttributeReturnIndex,
      ast_child(decl_ret), r_type);

    ast_t* arg = ast_child(args);
    for(int i = 0; i < param_count; i++)
    {
      ast_t* p_type = ast_type(arg);
      if(p_type == NULL)
        p_type = ast_childidx(arg, 1);

      add_riscv_ffi_extension(c, func, i + 1, p_type, f_params[i]);
      arg = ast_sibling(arg);
    }
  }

  if(f_params != NULL)
    ponyint_pool_free_size(buf_size, f_params);

  return func;
}

static void report_ffi_type_err(compile_t* c, ffi_decl_t* decl, ast_t* ast,
  const char* name)
{
  ast_error(c->opt->check.errors, ast,
    "conflicting calls for FFI function: %s have incompatible types",
    name);

  if(decl != NULL)
  {
    ast_error_continue(c->opt->check.errors, decl->decl, "first declaration is "
      "here");
    ast_error_continue(c->opt->check.errors, decl->call, "first call is here");
  }
}

static LLVMValueRef cast_ffi_arg(compile_t* c, ffi_decl_t* decl, ast_t* ast,
  LLVMValueRef arg, LLVMTypeRef param, const char* name)
{
  if(arg == NULL)
    return NULL;

  LLVMTypeRef arg_type = LLVMTypeOf(arg);

  if(param == arg_type)
    return arg;

  if(LLVMABISizeOfType(c->target_data, param) ==
    LLVMABISizeOfType(c->target_data, arg_type))
  {
    LLVMTypeKind param_kind = LLVMGetTypeKind(param);
    LLVMTypeKind arg_kind = LLVMGetTypeKind(arg_type);

    if((param_kind == LLVMPointerTypeKind) &&
      (arg_kind == LLVMIntegerTypeKind))
      return LLVMBuildIntToPtr(c->builder, arg, param, "");

    if((param_kind == LLVMIntegerTypeKind) &&
      (arg_kind == LLVMPointerTypeKind))
      return LLVMBuildPtrToInt(c->builder, arg, param, "");

    if((param_kind == LLVMStructTypeKind) && (arg_kind == LLVMStructTypeKind))
      return arg;
  }

  report_ffi_type_err(c, decl, ast, name);
  return NULL;
}

static bool same_ffi_type(compile_t* c, LLVMTypeRef a, LLVMTypeRef b)
{
  if(a == b)
    return true;

  if((a == c->void_type) || (b == c->void_type))
    return false;

  return LLVMABISizeOfType(c->target_data, a) ==
    LLVMABISizeOfType(c->target_data, b);
}

bool gencall_ffi_types_match(compile_t* c, ast_t* ast, LLVMTypeRef type,
  LLVMTypeRef other_type, ast_t* other_decl)
{
  unsigned count = LLVMCountParamTypes(type);
  const char* conflict = NULL;

  if(count != LLVMCountParamTypes(other_type))
  {
    conflict = "conflicting declarations for FFI function: declarations have "
      "an incompatible number of parameters";
  }
  else if(!same_ffi_type(c, LLVMGetReturnType(type),
    LLVMGetReturnType(other_type)))
  {
    conflict = "conflicting calls for FFI function: return values have "
      "incompatible types";
  }
  else
  {
    size_t size = count * sizeof(LLVMTypeRef);
    LLVMTypeRef* params = (LLVMTypeRef*)ponyint_pool_alloc_size(size);
    LLVMTypeRef* other_params = (LLVMTypeRef*)ponyint_pool_alloc_size(size);
    LLVMGetParamTypes(type, params);
    LLVMGetParamTypes(other_type, other_params);

    for(unsigned i = 0; (i < count) && (conflict == NULL); i++)
    {
      if(!same_ffi_type(c, params[i], other_params[i]))
        conflict = "conflicting calls for FFI function: parameters have "
          "incompatible types";
    }

    ponyint_pool_free_size(size, params);
    ponyint_pool_free_size(size, other_params);
  }

  if(conflict == NULL)
    return true;

  ast_error(c->opt->check.errors, ast, "%s", conflict);

  if(other_decl != NULL)
    ast_error_continue(c->opt->check.errors, other_decl,
      "first declaration is here");

  return false;
}

bool gencall_ffi_arg_ok(compile_t* c, ast_t* arg, ast_t* type)
{
  reach_type_t* t = reach_type(c->reach, type, c->opt);

  if((t == NULL) || (t->underlying != TK_TUPLETYPE))
    return true;

  ast_error(c->opt->check.errors, arg, "cannot pass tuples as FFI arguments");
  ast_error_continue(c->opt->check.errors, arg, "argument type is %s",
    ast_print_type(type, c->opt->strtab));
  return false;
}

// Converts value, which is the argument arg of an FFI call, to the parameter's
// type. d_param is the declared parameter: NULL or TK_ELLIPSIS for an argument
// after the declared ones. param is the parameter's LLVM type: NULL if the
// LLVM function has no parameter at this position. The two can differ, because
// the LLVM function can come from another declaration. C's conversions don't
// apply to an intrinsic.
static LLVMValueRef convert_ffi_arg(compile_t* c, ffi_decl_t* ffi_decl,
  ast_t* ast, ast_t* arg, LLVMValueRef value, ast_t* d_param, LLVMTypeRef param,
  bool intrinsic)
{
  deferred_reification_t* reify = c->frame->reify;
  bool declared = (d_param != NULL) && (ast_id(d_param) != TK_ELLIPSIS);
  ast_t* arg_type = deferred_reify(reify, ast_type(arg), c->opt);

  if(!gencall_ffi_arg_ok(c, arg, arg_type))
  {
    ast_free_unattached(arg_type);
    return NULL;
  }

  if(declared)
  {
    ast_t* p_type = deferred_reify(reify, ast_childidx(d_param, 1), c->opt);
    reach_type_t* pt = reach_type(c->reach, p_type, c->opt);
    pony_assert(pt != NULL);

    // A USize given to a Pointer[None] parameter is an address, not a value to
    // box.
    if(!is_pointer(pt->ast))
    {
      value = gen_assign_cast(c, ((compile_type_t*)pt->c_type)->use_type, value,
        arg_type);
    }

    ast_free_unattached(p_type);
  } else if((param == NULL) && !intrinsic) {
    value = promote_c_arg(c, value, arg_type);
  }

  ast_free_unattached(arg_type);

  if(param == NULL)
    return value;

  return cast_ffi_arg(c, ffi_decl, ast, value, param, "parameters");
}

// Generates the arguments of an FFI call into values, with the types of the
// param_count parameters in params. d_param is the first declared parameter.
// Returns false if there's an error or if an argument jumps away. *result is
// then what the call has to return.
static bool gen_ffi_args(compile_t* c, ffi_decl_t* ffi_decl, ast_t* ast,
  ast_t* d_param, LLVMTypeRef* params, int param_count, bool intrinsic,
  LLVMValueRef* values, LLVMValueRef* result)
{
  ast_t* args = ast_childidx(ast, 2);
  int i = 0;
  for(ast_t* arg = ast_child(args); arg != NULL; arg = ast_sibling(arg))
  {
    values[i] = gen_expr(c, arg);
    if((values[i] == NULL) || (values[i] == GEN_NOVALUE))
    {
      *result = values[i];
      return false;
    }
    i++;
  }

  // The collector can run during a later argument, and a conversion can make an
  // integer of a pointer. So no conversion comes before the last argument.
  i = 0;
  for(ast_t* arg = ast_child(args); arg != NULL; arg = ast_sibling(arg))
  {
    values[i] = convert_ffi_arg(c, ffi_decl, ast, arg, values[i], d_param,
      (i < param_count) ? params[i] : NULL, intrinsic);
    if(values[i] == NULL)
    {
      *result = NULL;
      return false;
    }
    i++;
    if(d_param != NULL)
      d_param = ast_sibling(d_param);
  }
  return true;
}

LLVMValueRef gen_ffi(compile_t* c, ast_t* ast)
{
  AST_GET_CHILDREN(ast, id, typeargs, args, named_args, can_err);

  // Get the function name, +1 to skip leading @
  const char* f_name = ast_name(id) + 1;
  bool intrinsic = !strncmp(f_name, "llvm.", 5) ||
    !strncmp(f_name, "internal.", 9);
  bool riscv_c_abi = !intrinsic && target_is_riscv(c->opt->triple);

  deferred_reification_t* reify = c->frame->reify;

  // Get the return type.
  ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
  reach_type_t* t = reach_type(c->reach, type, c->opt);
  pony_assert(t != NULL);

  // The expr pass doesn't see a tuple that is the type argument for a type
  // parameter.
  if(!intrinsic && (t->underlying == TK_TUPLETYPE))
  {
    ast_error(c->opt->check.errors, ast,
      "an FFI function cannot return a tuple");
    ast_error_continue(c->opt->check.errors, ast, "return type is %s",
      ast_print_type(type, c->opt->strtab));
    ast_free_unattached(type);
    return NULL;
  }

  ast_free_unattached(type);

  ast_t* decl = (ast_t*)ast_data(ast);
  pony_assert(decl != NULL);

  // A call with a `\by_value\` declaration must not get to the function lookup
  // below. It would find the C function itself, and not the one that passes the
  // struct by value.
  if(ffi_is_by_value(decl, c->opt->strtab))
  {
    AST_GET_CHILDREN(decl, decl_id2, decl_ret2, decl_params2,
      decl_named2, decl_can_err2);
    ast_t* ret_ann = ast_child(decl_ret2);

    // The thunk has a fixed signature matching the declaration. Reject
    // call sites that vary the return type.
    if(reach_type(c->reach, ret_ann, c->opt) != t)
    {
      ast_error(c->opt->check.errors, ast,
        "conflicting calls for FFI function: return values have "
        "incompatible types");
      ast_error_continue(c->opt->check.errors, decl,
        "first declaration is here");
      return NULL;
    }

    bool ret_is_struct = (t->underlying == TK_STRUCT) &&
      ast_has_annotation(ret_ann, "by_value", c->opt->strtab);

    // The module of the declaration's package isn't always the active one: a
    // default argument copied into a call is generated in the module of the
    // caller.
    size_t index = codegen_module_index_for_module(c,
      ast_nearest(decl, TK_MODULE));
    LLVMValueRef thunk_func = LLVMGetNamedFunction(
      c->per_module_states[index].module,
      genname_ffi_thunk(c->reach, decl, c->opt->strtab));
    pony_assert(thunk_func != NULL);
    thunk_func = codegen_resolve_function(c, thunk_func);

    int count = (int)ast_childcount(args);
    int thunk_count = ret_is_struct ? count + 1 : count;
    size_t buf_size = (size_t)thunk_count * sizeof(LLVMValueRef);
    LLVMValueRef* f_args = (LLVMValueRef*)ponyint_pool_alloc_size(buf_size);

    int arg_offset = ret_is_struct ? 1 : 0;

    LLVMTypeRef thunk_type = LLVMGlobalGetValueType(thunk_func);
    size_t params_size = (size_t)thunk_count * sizeof(LLVMTypeRef);
    LLVMTypeRef* f_params =
      (LLVMTypeRef*)ponyint_pool_alloc_size(params_size);
    LLVMGetParamTypes(thunk_type, f_params);

    LLVMValueRef failed = NULL;
    if(!gen_ffi_args(c, NULL, ast, ast_child(decl_params2),
      f_params + arg_offset, count, false, f_args + arg_offset, &failed))
    {
      ponyint_pool_free_size(params_size, f_params);
      ponyint_pool_free_size(buf_size, f_args);
      return failed;
    }

    LLVMValueRef ret_ptr = NULL;

    if(ret_is_struct)
    {
      ret_ptr = gencall_allocstruct(c, t);
      f_args[0] = ret_ptr;
    }

    LLVMValueRef result;
    codegen_debugloc(c, ast);
    gencall_runtime(c, "ponyint_gc_native_alias", NULL, 0, "");
    result = build_ffi_call(c, thunk_type, thunk_func, f_args, thunk_count,
      riscv_c_abi);
    codegen_debugloc(c, NULL);

    ponyint_pool_free_size(params_size, f_params);
    ponyint_pool_free_size(buf_size, f_args);

    compile_type_t* c_t = (compile_type_t*)t->c_type;

    if(ret_is_struct)
    {
      result = ret_ptr;
    }
    else if(is_none(t->ast))
    {
      result = codegen_resolve_global(c, c_t->instance);
    }
    else
    {
      result = gen_assign_cast(c, c_t->use_type, result, t->ast_cap);
    }

    return result;
  }

  // Normal (non-by_value) FFI path.
  for(list_t* p = c->reach->by_value_ffi; p != NULL; p = ponyint_list_next(p))
  {
    ast_t* other = (ast_t*)ponyint_list_data(p);

    if(ast_name(ast_child(other)) == ast_name(id))
    {
      ast_error(c->opt->check.errors, ast, "conflicting declarations for FFI "
        "function: only one of them has \\by_value\\");
      ast_error_continue(c->opt->check.errors, decl, "this call's declaration "
        "is here");
      ast_error_continue(c->opt->check.errors, other, "the declaration with "
        "\\by_value\\ is here");
      return NULL;
    }
  }

  ffi_decl_t* ffi_decl;
  bool is_func = false;
  LLVMValueRef func = LLVMGetNamedGlobal(c->module, f_name);

  if(func == NULL)
  {
    func = LLVMGetNamedFunction(c->module, f_name);
    is_func = true;
  }

  if(func == NULL)
  {
    func = declare_ffi(c, f_name, t, decl, intrinsic, riscv_c_abi);

    // With per-module, check other modules for a conflicting declaration
    // of the same FFI function.
    if(c->per_module_count > 0)
    {
      for(size_t mi = 0; mi < c->per_module_count; mi++)
      {
        if(mi == c->current_module_index)
          continue;

        LLVMValueRef other_func =
          LLVMGetNamedFunction(c->per_module_states[mi].module, f_name);

        if(other_func != NULL)
        {
          LLVMTypeRef this_type = LLVMGlobalGetValueType(func);
          LLVMTypeRef other_type = LLVMGlobalGetValueType(other_func);

          if((this_type != other_type) || riscv_c_abi)
          {
            ffi_decl_t kk;
            kk.func = other_func;
            size_t idx2 = HASHMAP_UNKNOWN;
            ffi_decl_t* other_decl = ffi_decls_get(
              &c->per_module_states[mi].ffi_decls, &kk, &idx2);

            if(!gencall_ffi_types_match(c, ast, this_type, other_type,
              (other_decl != NULL) ? other_decl->decl : NULL))
              return NULL;

            if(riscv_c_abi && (other_decl != NULL) &&
              !ffi_extensions_match(func, other_func,
                LLVMCountParamTypes(this_type)))
            {
              ast_error(c->opt->check.errors, ast,
                "conflicting declarations for FFI function: incompatible "
                "RISC-V integer extensions");
              ast_error_continue(c->opt->check.errors, other_decl->decl,
                "first declaration is here");
              return NULL;
            }
          }
          break;
        }
      }
    }

    size_t index = HASHMAP_UNKNOWN;

#ifndef PONY_NDEBUG
    ffi_decl_t k;
    k.func = func;

    ffi_decl = ffi_decls_get(&c->ffi_decls, &k, &index);
    pony_assert(ffi_decl == NULL);
#endif

    ffi_decl = POOL_ALLOC(ffi_decl_t);
    ffi_decl->func = func;
    ffi_decl->decl = decl;
    ffi_decl->call = ast;

    ffi_decls_putindex(&c->ffi_decls, ffi_decl, index);
  } else {
    ffi_decl_t k;
    k.func = func;
    size_t index = HASHMAP_UNKNOWN;

    ffi_decl = ffi_decls_get(&c->ffi_decls, &k, &index);

    if((ffi_decl == NULL) &&
      (!is_func || LLVMHasMetadataStr(func, PONY_MD_ABI)))
    {
      ast_error(c->opt->check.errors, ast, "cannot use '%s' as an FFI name: "
        "name is already in use by the internal ABI", f_name);
      return NULL;
    }

    pony_assert(is_func);
  }

  // Generate the arguments.
  int count = (int)ast_childcount(args);
  size_t buf_size = count * sizeof(LLVMValueRef);
  LLVMValueRef* f_args = (LLVMValueRef*)ponyint_pool_alloc_size(buf_size);

  LLVMTypeRef f_type = LLVMGlobalGetValueType(func);
  int param_count = (int)LLVMCountParamTypes(f_type);

  if((count < param_count) ||
    ((count > param_count) && !LLVMIsFunctionVarArg(f_type)))
  {
    ast_error(c->opt->check.errors, ast,
      "conflicting declarations for FFI function: declarations have an "
      "incompatible number of parameters");

    if(ffi_decl != NULL)
      ast_error_continue(c->opt->check.errors, ffi_decl->decl, "first "
        "declaration is here");

    ponyint_pool_free_size(buf_size, f_args);
    return NULL;
  }

  size_t params_size = param_count * sizeof(LLVMTypeRef);
  LLVMTypeRef* f_params = (LLVMTypeRef*)ponyint_pool_alloc_size(params_size);
  LLVMGetParamTypes(f_type, f_params);

  LLVMValueRef failed = NULL;
  bool ok = gen_ffi_args(c, ffi_decl, ast, ast_child(ast_childidx(decl, 2)),
    f_params, param_count, intrinsic, f_args, &failed);
  ponyint_pool_free_size(params_size, f_params);

  if(!ok)
  {
    ponyint_pool_free_size(buf_size, f_args);
    return failed;
  }

  if(!intrinsic_keeps_no_pointer(func) &&
    !gengc_noncapturing_ffi(c, f_name))
    gencall_runtime(c, "ponyint_gc_native_alias", NULL, 0, "");

  LLVMValueRef result;
  codegen_debugloc(c, ast);
  result = build_ffi_call(c, f_type, func, f_args, count, riscv_c_abi);

  if(!intrinsic)
  {
    ast_t* arg = ast_child(args);
    ast_t* d_param = ast_child(ast_childidx(decl, 2));

    for(int i = 0; i < count; i++)
    {
      // An argument after `...` has only its own type.
      bool declared = (d_param != NULL) && (ast_id(d_param) != TK_ELLIPSIS);
      ast_t* type = deferred_reify(reify,
        declared ? ast_childidx(d_param, 1) : ast_type(arg), c->opt);
      extend_c_arg(c, result, i, type);
      ast_free_unattached(type);
      arg = ast_sibling(arg);

      if(declared)
        d_param = ast_sibling(d_param);
    }
  }

  codegen_debugloc(c, NULL);
  ponyint_pool_free_size(buf_size, f_args);

  compile_type_t* c_t = (compile_type_t*)t->c_type;

  // Special case a None return value, which is used for void functions.
  bool isnone = is_none(t->ast);
  bool isvoid = LLVMGetReturnType(f_type) == c->void_type;

  if(isnone && isvoid)
  {
    result = codegen_resolve_global(c, c_t->instance);
  } else if(isnone != isvoid) {
    report_ffi_type_err(c, ffi_decl, ast, "return values");
    return NULL;
  }

  result = cast_ffi_arg(c, ffi_decl, ast, result, c_t->use_type,
    "return values");
  result = gen_assign_cast(c, c_t->use_type, result, t->ast_cap);

  return result;
}

LLVMValueRef gencall_runtime(compile_t* c, const char *name,
  LLVMValueRef* args, int count, const char* ret)
{
  LLVMValueRef func = LLVMGetNamedFunction(c->module, name);
  LLVMTypeRef func_type = LLVMGlobalGetValueType(func);

  pony_assert(func != NULL);

  return LLVMBuildCall2(c->builder, func_type, func, args, count, ret);
}

LLVMValueRef gencall_create(compile_t* c, reach_type_t* t, ast_t* call)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  // If it's statically known that the calling actor can't possibly capture a
  // reference to the new actor, because the result value of the constructor
  // call is discarded at the immediate syntax level, we can make certain
  // optimizations related to the actor reference count and the cycle detector.
  bool no_inc_rc = call && !is_result_needed(call, c->opt);

  LLVMValueRef args[3];
  args[0] = codegen_ctx(c);
  args[1] = codegen_resolve_global(c, c_t->desc);
  args[2] = LLVMConstInt(c->i1, no_inc_rc ? 1 : 0, false);

  return gencall_runtime(c, "pony_create", args, 3, "");
}

LLVMValueRef gencall_alloc(compile_t* c, reach_type_t* t, ast_t* call)
{
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  // Do nothing for primitives.
  if(c_t->primitive != NULL)
    return NULL;

  // Do nothing for Pointer and NullablePointer.
  if(is_pointer(t->ast) || is_nullable_pointer(t->ast))
    return NULL;

  // Use the global instance if we have one.
  if(c_t->instance != NULL)
    return codegen_resolve_global(c, c_t->instance);

  if(t->underlying == TK_ACTOR)
    return gencall_create(c, t, call);

  return gencall_allocstruct(c, t);
}

LLVMValueRef gencall_allocstruct(compile_t* c, reach_type_t* t)
{
  // We explicitly want a boxed version.
  // Allocate the object.
  LLVMValueRef args[3];
  args[0] = codegen_ctx(c);

  LLVMValueRef result;
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  size_t size = c_t->alloc_size;
  if(size == 0)
    size = 1;

  // The shared-start allocators have no finaliser variant.
  bool shared_start = gentype_first_embed(c, t) != NULL;
  pony_assert(!shared_start || (c_t->final_fn == NULL));

  if(size <= HEAP_MAX)
  {
    uint32_t index = ponyint_heap_index(size);
    args[1] = LLVMConstInt(c->i32, index, false);
    if(shared_start)
      result = gencall_runtime(c, "pony_alloc_small_shared_start", args, 2, "");
    else if(c_t->final_fn == NULL)
      result = gencall_runtime(c, "pony_alloc_small", args, 2, "");
    else
      result = gencall_runtime(c, "pony_alloc_small_final", args, 2, "");
  } else {
    args[1] = LLVMConstInt(c->intptr, size, false);
    if(shared_start)
      result = gencall_runtime(c, "pony_alloc_large_shared_start", args, 2, "");
    else if(c_t->final_fn == NULL)
      result = gencall_runtime(c, "pony_alloc_large", args, 2, "");
    else
      result = gencall_runtime(c, "pony_alloc_large_final", args, 2, "");
  }

  set_descriptor(c, t, result);

  return result;
}

LLVMTypeRef error_flag_type(compile_t* c, LLVMTypeRef real_type)
{
  if(real_type == c->void_type)
    return c->i1;

  LLVMTypeRef elements[2];
  elements[0] = real_type;
  elements[1] = c->i1;
  return LLVMStructTypeInContext(c->context, elements, 2, false);
}

LLVMValueRef wrap_result(compile_t* c, LLVMValueRef value,
  LLVMValueRef is_error)
{
  if(value == NULL)
    return is_error;

  LLVMTypeRef elements[2];
  elements[0] = LLVMTypeOf(value);
  elements[1] = c->i1;
  LLVMTypeRef struct_type = LLVMStructTypeInContext(c->context, elements, 2,
    false);

  LLVMValueRef result = LLVMGetUndef(struct_type);
  result = LLVMBuildInsertValue(c->builder, result, value, 0, "");
  result = LLVMBuildInsertValue(c->builder, result, is_error, 1, "");
  return result;
}

LLVMValueRef unwrap_result(compile_t* c, LLVMValueRef tuple)
{
  (void)c;
  return LLVMBuildExtractValue(c->builder, tuple, 0, "");
}

LLVMValueRef unwrap_error(compile_t* c, LLVMValueRef tuple)
{
  LLVMTypeRef type = LLVMTypeOf(tuple);
  if(LLVMGetTypeKind(type) == LLVMStructTypeKind)
    return LLVMBuildExtractValue(c->builder, tuple, 1, "");
  return tuple;
}

void gencall_memcpy(compile_t* c, LLVMValueRef dst, LLVMValueRef src,
  LLVMValueRef n)
{
  LLVMValueRef func = LLVMMemcpy(c->module, target_is_ilp32(c->opt->triple));
  LLVMTypeRef func_type = LLVMGlobalGetValueType(func);

  LLVMValueRef args[4];
  args[0] = dst;
  args[1] = src;
  args[2] = n;
  args[3] = LLVMConstInt(c->i1, 0, false);
  LLVMBuildCall2(c->builder, func_type, func, args, 4, "");
}

void gencall_memmove(compile_t* c, LLVMValueRef dst, LLVMValueRef src,
  LLVMValueRef n)
{
  LLVMValueRef func = LLVMMemmove(c->module, target_is_ilp32(c->opt->triple));
  LLVMTypeRef func_type = LLVMGlobalGetValueType(func);

  LLVMValueRef args[4];
  args[0] = dst;
  args[1] = src;
  args[2] = n;
  args[3] = LLVMConstInt(c->i1, 0, false);
  LLVMBuildCall2(c->builder, func_type, func, args, 4, "");
}

void gencall_lifetime_start(compile_t* c, LLVMValueRef ptr)
{
  LLVMValueRef func = LLVMLifetimeStart(c->module, c->ptr);
  LLVMTypeRef func_type = LLVMGlobalGetValueType(func);
  LLVMBuildCall2(c->builder, func_type, func, &ptr, 1, "");
}

void gencall_lifetime_end(compile_t* c, LLVMValueRef ptr)
{
  LLVMValueRef func = LLVMLifetimeEnd(c->module, c->ptr);
  LLVMTypeRef func_type = LLVMGlobalGetValueType(func);
  LLVMBuildCall2(c->builder, func_type, func, &ptr, 1, "");
}
