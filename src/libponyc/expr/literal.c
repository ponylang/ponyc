#include "literal.h"
#include "call.h"
#include "postfix.h"
#include "reference.h"
#include "../ast/astbuild.h"
#include "../pass/expr.h"
#include "../type/subtype.h"
#include "../type/assemble.h"
#include "../type/alias.h"
#include "../type/lookup.h"
#include "../type/reify.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "control.h"
#include "../ast/token.h"
#include "../ast/stringtab.h"
#include "ponyassert.h"
#include "../type/cap.h"
#include <string.h>


#define UIF_UNDECIDED_PART  -5  // ponyc can't tell which type another value has
#define UIF_UNDECIDED       -4  // ponyc can't tell which number types fit
#define UIF_MANY_FORMALS    -3  // More than one type parameter allows numbers
#define UIF_AMBIGUOUS_UNION -2  // A union of a type parameter and a number type
#define UIF_ERROR       -1
#define UIF_NO_TYPES    0
#define UIF_INT_MASK    0x03FFF
#define UIF_ALL_TYPES   0x0FFFF
#define UIF_CONSTRAINED 0x10000
#define UIF_COUNT       16

static bool uifset_is_undecided(int r)
{
  return (r == UIF_UNDECIDED) || (r == UIF_UNDECIDED_PART);
}

static struct
{
  const char* name;
  lexint_t limit;
  bool neg_plus_one;    // Is a negated value allowed to be 1 bigger
} const _str_uif_types[UIF_COUNT] =
{
  { "U8", {0x100, 0}, false },
  { "U16", {0x10000, 0}, false },
  { "U32", {0x100000000LL, 0}, false },
  { "U64", {0, 1}, false },
  { "U128", {0, 0}, false },  // Limit checked by lexer
  { "ULong", {0, 1}, false }, // Limited to 64 bits
  { "USize", {0, 1}, false }, // Limited to 64 bits
  { "I8", {0x80, 0}, true },
  { "I16", {0x8000, 0}, true },
  { "I32", {0x80000000, 0}, true },
  { "I64", {0x8000000000000000ULL, 0}, true },
  { "I128", {0, 0x8000000000000000ULL}, true },
  { "ILong", {0x8000000000000000ULL, 0}, true }, // Limited to 64 bits
  { "ISize", {0x8000000000000000ULL, 0}, true }, // Limited to 64 bits
  { "F32", {0, 0}, false },
  { "F64", {0, 0}, false }
};


typedef struct lit_op_info_t
{
  const char* name;
  size_t arg_count;
  bool can_propogate_literal;
  bool neg_plus_one;
} lit_op_info_t;

static const lit_op_info_t _operator_fns[] =
{
  { "add", 1, true, false },
  { "sub", 1, true, false },
  { "mul", 1, true, false },
  { "div", 1, true, false },
  { "rem", 1, true, false },
  { "neg", 0, true, true },
  { "shl", 1, true, false },
  { "shr", 1, true, false },
  { "op_and", 1, true, false },
  { "op_or", 1, true, false },
  { "op_xor", 1, true, false },
  { "op_not", 0, true, false },
  { "eq", 1, false, false },
  { "ne", 1, false, false },
  { "lt", 1, false, false },
  { "le", 1, false, false },
  { "gt", 1, false, false },
  { "ge", 1, false, false },
  { NULL, 0, false, false }  // Terminator
};


static lit_op_info_t const* lookup_literal_op(const char* name)
{
  for(int i = 0; _operator_fns[i].name != NULL; i++)
    if(strcmp(name, _operator_fns[i].name) == 0)
      return &_operator_fns[i];

  return NULL;
}


bool expr_literal(pass_opt_t* opt, ast_t* ast, const char* name)
{
  ast_t* type = type_builtin(opt, ast, name);

  if(is_typecheck_error(type))
    return false;

  ast_settype(ast, type);
  return true;
}


void make_literal_type(ast_t* ast)
{
  ast_t* type = ast_from(ast, TK_LITERAL);
  ast_settype(ast, type);
}


bool is_type_literal(ast_t* type)
{
  if(type == NULL)
    return false;

  return ast_id(type) == TK_LITERAL;
}


bool is_pure_numeric_literal_expr(ast_t* ast)
{
  if(ast == NULL)
    return false;

  switch(ast_id(ast))
  {
    case TK_INT:
    case TK_FLOAT:
      return true;

    case TK_SEQ:
      return (ast_childcount(ast) == 1) &&
        is_pure_numeric_literal_expr(ast_child(ast));

    case TK_TUPLE:
    {
      if(ast_child(ast) == NULL)
        return false;

      for(ast_t* elem = ast_child(ast); elem != NULL; elem = ast_sibling(elem))
      {
        if(!is_pure_numeric_literal_expr(elem))
          return false;
      }

      return true;
    }

    case TK_CALL:
    {
      AST_GET_CHILDREN(ast, receiver, positional, named, question);

      if((ast_id(receiver) != TK_DOT) || (ast_id(named) != TK_NONE) ||
        (ast_id(question) != TK_NONE))
        return false;

      AST_GET_CHILDREN(receiver, lhs, op_id);

      if(ast_id(op_id) != TK_ID)
        return false;

      const lit_op_info_t* op = lookup_literal_op(ast_name(op_id));

      if((op == NULL) || !op->can_propogate_literal)
        return false;

      size_t argc = (ast_id(positional) == TK_NONE) ?
        0 : ast_childcount(positional);

      if(argc != op->arg_count)
        return false;

      if(!is_pure_numeric_literal_expr(lhs))
        return false;

      for(ast_t* arg = (argc > 0) ? ast_child(positional) : NULL; arg != NULL;
        arg = ast_sibling(arg))
      {
        if(!is_pure_numeric_literal_expr(arg))
          return false;
      }

      return true;
    }

    default:
      return false;
  }
}


// Type chains

// TODO: explain what the hell is going on

#define CHAIN_CARD_BASE   0 // Basic type
#define CHAIN_CARD_ARRAY  1 // Array member

// The literals of an operator, and those of an array, get one type. If the
// elements of an array are tuples, each place in them is separate.
typedef enum
{
  LIT_GROUP_NONE,   // Not in an operator or an array
  LIT_GROUP_ANY,    // Any numeric type
  LIT_GROUP_FLOAT   // A float literal is one of them
} lit_group_t;

typedef struct lit_chain_t
{
  size_t cardinality; // Tuple cardinality / CHAIN_CARD_* value
  size_t index;
  ast_t* formal;
  ast_t* cached_type;
  const char* name;
  int cached_uif_index;
  bool valid_for_float;
  bool undecided; // ponyc can't tell which number types fit a literal
  bool skip_undecided; // literal_can_coerce lets such a literal fit
  bool only_undecided; // report_ambiguous_literal reports only such a literal
  ast_t* siblings_of; // The control expression whose values give the type
  ast_t* pattern; // As for control_sibling_types
  bool maybe_int; // ponyc can't tell if `formal` can be an integer type
  lit_group_t group;
  struct lit_chain_t* next; // Next node
} lit_chain_t;


static int uifset_parts(pass_opt_t* opt, ast_t* type, lit_chain_t* chain,
  int* undecided);

static int uifset(pass_opt_t* opt, ast_t* type, lit_chain_t* chain);

static bool coerce_literal_to_type(ast_t** literal_expr, ast_t* target_type,
  lit_chain_t* chain, pass_opt_t* options, bool report_errors,
  bool narrow_iftype, const lit_fallback_t* sibling_fallback);

static bool unify(ast_t* ast, pass_opt_t* options, ast_t* pattern,
  bool report_errors);

static bool literal_can_coerce(ast_t* literal_expr, ast_t* target_type,
  lit_chain_t* chain, pass_opt_t* opt, bool narrow_iftype, bool check_unify,
  ast_t* outer_stop, const lit_siblings_t* siblings, ast_t** out_outside);


static void chain_init_head(lit_chain_t* head)
{
  pony_assert(head != NULL);

  head->cardinality = CHAIN_CARD_BASE;
  head->formal = NULL;
  head->cached_type = NULL;
  head->name = NULL;
  head->cached_uif_index = -1;
  head->valid_for_float = false;
  head->undecided = false;
  head->skip_undecided = false;
  head->siblings_of = NULL;
  head->pattern = NULL;
  head->only_undecided = false;
  head->maybe_int = false;
  head->group = LIT_GROUP_NONE;
  head->next = head;
}


// The head of the chain that `chain` is a link of.
static lit_chain_t* chain_base(lit_chain_t* chain)
{
  pony_assert(chain != NULL);

  while(chain->cardinality != CHAIN_CARD_BASE)
    chain = chain->next;

  return chain;
}


static void chain_clear_cache(lit_chain_t* chain)
{
  chain = chain_base(chain);

  ast_free_unattached(chain->cached_type);
  chain->formal = NULL;
  chain->cached_type = NULL;
  chain->name = NULL;
  chain->cached_uif_index = -1;
  chain->valid_for_float = false;
}


static void chain_add(lit_chain_t* chain, lit_chain_t* new_link,
  size_t cardinality)
{
  pony_assert(new_link != NULL);
  pony_assert(cardinality != CHAIN_CARD_BASE);

  new_link->cardinality = cardinality;
  new_link->index = 0;

  pony_assert(chain != NULL);
  pony_assert(chain->next != NULL);
  new_link->group = (cardinality == CHAIN_CARD_ARRAY) ?
    chain->group : LIT_GROUP_NONE;
  new_link->next = chain->next;
  chain->next = new_link;

  chain_clear_cache(new_link);
}


static void chain_remove(lit_chain_t* old_tail)
{
  pony_assert(old_tail != NULL);
  pony_assert(old_tail->next != NULL);
  pony_assert(old_tail->next->next != NULL);
  pony_assert(old_tail->next->next->cardinality == CHAIN_CARD_BASE);

  old_tail->next = old_tail->next->next;
  chain_clear_cache(old_tail);
}


// Determine the UIF types that satisfy the given "simple" type.
// Here a simple type is defined as a non-tuple type that does not depend on
// any formal parameters.
static int uifset_simple_type(pass_opt_t* opt, ast_t* type, int* undecided)
{
  pony_assert(type != NULL);

  int set = 0;
  ast_t* scope = (opt->check.frame->file != NULL) ?
    opt->check.frame->file : type;

  for(int i = 0; i < UIF_COUNT; i++)
  {
    ast_t* uif = type_builtin(opt, scope, _str_uif_types[i].name);
    type_set_start_cap(uif, TK_VAL);
    type_set_eph(uif, TK_EPHEMERAL);

    bool stopped = false;

    if(is_subtype_noting_guard(uif, type, &stopped, opt))
      set |= (1 << i);
    else if(stopped)
      *undecided |= (1 << i);

    ast_free(uif);
  }

  return set;
}


ast_t* literal_drop_number_supertypes(pass_opt_t* opt, ast_t* type,
  size_t depth)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      ast_free_unattached(type);
      return (unfolded != NULL) ?
        literal_drop_number_supertypes(opt, unfolded, depth) : NULL;
    }

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* r = ast_from(type, ast_id(type));

      for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
      {
        ast_t* part = literal_drop_number_supertypes(opt, ast_dup(p),
          depth);

        if(part != NULL)
          ast_append(r, part);
        else if(ast_id(type) == TK_TUPLETYPE)
          ast_append(r, ast_from(p, TK_DONTCARETYPE));
      }

      ast_free_unattached(type);

      if(ast_child(r) != NULL)
        return r;

      ast_free_unattached(r);
      return NULL;
    }

    case TK_NOMINAL:
    {
      if(strcmp(ast_name(ast_childidx(type, 1)), "Array") != 0)
        break;

      // An alias can name itself in the element type, so this has to stop.
      if(depth == 0)
        return type;

      ast_t* element = ast_child(ast_childidx(type, 2));
      ast_t* part = literal_drop_number_supertypes(opt, ast_dup(element),
        depth - 1);

      if(part == NULL)
      {
        ast_free_unattached(type);
        return NULL;
      }

      ast_replace(&element, part);
      return type;
    }

    case TK_ARROW:
    {
      // The type that uifset looks at.
      ast_t* lower = viewpoint_lower(type, opt);

      if(lower == NULL)
        lower = ast_dup(ast_childidx(type, 1));

      ast_free_unattached(type);
      return literal_drop_number_supertypes(opt, lower, depth);
    }

    case TK_DONTCARETYPE:
    case TK_NONE:
      return type;

    default: {}
  }

  ast_t* scope = (opt->check.frame->file != NULL) ?
    opt->check.frame->file : type;
  ast_t* number = type_builtin(opt, scope, "Number");
  int undecided = 0;

  // A type that isn't a number type gives a literal nothing, whether or not a
  // number fits it. So a type that ponyc can't decide on goes too.
  bool keep = is_subtype_ignore_cap(type, number, NULL, opt) ||
    ((uifset_simple_type(opt, type, &undecided) == UIF_NO_TYPES) &&
      (undecided == 0));
  ast_free_unattached(number);

  if(keep)
    return type;

  ast_free_unattached(type);
  return NULL;
}


// Determine the UIF types that the given formal parameter may be
static int uifset_formal_param(pass_opt_t* opt, ast_t* type_param_ref,
  lit_chain_t* chain, int* undecided)
{
  pony_assert(type_param_ref != NULL);
  pony_assert(ast_id(type_param_ref) == TK_TYPEPARAMREF);

  ast_t* type_param = (ast_t*)ast_data(type_param_ref);

  pony_assert(type_param != NULL);
  pony_assert(ast_id(type_param) == TK_TYPEPARAM);
  pony_assert(chain != NULL);

  if(!cap_series_empty(type_param_ref) &&
    !is_cap_sub_cap(TK_VAL, TK_NONE, type_cap(type_param_ref),
      type_eph(type_param_ref)))
    return UIF_NO_TYPES;

  ast_t* constraint = ast_childidx(type_param, 1);
  pony_assert(constraint != NULL);

  // If the constraint is not a subtype of (Real[A] & Number) then there are no
  // legal types in the set
  BUILD(typeargs, type_param,
    NODE(TK_TYPEARGS,
      NODE(TK_TYPEPARAMREF, DATA(type_param)
        ID(ast_name(ast_child(type_param))) NODE(TK_VAL) NONE)));

  ast_t* number = type_builtin(opt, type_param, "Number");
  ast_t* real = type_builtin_args(opt, type_param, "Real", typeargs);
  type_set_start_cap(real, TK_BOX);

  bool real_stopped = false;
  bool number_stopped = false;
  bool is_real = is_subtype_noting_guard(constraint, real, &real_stopped, opt);
  bool is_number = is_subtype_noting_guard(constraint, number, &number_stopped,
    opt);
  ast_free(number);
  ast_free(real);

  if((!is_real && !real_stopped) || (!is_number && !number_stopped))
    // The formal param is not a subset of (Real[A] & Number)
    return UIF_NO_TYPES;

  // The types that fit, and the ones that ponyc can't decide on.
  int uif_set = 0;
  int open = 0;

  for(int i = 0; i < UIF_COUNT; i++)
  {
    ast_t* uif = type_builtin(opt, type_param, _str_uif_types[i].name);

    BUILD(params, type_param, NODE(TK_TYPEPARAMS, TREE(ast_dup(type_param))));
    BUILD(args, type_param, NODE(TK_TYPEARGS, TREE(uif)));

    ast_t* r_constraint = reify(constraint, params, args, opt, true);
    bool stopped = false;

    if(is_subtype_constraint_noting_guard(uif, r_constraint, &stopped, opt))
      uif_set |= (1 << i);
    else if(stopped)
      open |= (1 << i);

    ast_free_unattached(r_constraint);
    ast_free(args);
    ast_free(params);
  }

  // A literal can have this type if the constraint only allows numbers and at
  // least one number type fits.
  if(!is_real || !is_number || ((uif_set == 0) && (open != 0)))
  {
    *undecided |= UIF_CONSTRAINED;
    return UIF_NO_TYPES;
  }

  if(uif_set == 0)  // No legal types
    return UIF_NO_TYPES;

  // Given formal parameter is legal to coerce to
  if(chain->formal != NULL && chain->formal != type_param)
    return UIF_MANY_FORMALS;

  chain->formal = type_param;
  chain->name = ast_name(ast_child(type_param));
  chain->maybe_int = ((uif_set & UIF_INT_MASK) == 0) &&
    ((open & UIF_INT_MASK) != 0);
  return uif_set | UIF_CONSTRAINED;
}


// Determine the UIF types that the given non-tuple union type may be
static int uifset_union(pass_opt_t* opt, ast_t* type, lit_chain_t* chain,
  int* undecided)
{
  pony_assert(type != NULL);
  pony_assert(ast_id(type) == TK_UNIONTYPE);

  int uif_set = 0;

  // Process all elements of the union
  for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
  {
    int r = uifset_parts(opt, p, chain, undecided);

    if(r < UIF_NO_TYPES)  // Propagate errors
      return r;

    bool child_valid = (r != UIF_NO_TYPES);
    bool child_formal = ((r & UIF_CONSTRAINED) != 0);
    bool others_valid = ((uif_set & UIF_ALL_TYPES) != 0);
    bool others_formal = ((uif_set & UIF_CONSTRAINED) != 0);

    if(child_valid && others_valid && (child_formal != others_formal))
      return UIF_AMBIGUOUS_UNION;

    uif_set |= r;
  }

  // A number type that fits one member fits the union, so it makes no
  // difference if ponyc can't decide on it for another member. If the union has
  // a type parameter it does, because the union can be ambiguous.
  if((uif_set & UIF_CONSTRAINED) == 0)
    *undecided &= ~uif_set;

  return uif_set;
}


// Determine the UIF types that the given non-tuple intersection type may be
static int uifset_intersect(pass_opt_t* opt, ast_t* type, lit_chain_t* chain,
  int* undecided)
{
  pony_assert(type != NULL);
  pony_assert(ast_id(type) == TK_ISECTTYPE);

  int uif_set = UIF_ALL_TYPES;
  int possible = UIF_ALL_TYPES;
  int constraint = 0;

  for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
  {
    int stopped = 0;
    int r = uifset_parts(opt, p, chain, &stopped);

    if(r < UIF_NO_TYPES)  // Propagate errors
      return r;

    if((r & UIF_CONSTRAINED) != 0)
    {
      // We have a formal parameter
      constraint = r;
    }
    else
    {
      // A literal of an intersection is a type every member allows.
      uif_set &= r;
      possible &= r | stopped;
    }
  }

  if(constraint != 0)
  {
    // We had a formal parameter
    int constraint_set = constraint & UIF_ALL_TYPES;

    if((constraint_set & uif_set) != constraint_set)
      // UIF type limits formal parameter types, no UIF guaranteed
      return UIF_NO_TYPES;

    return constraint;
  }

  *undecided |= possible & ~uif_set;
  return uif_set;
}


// Determine the UIF types that the given type may be. Adds the ones that ponyc
// can't decide on, because a subtype check stopped, to `undecided`. For a type
// parameter that at least one number type fits, they are in the result instead.
// Adds UIF_CONSTRAINED to `undecided` if ponyc can't tell whether a literal can
// have the type of a type parameter.
static int uifset_parts(pass_opt_t* opt, ast_t* type, lit_chain_t* chain,
  int* undecided)
{
  pony_assert(chain != NULL);

  // A part that ponyc can't decide (see control_sibling_types).
  if((type != NULL) && (ast_id(type) == TK_NONE))
    return UIF_UNDECIDED_PART;

  if(is_typecheck_error(type))
    return UIF_NO_TYPES;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return uifset_union(opt, type, chain, undecided);

    case TK_ISECTTYPE:
      return uifset_intersect(opt, type, chain, undecided);

    case TK_ARROW:
    {
      // A number fits a viewpoint if it fits the lower bound. Without one, no
      // number fits, but a literal that's compared with the value by `is` still
      // needs a type, so use the right side. Where the number has to fit, the
      // subtype check reports the viewpoint.
      ast_t* lower = viewpoint_lower(type, opt);

      if(lower == NULL)
        return uifset_parts(opt, ast_childidx(type, 1), chain, undecided);

      int r = uifset_parts(opt, lower, chain, undecided);
      ast_free_unattached(lower);
      return r;
    }

    case TK_TYPEPARAMREF:
      if(chain->cardinality == CHAIN_CARD_ARRAY) // Incorrect cardinality
        return UIF_NO_TYPES;

      if(chain->cardinality != CHAIN_CARD_BASE)
      {
        // A condition can say that each type argument is a tuple.
        ast_t* tuples = type_tuple_alts(opt, type, chain->cardinality);

        if(tuples == NULL)
          return UIF_NO_TYPES;

        int r = uifset_parts(opt, tuples, chain, undecided);
        ast_free_unattached(tuples);
        return r;
      }

      return uifset_formal_param(opt, type, chain, undecided);

    case TK_TUPLETYPE:
      if(chain->cardinality != ast_childcount(type)) // Incorrect cardinality
        return UIF_NO_TYPES;

      return uifset_parts(opt, ast_childidx(type, chain->index), chain->next,
        undecided);

    case TK_NOMINAL:
      if(strcmp(ast_name(ast_childidx(type, 1)), "Array") == 0)
      {
        if(chain->cardinality != CHAIN_CARD_ARRAY) // Incorrect cardinality
          return UIF_NO_TYPES;

        ast_t* type_args = ast_childidx(type, 2);
        pony_assert(ast_childcount(type_args) == 1);
        return uifset_parts(opt, ast_child(type_args), chain->next, undecided);
      }

      if(chain->cardinality != CHAIN_CARD_BASE) // Incorrect cardinality
        return UIF_NO_TYPES;

      return uifset_simple_type(opt, type, undecided);

    case TK_TYPEALIASREF:
    {
      // Unfold the alias and re-dispatch.
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return UIF_ERROR;

      int r = uifset_parts(opt, unfolded, chain, undecided);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_DONTCARETYPE:
    case TK_FUNTYPE:
      return UIF_NO_TYPES;

    default:
      ast_error(opt->check.errors, type, "Internal error: uif type, node %d", ast_id(type));
      pony_assert(0);
      return UIF_ERROR;
  }
}


// Like uifset_parts, but the result is UIF_UNDECIDED if a number type that
// ponyc can't decide on makes a difference for the type that a literal gets.
static int uifset(pass_opt_t* opt, ast_t* type, lit_chain_t* chain)
{
  int undecided = 0;
  int r = uifset_parts(opt, type, chain, &undecided);

  if((undecided == 0) || (r < UIF_NO_TYPES))
    return r;

  // More than one number type fits in any case.
  if(((r & UIF_CONSTRAINED) == 0) && ((r & (r - 1)) != 0))
    return r;

  return UIF_UNDECIDED;
}


// Index in `_str_uif_types` when `r` has a single concrete UIF bit, or -1.
static int uif_single_index(int r)
{
  for(int i = 0; i < UIF_COUNT; i++)
  {
    if(r == (1 << i))
      return i;
  }

  return -1;
}


// Report whether integer `literal` fits in the bounds of `_str_uif_types[i]`.
static bool int_literal_in_range(ast_t* literal, int i)
{
  pony_assert(ast_id(literal) == TK_INT);
  pony_assert(i >= 0);

  if((_str_uif_types[i].limit.low == 0) && (_str_uif_types[i].limit.high == 0))
    return true;

  // There is a limit specified for this type, the literal must be smaller
  // than that.
  bool neg_plus_one = false;

  if(_str_uif_types[i].neg_plus_one)
  {
    // If the literal is immediately negated it can be equal to the given
    // limit. This is because of how the world chooses to encode negative
    // integers.
    // For example, the maximum value in an I8 is 127. But the minimum
    // value is -128.
    // We don't actually calculate the negative value here, but we have a
    // looser test if the literal is immediately negated.
    // We do not do this if the negation is not immediate, eg "-(128)".
    ast_t* parent = ast_parent(literal);
    pony_assert(parent != NULL);
    ast_t* parent_type = ast_type(parent);

    if((parent_type != NULL) && (ast_id(parent_type) == TK_OPERATORLITERAL) &&
      (ast_child(parent) == literal) &&
      ((lit_op_info_t const*)ast_data(parent_type))->neg_plus_one)
      neg_plus_one = true;
  }

  lexint_t* actual = ast_int(literal);
  int test = lexint_cmp(actual, &_str_uif_types[i].limit);
  return (test < 0) || (neg_plus_one && (test == 0));
}


// Build a type AST for a constrained formal or single UIF bit in `r`, or NULL.
// Sets `*out_index` (when non-NULL) to the UIF index, or -1 for a formal.
static ast_t* build_uif_type(pass_opt_t* opt, ast_t* from, int r,
  ast_t* formal, int* out_index)
{
  if((r & UIF_CONSTRAINED) != 0)
  {
    pony_assert(formal != NULL);

    if(out_index != NULL)
      *out_index = -1;

    BUILD(type, from,
      NODE(TK_TYPEPARAMREF, DATA(formal)
      ID(ast_name(ast_child(formal))) NODE(TK_VAL) NONE));
    return type;
  }

  int i = uif_single_index(r);

  if(i >= 0)
  {
    if(out_index != NULL)
      *out_index = i;

    return type_builtin(opt, from, _str_uif_types[i].name);
  }

  return NULL;
}


// Whether a literal can take its type from the result `r` of uifset.
static bool uifset_gives_type(int r)
{
  return (r > UIF_NO_TYPES) &&
    (((r & UIF_CONSTRAINED) != 0) || ((r & (r - 1)) == 0));
}


// Whether `literal_expr` has a float literal that has no type yet. Leaves out
// the ones in tuples.
static bool has_float_literal(ast_t* literal_expr)
{
  ast_t* type = ast_type(literal_expr);

  if((type == NULL) || ((ast_id(type) != TK_LITERAL) &&
    (ast_id(type) != TK_OPERATORLITERAL)))
    return false;

  // Control block literal
  if((ast_id(literal_expr) != TK_SEQ) && (ast_child(type) != NULL))
  {
    for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
    {
      if(has_float_literal((ast_t*)ast_data(p)))
        return true;
    }

    return false;
  }

  ast_t* first = NULL;

  switch(ast_id(literal_expr))
  {
    case TK_FLOAT:
      return true;

    case TK_SEQ:
      return has_float_literal(ast_childlast(literal_expr));

    case TK_ARRAY:
      first = ast_child(ast_childidx(literal_expr, 1));
      break;

    case TK_CALL:
      if(has_float_literal(ast_child(literal_expr)))
        return true;

      first = ast_child(ast_childidx(literal_expr, 1));
      break;

    case TK_TILDE:
    case TK_CHAIN:
    case TK_DOT:
      return has_float_literal(ast_child(literal_expr));

    case TK_RECOVER:
      return has_float_literal(ast_childidx(literal_expr, 1));

    default: {}
  }

  for(ast_t* p = first; p != NULL; p = ast_sibling(p))
  {
    if(has_float_literal(p))
      return true;
  }

  return false;
}


// If `literal_expr` is an operator or an array that isn't in another one,
// starts its group and returns true. The caller then has to end the group.
static bool group_start(lit_chain_t* chain, ast_t* literal_expr)
{
  if((chain->group != LIT_GROUP_NONE) || ((ast_id(literal_expr) != TK_CALL) &&
    (ast_id(literal_expr) != TK_ARRAY)))
    return false;

  chain->group = has_float_literal(literal_expr) ?
    LIT_GROUP_FLOAT : LIT_GROUP_ANY;
  return true;
}


static void group_end(lit_chain_t* chain)
{
  chain->group = LIT_GROUP_NONE;
}


// Whether a literal takes the type that `fallback` gives it. If not, the next
// fallback is used. A group with a float literal in it can't have an integer
// type. The type from an iftype is final, so this returns true for it, and the
// caller reports the error.
static bool takes_fallback(const lit_fallback_t* fallback, lit_group_t group,
  bool is_float, bool valid_for_float)
{
  return valid_for_float || fallback->is_iftype ||
    (!is_float && (group != LIT_GROUP_FLOAT));
}


// Whether a float literal can have the type that `r`, a result of uifset,
// gives.
static bool uifset_valid_for_float(int r, const lit_chain_t* head)
{
  return ((r & UIF_INT_MASK) == 0) &&
    (((r & UIF_CONSTRAINED) == 0) || !head->maybe_int);
}


// `r`, the result of uifset for the type that `literal` could get. A float
// literal can't have a type that might be an integer type. So this is
// UIF_UNDECIDED if ponyc can't tell whether the type parameter can be one.
static int uifset_for_literal(int r, ast_t* literal, const lit_chain_t* head)
{
  if((ast_id(literal) == TK_FLOAT) && uifset_gives_type(r) &&
    ((r & UIF_INT_MASK) == 0) && !uifset_valid_for_float(r, head))
    return UIF_UNDECIDED;

  return r;
}


// Replaces each part of `*type` that ponyc can't decide (see
// control_sibling_types) by a `_`, so that an error can show the type.
static void show_undecided_parts(ast_t** type)
{
  if(ast_id(*type) == TK_NONE)
  {
    ast_replace(type, ast_from(*type, TK_DONTCARETYPE));
    return;
  }

  if((ast_id(*type) != TK_TUPLETYPE) && (ast_id(*type) != TK_UNIONTYPE))
    return;

  for(ast_t* part = ast_child(*type); part != NULL; part = ast_sibling(part))
    show_undecided_parts(&part);
}


// An undecided_part_fn. `env` is the link of the chain below the value.
static bool literal_needs_part(pass_opt_t* opt, ast_t* type, void* env)
{
  return uifset(opt, type, (lit_chain_t*)env) == UIF_UNDECIDED_PART;
}


// Fill the given UIF type cache. Reports an error if `type` allows more than
// one type for the literal, or if ponyc can't tell which ones fit. If it allows
// none, reports an error only with `report_errors`. `type` is the type of the
// value at `at` in the chain. If `undecided` isn't NULL, sets it to whether the
// error is that ponyc can't tell which types fit. No other type may be tried
// then.
static bool uif_type(pass_opt_t* opt, ast_t* literal, ast_t* type,
  lit_chain_t* chain_head, const lit_chain_t* at, bool report_errors,
  bool* undecided)
{
  pony_assert(chain_head != NULL);
  pony_assert(chain_head->cardinality == CHAIN_CARD_BASE);

  chain_head->formal = NULL;
  int r = uifset_for_literal(uifset(opt, type, at->next), literal, chain_head);

  if(undecided != NULL)
    *undecided = uifset_is_undecided(r);

  // The literal only depends on the part of the other values at its own place.
  if((r == UIF_UNDECIDED) || ((r == UIF_UNDECIDED_PART) &&
    ((chain_head->siblings_of == NULL) ||
    !control_report_undecided(opt, chain_head->siblings_of,
      chain_head->pattern, literal, literal_needs_part, (void*)at->next))))
  {
    ast_t* shown = ast_dup(type);
    show_undecided_parts(&shown);
    ast_error(opt->check.errors, literal,
      "could not infer literal type, because ponyc can't tell which number "
      "types are subtypes of %s", ast_print_type(shown, opt->strtab));
    ast_free_unattached(shown);
  }

  if(r == UIF_AMBIGUOUS_UNION)
    ast_error(opt->check.errors, literal,
      "could not infer literal type, ambiguous union");

  if(r == UIF_MANY_FORMALS)
    ast_error(opt->check.errors, literal,
      "Cannot infer a literal type with multiple formal parameters");

  if(r < UIF_NO_TYPES)
    return false;

  if(r == UIF_NO_TYPES)
  {
    if(report_errors)
      ast_error(opt->check.errors, literal,
        "could not infer literal type, no valid types found");

    return false;
  }

  pony_assert(type != NULL);

  int uif_index = -1;
  ast_t* uif = build_uif_type(opt, literal, r, chain_head->formal, &uif_index);

  if(uif != NULL)
  {
    chain_head->cached_type = uif;
    chain_head->cached_uif_index = uif_index;
    chain_head->valid_for_float = uifset_valid_for_float(r, chain_head);

    if(uif_index >= 0)
      chain_head->name = _str_uif_types[uif_index].name;

    return true;
  }

  ast_error(opt->check.errors, literal, "Multiple possible types for literal");
  return false;
}


// Assign a UIF type from the given target type to the given AST. When
// `sibling_fallback` is non-NULL and `target_type` gives no type for the
// literal, checks each fallback in order. Stops at the first type that ponyc
// can't decide on, which can be `target_type`. The error is about that type, or
// about `target_type` if there is none.
static bool uif_type_from_chain(pass_opt_t* opt, ast_t* literal,
  ast_t* target_type, lit_chain_t* chain, bool require_float,
  bool report_errors, const lit_fallback_t* sibling_fallback)
{
  pony_assert(literal != NULL);

  lit_chain_t* chain_head = chain_base(chain);

  if(chain_head->cached_type == NULL)
  {
    if(sibling_fallback != NULL)
    {
      errors_t* saved_errors = opt->check.errors;
      opt->check.errors = errors_alloc();

      // The type that the error is about, and its place in the chain.
      ast_t* error_type = target_type;
      const lit_chain_t* error_at = chain_head;
      bool undecided;
      bool ok = uif_type(opt, literal, target_type, chain_head, chain_head,
        false, &undecided);

      ast_t* too_large = NULL;
      ast_t* undecided_control = NULL;

      for(const lit_fallback_t* fb = sibling_fallback;
        !ok && !undecided && (fb != NULL); fb = fb->next)
      {
        chain_clear_cache(chain_head);

        if(fb->too_large)
        {
          too_large = fb->control;
          break;
        }

        ok = uif_type(opt, literal, fb->type, chain_head, fb->at, false,
          &undecided) && takes_fallback(fb, chain->group, require_float,
            chain_head->valid_for_float);

        if(undecided)
        {
          error_type = fb->type;
          error_at = fb->at;
          undecided_control = fb->control;
        }
      }

      errors_free(opt->check.errors);
      opt->check.errors = saved_errors;

      if(!ok)
      {
        chain_clear_cache(chain_head);

        chain_head->siblings_of = undecided_control;

        if(report_errors && ((too_large == NULL) ||
          !control_value_too_large(opt, too_large, true)))
          uif_type(opt, literal, error_type, chain_head, error_at, true, NULL);

        return false;
      }
    }
    else
    {
      // This is the first time we've needed this type, find it
      if(!uif_type(opt, literal, target_type, chain_head, chain_head,
        report_errors, NULL))
        return false;
    }
  }

  if(require_float && !chain_head->valid_for_float)
  {
    if(report_errors)
      ast_error(opt->check.errors, literal, "Inferred possibly integer type %s for float literal",
        chain_head->name);

    return false;
  }

  if(ast_id(literal) == TK_INT && chain_head->cached_uif_index >= 0)
  {
    // Check for literals that are outside the range of their type.
    // Note we don't check for types bound to type parameters.
    if(!int_literal_in_range(literal, chain_head->cached_uif_index))
    {
      // Illegal value.
      ast_error(opt->check.errors, literal,
        "Literal value is out of range for type (%s)", chain_head->name);
      return false;
    }
  }

  ast_settype(literal, chain_head->cached_type);
  return true;
}


// Coerce a literal group (tuple or array) to be the specified target type
static bool coerce_group(ast_t** astp, ast_t* target_type, lit_chain_t* chain,
  size_t cardinality, pass_opt_t* options, bool report_errors,
  bool narrow_iftype, const lit_fallback_t* sibling_fallback)
{
  pony_assert(astp != NULL);
  ast_t* literal_expr = *astp;
  pony_assert(literal_expr != NULL);
  pony_assert(ast_id(literal_expr) == TK_TUPLE || ast_id(literal_expr) == TK_ARRAY);
  pony_assert(chain != NULL);
  pony_assert(cardinality != CHAIN_CARD_BASE);

  size_t i = 0;
  lit_chain_t link;
  bool ok = true;

  chain_add(chain, &link, cardinality);

  if(ast_id(literal_expr) == TK_ARRAY)
  {
    // The first child of an array AST is the forced type, the second child is
    // the sequence of elements.
    literal_expr = ast_childidx(literal_expr, 1);
  }

  // Process each group element separately
  for(ast_t* p = ast_child(literal_expr); p != NULL; p = ast_sibling(p))
  {
    ast_t* p_type = ast_type(p);

    if(is_typecheck_error(p_type))
    {
      ok = false;
      break;
    }

    if(is_type_literal(p_type))
    {
      // This element is a literal
      if(cardinality != CHAIN_CARD_ARRAY)
      {
        chain_clear_cache(&link);
        link.index = i;
      }

      if(!coerce_literal_to_type(&p, target_type, &link, options,
        report_errors, narrow_iftype, sibling_fallback))
      {
        ok = false;
        break;
      }
    }

    i++;
  }

  chain_remove(chain);
  return ok;
}


// Returns a copy of `target_type` narrowed by any iftype then-branches between
// `branch` and `stop`, or `target_type` unchanged when no narrowing applies.
// Free the result with ast_free_unattached when it differs from `target_type`.
static ast_t* narrow_branch_target(ast_t* target_type, ast_t* branch,
  ast_t* stop, bool narrow_iftype)
{
  if(!narrow_iftype || (target_type == NULL) ||
    (typeparam_then_iftype(branch, stop) == NULL))
    return target_type;

  ast_t* narrowed = ast_dup(target_type);
  control_narrow_by_enclosing_iftypes(narrowed, branch, stop);
  return narrowed;
}


// Coerce the literal branches of a control block to be the specified target
// type. `block_fallback` has the types to try after that.
static bool coerce_branches(ast_t** astp, ast_t* target_type,
  lit_chain_t* chain, pass_opt_t* opt, bool report_errors, bool narrow_iftype,
  const lit_fallback_t* block_fallback)
{
  pony_assert(astp != NULL);
  ast_t* literal_expr = *astp;
  pony_assert(literal_expr != NULL);

  ast_t* lit_type = ast_type(literal_expr);
  pony_assert(lit_type != NULL);
  pony_assert(ast_id(lit_type) == TK_LITERAL);
  ast_t* orig_siblings = ast_type(lit_type);
  ast_t* block_type = orig_siblings;

  if(!report_errors && (orig_siblings != NULL) &&
    !control_type_members_ok(opt, literal_expr, orig_siblings, false))
    return false;

  bool used_declared = false;

  for(ast_t* p = ast_child(lit_type); p != NULL; p = ast_sibling(p))
  {
    pony_assert(ast_id(p) == TK_LITERALBRANCH);
    ast_t* branch = (ast_t*)ast_data(p);
    pony_assert(branch != NULL);

    ast_t* branch_target = narrow_branch_target(target_type, branch,
      literal_expr, narrow_iftype);
    bool narrowed = (branch_target != target_type);

    if(narrowed || (block_fallback != NULL))
      chain_clear_cache(chain);

    bool coerced = coerce_literal_to_type(&branch, branch_target, chain, opt,
      report_errors, narrow_iftype, block_fallback);

    if(narrowed || (block_fallback != NULL))
      chain_clear_cache(chain);

    if(narrowed)
      ast_free_unattached(branch_target);

    // The branch had no type to alias before its literals got theirs.
    if(!coerced || !alias_if_code_follows(opt, branch))
    {
      ast_free_unattached(block_type);
      return false;
    }

    ast_t* prev_block = block_type;
    ast_t* branch_type = ast_type(branch);

    // A branch's value can leave the then branches of iftypes on its way to
    // the control structure, so its type is written without their
    // narrowings.
    branch_type = iftype_write_leaving(opt, branch_type, branch, literal_expr,
      branch, literal_expr, true, report_errors, &used_declared);

    if(branch_type == NULL)
    {
      ast_free_unattached(block_type);
      return false;
    }

    block_type = type_union_gather(opt, prev_block, branch_type);

    // type_union_gather may return prev_block, branch_type, or a
    // freshly-built tree. Free any input it did not return as-is:
    // ast_free_unattached is a no-op on aliases (still parented) and on NULL,
    // so no ownership tracking is needed.
    if(block_type != prev_block)
      ast_free_unattached(prev_block);
    if(block_type != branch_type)
      ast_free_unattached(branch_type);
  }

  // An elseif is complete when the whole chain is.
  if(!control_is_elseif(literal_expr))
    block_type = type_union_complete(opt, block_type);

  if(is_typecheck_error(block_type))
    return false;

  // Coercion adds the literal branches' types after expr_node checked the
  // control expression's type, so the new type is checked here.
  if(!control_type_members_ok(opt, literal_expr, block_type, false))
  {
    if(!report_errors)
    {
      ast_free_unattached(block_type);
      return false;
    }

    if(ast_id(literal_expr) == TK_IFTYPE_SET)
    {
      if(ast_parent(block_type) != NULL)
        block_type = ast_dup(block_type);

      ast_settype(literal_expr, block_type);

      if(!control_value_type_ok(opt, literal_expr))
      {
        ast_settype(literal_expr, ast_from(literal_expr, TK_ERRORTYPE));
        return false;
      }

      return true;
    }

    control_type_members_ok(opt, literal_expr, block_type, true);
    ast_free_unattached(block_type);
    return false;
  }

  // block_type may be a sub-tree of the current type of literal_expr.
  // This means we must copy it before setting it as the type since ast_settype
  // will first free the existing type of literal_expr, which may include
  // block_type.
  if(ast_parent(block_type) != NULL)
    block_type = ast_dup(block_type);

  ast_settype(literal_expr, block_type);

  // control_value_type_ok doesn't check this while the type still has literals,
  // because the type that they get can change the answer.
  if(report_errors && !control_union_decided(opt, literal_expr))
  {
    ast_settype(literal_expr, ast_from(literal_expr, TK_ERRORTYPE));
    return false;
  }

  if(used_declared)
    iftype_mark_declared_target(literal_expr);

  return true;
}


// Sets `fallback` to the type that literals in the control expression `control`
// can take from its other branches if the expected type gives them none. An
// iftype has one only if its value is the `whole` value that the expected type
// is for, so not in a tuple or an array. An elseif is part of the expression
// that has the type. `pattern` is as for control_sibling_types. Returns
// false if there is no such type. The caller frees `fallback->type` with
// ast_free_unattached. It's NULL if this returns false or if the type is too
// large.
static bool fallback_init(pass_opt_t* opt, ast_t* control, bool whole,
  ast_t* pattern, lit_fallback_t* fallback)
{
  ast_t* type = ast_type(control);
  bool is_iftype = ast_id(control) == TK_IFTYPE_SET;
  fallback->type = NULL;

  if(!is_type_literal(type) || control_is_elseif(control) ||
    (is_iftype ? !whole : (ast_type(type) == NULL)))
    return false;

  // This has to run before the coercion, which gives some branches a type.
  fallback->control = control;
  fallback->is_iftype = is_iftype;
  fallback->too_large = control_value_too_large(opt, control, false);

  if(!fallback->too_large)
    fallback->type = control_sibling_types(opt, control, pattern);

  return fallback->too_large || (fallback->type != NULL);
}


// Coerce a literal control block to be the specified target type
static bool coerce_control_block(ast_t** astp, ast_t* target_type,
  lit_chain_t* chain, pass_opt_t* opt, bool report_errors, bool narrow_iftype,
  const lit_fallback_t* sibling_fallback)
{
  // Order fallbacks innermost-first: the narrowed target, inner siblings,
  // then outer siblings. lit_siblings_add does this for a check that doesn't
  // change the AST.
  lit_fallback_t local_fallback = {NULL, NULL, false, false, chain, NULL,
    sibling_fallback};

  // A branch with a literal that has no type yet gives no types. So either all
  // the literals in an iftype get a type from other branches, or none does.
  if(!report_errors && (ast_id(*astp) == TK_IFTYPE_SET) &&
    !iftype_is_elseif(*astp) &&
    !literal_can_coerce(*astp, target_type, chain, opt, narrow_iftype, false,
      NULL, NULL, NULL))
    return false;

  // Without report_errors, an expected type comes later, and that goes first.
  bool whole = chain->cardinality == CHAIN_CARD_BASE;
  bool has_fallback = report_errors && fallback_init(opt, *astp, whole,
    whole ? chain->pattern : NULL, &local_fallback);

  bool ok = coerce_branches(astp, target_type, chain, opt, report_errors,
    narrow_iftype, has_fallback ? &local_fallback : sibling_fallback);
  ast_free_unattached(local_fallback.type);
  return ok;
}


// The type that an operator on literals gives, and that its argument needs, for
// a receiver of type `type`. A number is a val, and a `recover` around the
// receiver can give it another capability. This isn't the type of the method's
// parameter: a signed number is shifted by an unsigned one, but the literals
// all get one type. The caller owns the type.
static ast_t* number_type(ast_t* type)
{
  pony_assert((ast_id(type) == TK_NOMINAL) ||
    (ast_id(type) == TK_TYPEPARAMREF));

  ast_t* number = ast_dup(type);
  type_clear_changes(number);
  type_replace_cap_eph(number, TK_VAL, TK_NONE);
  return number;
}


// Whether `type` is a number type that literals can get: one of the numeric
// primitives, or a type parameter that can only be one of them.
static bool is_literal_number_type(pass_opt_t* opt, ast_t* type)
{
  if(ast_id(type) == TK_NOMINAL)
    return is_integer(type) || is_float(type);

  if(ast_id(type) != TK_TYPEPARAMREF)
    return false;

  lit_chain_t chain;
  chain_init_head(&chain);
  int set = uifset(opt, type, &chain);
  chain_clear_cache(&chain);
  return set > UIF_NO_TYPES;
}


// Whether `ast` is an operand of an operator on literals.
static bool is_literal_operand(ast_t* ast)
{
  ast_t* parent = ast_parent(ast);

  while((parent != NULL) && (ast_id(parent) == TK_SEQ))
    parent = ast_parent(parent);

  if(parent == NULL)
    return false;

  ast_t* type = ast_type((ast_id(parent) == TK_POSITIONALARGS) ?
    ast_parent(parent) : parent);

  if(type == NULL)
    return false;

  return (ast_id(parent) == TK_POSITIONALARGS) ?
    (ast_id(type) == TK_LITERAL) : (ast_id(type) == TK_OPERATORLITERAL);
}

// Coerce a literal expression to given tuple or non-tuple types
static bool coerce_literal_to_type(ast_t** astp, ast_t* target_type,
  lit_chain_t* chain, pass_opt_t* opt, bool report_errors, bool narrow_iftype,
  const lit_fallback_t* sibling_fallback)
{
  pony_assert(astp != NULL);
  ast_t* literal_expr = *astp;
  pony_assert(literal_expr != NULL);

  ast_t* lit_type = ast_type(literal_expr);

  if(lit_type == NULL ||
    (ast_id(lit_type) != TK_LITERAL && ast_id(lit_type) != TK_OPERATORLITERAL))
  {
    // Not a literal
    return true;
  }

  if(ast_id(literal_expr) == TK_SEQ)
  {
    // Only coerce the last expression in the sequence
    ast_t* last = ast_childlast(literal_expr);

    if(!coerce_literal_to_type(&last, target_type, chain, opt,
      report_errors, narrow_iftype, sibling_fallback))
      return false;

    ast_settype(literal_expr, ast_type(last));
    return true;
  }

  if(ast_child(lit_type) != NULL)
  {
    // Control block literal
    return coerce_control_block(astp, target_type, chain, opt,
      report_errors, narrow_iftype, sibling_fallback);
  }

  if(group_start(chain, literal_expr))
  {
    bool ok = coerce_literal_to_type(astp, target_type, chain, opt,
      report_errors, narrow_iftype, sibling_fallback);
    group_end(chain);
    return ok;
  }

  switch(ast_id(literal_expr))
  {
    case TK_TUPLE:  // Tuple literal
    {
      size_t cardinality = ast_childcount(literal_expr);

      // The expected type can still give the literals a type later, but an
      // element that already has one keeps it. So either every element gets a
      // type here or none does. The check of a tuple includes the tuples that
      // are its elements.
      if(!report_errors && ((chain->cardinality == CHAIN_CARD_BASE) ||
        (chain->cardinality == CHAIN_CARD_ARRAY)) &&
        !literal_can_coerce(literal_expr, target_type, chain, opt,
          narrow_iftype, false, NULL, NULL, NULL))
        return false;

      if(!coerce_group(astp, target_type, chain, cardinality, opt,
        report_errors, narrow_iftype, sibling_fallback))
        return false;

      break;
    }

    case TK_INT:
      return uif_type_from_chain(opt, literal_expr, target_type, chain,
        false, report_errors, sibling_fallback);

    case TK_FLOAT:
      return uif_type_from_chain(opt, literal_expr, target_type, chain,
        true, report_errors, sibling_fallback);

    case TK_ARRAY:
      if(!coerce_group(astp, target_type, chain, CHAIN_CARD_ARRAY, opt,
        report_errors, narrow_iftype, sibling_fallback))
        return false;

      break;

    case TK_CALL:
    {
      AST_GET_CHILDREN(literal_expr, receiver, positional, named, question);
      ast_t* arg = ast_child(positional);

      // The expected type can still give the literals a type later, but an
      // operand that already has one keeps it. So either every operand gets a
      // type here or none does. The check of the outermost operator includes
      // the operators in its operands.
      if(!report_errors && !is_literal_operand(literal_expr) &&
        !literal_can_coerce(literal_expr, target_type, chain, opt,
          narrow_iftype, false, NULL, NULL, NULL))
        return false;

      if(!coerce_literal_to_type(&receiver, target_type, chain, opt,
        report_errors, narrow_iftype, sibling_fallback))
        return false;

      if(is_typecheck_error(ast_type(receiver)))
        return false;

      ast_t* receiver_type = ast_type(ast_child(receiver));

      // The receiver isn't always a number. An iftype can have branches of
      // different types, and a `recover` can have a value of another type with
      // the same method in it. Then this is a call like any other, and a
      // literal argument gets its type from the parameter.
      if(!is_literal_number_type(opt, receiver_type))
        break;

      if(arg != NULL &&
        !coerce_literal_to_type(&arg, target_type, chain, opt,
        report_errors, narrow_iftype, sibling_fallback))
        return false;

      // Nothing else checks this call. The receiver can be a `tag`.
      if(!check_method_ref_receiver(opt, literal_expr, receiver))
        return false;

      ast_t* operand_type = number_type(receiver_type);

      if((arg != NULL) && !is_typecheck_error(ast_type(arg)))
      {
        errorframe_t info = NULL;

        // The argument can be an array, or a `recover` with another type or
        // capability. The branches of an iftype can fit when its type doesn't.
        if(!is_subtype(ast_type(arg), operand_type, &info, opt) &&
          !control_retype_to_fit(opt, arg, operand_type, CONTROL_FIT_NORMAL,
            &info))
        {
          errorframe_t frame = NULL;
          ast_error_frame(&frame, arg, "argument not assignable to parameter");
          ast_error_frame(&frame, arg, "argument type is %s",
            ast_print_type(ast_type(arg), opt->strtab));
          ast_error_frame(&frame, receiver,
            "the literals in this operator have the type %s",
            ast_print_type(operand_type, opt->strtab));
          suggest_consume(opt, arg, operand_type, &info);
          errorframe_append(&frame, &info);
          errorframe_report(&frame, opt->check.errors);
          ast_free_unattached(operand_type);
          return false;
        }
      }

      ast_settype(literal_expr, operand_type);
      return true;
    }

    case TK_TILDE:
    case TK_CHAIN:
    case TK_DOT:
    {
      // Get real receiver
      ast_t* receiver = ast_child(literal_expr);
      if(!coerce_literal_to_type(&receiver, target_type, chain, opt,
        report_errors, narrow_iftype, sibling_fallback))
        return false;

      break;
    }

    case TK_RECOVER:
    {
      ast_t* expr = ast_childidx(literal_expr, 1);
      bool pop = frame_push(&opt->check, literal_expr);
      bool ok = coerce_literal_to_type(&expr, target_type, chain, opt,
        report_errors, narrow_iftype, sibling_fallback);
      if(pop)
        frame_pop(&opt->check);
      if(!ok)
        return false;

      break;
    }

    default:
      ast_error(opt->check.errors, literal_expr, "Internal error, coerce_literal_to_type node %s",
        ast_get_print(literal_expr));
      pony_assert(0);
      return false;
  }


  // Need to reprocess node now all the literals have types
  ast_settype(literal_expr, NULL);
  return (pass_expr(astp, opt) == AST_OK);
}


// Whether `expr` or any literal subexpression inside it lies in an `iftype`
// `then` branch below `outer_stop`.
static bool expr_crosses_iftype(ast_t* expr, ast_t* outer_stop)
{
  if(typeparam_then_iftype(expr, outer_stop) != NULL)
    return true;

  ast_t* lit_type = ast_type(expr);

  if((lit_type == NULL) || ((ast_id(lit_type) != TK_LITERAL) &&
    (ast_id(lit_type) != TK_OPERATORLITERAL)))
    return false;

  if(ast_id(expr) == TK_SEQ)
    return expr_crosses_iftype(ast_childlast(expr), outer_stop);

  if(ast_child(lit_type) != NULL)
  {
    for(ast_t* p = ast_child(lit_type); p != NULL; p = ast_sibling(p))
    {
      if(expr_crosses_iftype((ast_t*)ast_data(p), outer_stop))
        return true;
    }

    return false;
  }

  switch(ast_id(expr))
  {
    case TK_TUPLE:
      for(ast_t* p = ast_child(expr); p != NULL; p = ast_sibling(p))
      {
        if(expr_crosses_iftype(p, outer_stop))
          return true;
      }
      return false;

    case TK_ARRAY:
      for(ast_t* p = ast_child(ast_childidx(expr, 1)); p != NULL;
        p = ast_sibling(p))
      {
        if(expr_crosses_iftype(p, outer_stop))
          return true;
      }
      return false;

    case TK_CALL:
    {
      ast_t* arg = ast_child(ast_childidx(expr, 1));
      return expr_crosses_iftype(ast_child(expr), outer_stop) ||
        ((arg != NULL) && expr_crosses_iftype(arg, outer_stop));
    }

    case TK_TILDE:
    case TK_CHAIN:
    case TK_DOT:
      return expr_crosses_iftype(ast_child(expr), outer_stop);

    case TK_RECOVER:
      return expr_crosses_iftype(ast_childidx(expr, 1), outer_stop);

    default:
      return false;
  }
}

// When `outer_stop` is non-NULL, rewrites `type` leaving enclosing `iftype`
// `then` branches below `outer_stop` without declared-target fallback;
// otherwise copies `type`. Stores the result in `*out_outside`.
static bool write_leaving_ok(pass_opt_t* opt, ast_t* type, ast_t* expr,
  ast_t* outer_stop, ast_t** out_outside)
{
  ast_t* outside = (outer_stop != NULL) ?
    iftype_write_leaving(opt, type, expr, outer_stop, expr, outer_stop,
      false, false, NULL) :
    ast_dup(type);

  if((outside == NULL) || is_typecheck_error(outside))
  {
    ast_free_unattached(outside);
    return false;
  }

  *out_outside = outside;
  return true;
}

// uifset for a literal at `chain` in the expression at `place` in a value. The
// part of that value at `type_place` has the type `type`.
static int uifset_at(pass_opt_t* opt, ast_t* type,
  const lit_place_t* type_place, const lit_place_t* place, lit_chain_t* chain)
{
  if(place == type_place)
    return uifset(opt, type, chain);

  lit_chain_t link;
  memset(&link, 0, sizeof(lit_chain_t));
  link.cardinality = place->count;
  link.index = place->index;
  link.next = chain;
  return uifset_at(opt, type, type_place, place->outer, &link);
}

const lit_siblings_t* lit_siblings_add(ast_t* control,
  const lit_siblings_t* siblings, struct lit_chain_t* at,
  lit_fallback_t* fallback, lit_siblings_t* added, pass_opt_t* opt)
{
  fallback->type = NULL;

  if((siblings == NULL) || !fallback_init(opt, control,
    (siblings->place == NULL) &&
    ((at == NULL) || (at->cardinality == CHAIN_CARD_BASE)), NULL, fallback))
    return siblings;

  fallback->at = at;
  fallback->place = siblings->place;
  fallback->next = siblings->fallback;
  added->fallback = fallback;
  added->place = siblings->place;
  added->whole = siblings->whole;
  added->any_value = siblings->any_value;
  return added;
}

// The result of uifset for `literal`, whose value is at `chain`. `target_type`
// is NULL if there is no expected type. If it gives no type, tries the
// fallbacks in `siblings`, but none after a type that ponyc can't decide on. A
// result from a fallback that the literal doesn't take is left out
// (takes_fallback).
static int uifset_with_fallbacks(pass_opt_t* opt, ast_t* literal,
  ast_t* target_type, lit_chain_t* chain, const lit_siblings_t* siblings)
{
  lit_chain_t* head = chain_base(chain);
  head->formal = NULL;
  int r = (target_type != NULL) ? uifset_for_literal(
    uifset(opt, target_type, head->next), literal, head) : UIF_NO_TYPES;

  if(siblings == NULL)
    return r;

  for(const lit_fallback_t* fb = siblings->fallback;
    !uifset_gives_type(r) && !uifset_is_undecided(r) && (fb != NULL);
    fb = fb->next)
  {
    head->formal = NULL;

    if(fb->too_large)
      return UIF_NO_TYPES;

    r = uifset_for_literal(uifset_at(opt, fb->type, fb->place, siblings->place,
      (fb->at != NULL) ? fb->at->next : head->next), literal, head);

    if(uifset_gives_type(r) && !takes_fallback(fb, chain->group,
      ast_id(literal) == TK_FLOAT, uifset_valid_for_float(r, head)))
      r = UIF_NO_TYPES;
  }

  return r;
}

// literal_can_coerce for the branches of the control block `literal_expr`,
// which has the literal type `lit_type`.
static bool branches_can_coerce(ast_t* literal_expr, ast_t* lit_type,
  ast_t* target_type, lit_chain_t* chain, pass_opt_t* opt, bool narrow_iftype,
  bool check_unify, ast_t* outer_stop, const lit_siblings_t* siblings,
  ast_t** out_outside)
{
  ast_t* block_outside = NULL;

  if(ast_type(lit_type) != NULL)
  {
    if(check_unify &&
      (!control_type_members_ok(opt, literal_expr, ast_type(lit_type), false)
      || (is_result_needed(literal_expr, opt) &&
        (type_union_member(ast_type(lit_type), opt) != UNION_MEMBER_OK))))
      return false;

    if((out_outside != NULL) &&
      !write_leaving_ok(opt, ast_type(lit_type), literal_expr, outer_stop,
        &block_outside))
      return false;
  }

  for(ast_t* p = ast_child(lit_type); p != NULL; p = ast_sibling(p))
  {
    ast_t* branch = (ast_t*)ast_data(p);
    ast_t* branch_target = narrow_branch_target(target_type, branch,
      literal_expr, narrow_iftype);
    ast_t* branch_outside = NULL;
    bool need_branch_leaving = check_unify &&
      (typeparam_then_iftype(branch, literal_expr) != NULL);
    bool need_branch = (out_outside != NULL) || need_branch_leaving;

    bool ok = literal_can_coerce(branch, branch_target, chain, opt,
      narrow_iftype, check_unify, outer_stop, siblings,
      need_branch ? &branch_outside : NULL);

    if(branch_target != target_type)
      ast_free_unattached(branch_target);

    if(!ok)
    {
      ast_free_unattached(branch_outside);
      ast_free_unattached(block_outside);
      return false;
    }

    if(need_branch_leaving)
    {
      ast_t* written = iftype_write_leaving(opt, branch_outside, branch,
        literal_expr, branch, literal_expr, true, false, NULL);
      ast_free_unattached(branch_outside);
      branch_outside = written;

      if((branch_outside == NULL) || is_typecheck_error(branch_outside))
      {
        ast_free_unattached(branch_outside);
        ast_free_unattached(block_outside);
        return false;
      }
    }

    if(out_outside != NULL)
    {
      block_outside = type_union_owned(opt, block_outside, branch_outside);

      if((block_outside == NULL) || is_typecheck_error(block_outside))
      {
        ast_free_unattached(block_outside);
        return false;
      }
    }
    else
    {
      ast_free_unattached(branch_outside);
    }
  }

  if(out_outside != NULL)
  {
    if(!control_type_members_ok(opt, literal_expr, block_outside, false))
    {
      ast_free_unattached(block_outside);
      return false;
    }

    *out_outside = block_outside;
  }

  return true;
}

// Whether coerce_literal_to_type can give the literals in the expression a type
// from the target type without changing the AST. When `check_unify` is true
// (requires `outer_stop == NULL`), also checks integer literal bounds,
// operator lookup and joined-type rules, control-type members, recover blocks,
// and iftype-leaving branch types (returning false on array literals). When
// `out_outside` is non-NULL, builds the expression's type into `*out_outside`
// (rewritten outside any `iftype` `then` branches below `outer_stop` when
// `outer_stop` is non-NULL; returning false on array literals, because Array
// is invariant). When `siblings` is non-NULL, a literal that gets no type from
// the target type can get one from there, as in coerce_control_block. Then it
// has to be in the range of that type, and the type needs the operators,
// unless `siblings->any_value` is set.
static bool literal_can_coerce(ast_t* literal_expr, ast_t* target_type,
  lit_chain_t* chain, pass_opt_t* opt, bool narrow_iftype, bool check_unify,
  ast_t* outer_stop, const lit_siblings_t* siblings, ast_t** out_outside)
{
  pony_assert(!check_unify || (outer_stop == NULL));
  ast_t* lit_type = ast_type(literal_expr);

  if((lit_type == NULL) || ((ast_id(lit_type) != TK_LITERAL) &&
    (ast_id(lit_type) != TK_OPERATORLITERAL)))
  {
    if(is_typecheck_error(lit_type))
      return !check_unify && (out_outside == NULL);

    if(out_outside != NULL)
      return write_leaving_ok(opt, lit_type, literal_expr, outer_stop,
        out_outside);

    return true;
  }

  if(ast_id(literal_expr) == TK_SEQ)
    return literal_can_coerce(ast_childlast(literal_expr), target_type, chain,
      opt, narrow_iftype, check_unify, outer_stop, siblings, out_outside);

  // Control block literal
  if(ast_child(lit_type) != NULL)
  {
    lit_fallback_t fallback;
    lit_siblings_t with_fallback;
    siblings = lit_siblings_add(literal_expr, siblings, chain, &fallback,
      &with_fallback, opt);
    bool ok = branches_can_coerce(literal_expr, lit_type, target_type, chain,
      opt, narrow_iftype, check_unify, outer_stop, siblings, out_outside);
    ast_free_unattached(fallback.type);
    return ok;
  }

  if(group_start(chain, literal_expr))
  {
    bool ok = literal_can_coerce(literal_expr, target_type, chain, opt,
      narrow_iftype, check_unify, outer_stop, siblings, out_outside);
    group_end(chain);
    return ok;
  }

  switch(ast_id(literal_expr))
  {
    case TK_TUPLE:
    {
      lit_chain_t link;
      chain_add(chain, &link, ast_childcount(literal_expr));
      ast_t* tuple_outside = (out_outside != NULL) ?
        ast_from(literal_expr, TK_TUPLETYPE) : NULL;
      bool r = true;

      for(ast_t* p = ast_child(literal_expr); r && (p != NULL);
        p = ast_sibling(p), link.index++)
      {
        ast_t* elem_outside = NULL;
        r = literal_can_coerce(p, target_type, &link, opt, narrow_iftype,
          check_unify, outer_stop, siblings,
          (out_outside != NULL) ? &elem_outside : NULL);

        if(r && (out_outside != NULL))
        {
          if(ast_parent(elem_outside) != NULL)
            elem_outside = ast_dup(elem_outside);

          ast_append(tuple_outside, elem_outside);
        }
      }

      chain_remove(chain);

      if(r && (out_outside != NULL))
        *out_outside = tuple_outside;
      else
        ast_free_unattached(tuple_outside);

      return r;
    }

    case TK_ARRAY:
    {
      if(check_unify || (out_outside != NULL))
        return false;

      lit_chain_t link;
      chain_add(chain, &link, CHAIN_CARD_ARRAY);
      bool r = true;

      for(ast_t* p = ast_child(ast_childidx(literal_expr, 1)); r && (p != NULL);
        p = ast_sibling(p))
        r = literal_can_coerce(p, target_type, &link, opt, narrow_iftype,
          check_unify, outer_stop, siblings, NULL);

      chain_remove(chain);
      return r;
    }

    case TK_INT:
    case TK_FLOAT:
    {
      int r = uifset_with_fallbacks(opt, literal_expr, target_type, chain,
        NULL);
      bool check_range = check_unify;

      if((siblings != NULL) && !uifset_gives_type(r))
      {
        // Coercion reports an error for a literal that is out of range for a
        // sibling's type.
        check_range = check_range || !siblings->any_value;
        r = uifset_with_fallbacks(opt, literal_expr, target_type, chain,
          siblings);
      }

      if(uifset_is_undecided(r))
      {
        lit_chain_t* head = chain_base(chain);
        head->undecided = true;

        if(head->skip_undecided)
          return true;
      }

      if(!uifset_gives_type(r))
        return false;

      if((ast_id(literal_expr) == TK_FLOAT) && ((r & UIF_INT_MASK) != 0))
        return false;

      if(check_range && (ast_id(literal_expr) == TK_INT) &&
        ((r & UIF_CONSTRAINED) == 0) &&
        !int_literal_in_range(literal_expr, uif_single_index(r)))
        return false;

      if(out_outside != NULL)
      {
        ast_t* inferred_type = build_uif_type(opt, literal_expr, r,
          chain_base(chain)->formal, NULL);

        if((inferred_type == NULL) || is_typecheck_error(inferred_type))
        {
          ast_free_unattached(inferred_type);
          return false;
        }

        if((r & UIF_CONSTRAINED) != 0)
        {
          bool ok = write_leaving_ok(opt, inferred_type, literal_expr,
            outer_stop, out_outside);
          ast_free_unattached(inferred_type);
          return ok;
        }

        *out_outside = inferred_type;
      }

      return true;
    }

    case TK_CALL:
    {
      ast_t* recv = ast_child(literal_expr);
      ast_t* arg = ast_child(ast_childidx(literal_expr, 1));
      ast_t* recv_outside = NULL;
      ast_t* arg_outside = NULL;

      if(!literal_can_coerce(recv, target_type, chain, opt, narrow_iftype,
        check_unify, outer_stop, siblings,
        (out_outside != NULL) ? &recv_outside : NULL))
        return false;

      if((arg != NULL) && !literal_can_coerce(arg, target_type, chain, opt,
        narrow_iftype, check_unify, outer_stop, siblings,
        (out_outside != NULL) ? &arg_outside : NULL))
      {
        ast_free_unattached(recv_outside);
        return false;
      }

      if(out_outside != NULL)
      {
        ast_t* outside = NULL;

        // An operator on a number gives the number as a val.
        if((recv_outside != NULL) && is_literal_number_type(opt, recv_outside))
        {
          outside = number_type(recv_outside);

          // Keep plain is_subtype here: literal_can_coerce also serves
          // call-site type-argument inference (literal_fits_type_impl).
          if((arg_outside != NULL) &&
            !is_subtype(arg_outside, outside, NULL, opt))
          {
            ast_free_unattached(outside);
            outside = NULL;
          }
        }

        if(outside != NULL)
        {
          ast_free_unattached(recv_outside);
          ast_free_unattached(arg_outside);
        } else {
          outside = (arg != NULL) ?
            type_union_owned(opt, recv_outside, arg_outside) : recv_outside;
        }

        if((outside == NULL) || is_typecheck_error(outside))
        {
          ast_free_unattached(outside);
          return false;
        }

        *out_outside = outside;
      }

      return true;
    }

    case TK_TILDE:
    case TK_CHAIN:
    case TK_DOT:
    {
      // The numeric types that a literal can get from the siblings don't all
      // have the same operators.
      bool check_op = (check_unify ||
        ((siblings != NULL) && !siblings->any_value)) &&
        (ast_id(lit_type) == TK_OPERATORLITERAL);
      bool need_recv = (out_outside != NULL) || check_op;
      ast_t* recv_outside = NULL;

      if(!literal_can_coerce(ast_child(literal_expr), target_type, chain, opt,
        narrow_iftype, check_unify, outer_stop, siblings,
        need_recv ? &recv_outside : NULL))
        return false;

      if(check_op)
      {
        bool ok = false;

        if((recv_outside != NULL) && !is_typecheck_error(recv_outside) &&
          (ast_id(recv_outside) != TK_TUPLETYPE))
        {
          deferred_reification_t* find = lookup_call_skip_defaults(opt,
            literal_expr, recv_outside,
            ast_name(ast_childidx(literal_expr, 1)), NULL, false, false);
          ok = (find != NULL) && (ast_id(find->ast) == TK_FUN) &&
            check_joined_types(opt, literal_expr, recv_outside, find, false);
          deferred_reify_free(find);
        }

        if(!ok)
        {
          ast_free_unattached(recv_outside);
          return false;
        }
      }

      if(out_outside != NULL)
        *out_outside = recv_outside;
      else
        ast_free_unattached(recv_outside);

      return true;
    }

    case TK_RECOVER:
    {
      ast_t* inner = ast_childidx(literal_expr, 1);
      ast_t* inner_outside = NULL;
      bool need_inner = (out_outside != NULL) || check_unify;

      if(!literal_can_coerce(inner, target_type, chain, opt, narrow_iftype,
        check_unify, outer_stop, siblings, need_inner ? &inner_outside : NULL))
        return false;

      if(need_inner)
      {
        ast_t* r_type = recover_type(inner_outside,
          ast_id(ast_child(literal_expr)), literal_expr, opt);

        if(r_type != inner_outside)
          ast_free_unattached(inner_outside);

        if((r_type == NULL) || is_typecheck_error(r_type))
        {
          ast_free_unattached(r_type);
          return false;
        }

        if(out_outside != NULL)
          *out_outside = r_type;
        else
          ast_free_unattached(r_type);
      }

      return true;
    }

    default:
      return out_outside == NULL;
  }
}

static guard_rel_t literal_fits_type_impl(ast_t* literal_expr,
  ast_t* target_type, pass_opt_t* opt, bool narrow_iftype, ast_t* outer_target,
  ast_t* outer_stop, const lit_siblings_t* siblings)
{
  lit_chain_t chain;
  chain_init_head(&chain);

  // A type from the siblings might not fit the target type, so check that too.
  bool needs_outside = (outer_target != NULL) && ((siblings != NULL) ||
    ((outer_stop != NULL) && expr_crosses_iftype(literal_expr, outer_stop)));
  ast_t* outside = NULL;

  // check_joined_types reports an error if an operator has methods that don't
  // combine.
  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  bool r = literal_can_coerce(literal_expr, target_type, &chain, opt,
    narrow_iftype, false, outer_stop, siblings,
    needs_outside ? &outside : NULL);

  // If ponyc can't tell whether one literal fits, another one can still be
  // known not to. Then the expression doesn't fit.
  bool undecided = chain.undecided;

  if(undecided)
  {
    chain_init_head(&chain);
    chain.skip_undecided = true;
    undecided = literal_can_coerce(literal_expr, target_type, &chain, opt,
      narrow_iftype, false, outer_stop, siblings, NULL);
  }

  if(r && needs_outside)
  {
    r = (outside != NULL) &&
      is_subtype_noting_guard(outside, outer_target, &undecided, opt);
    ast_free_unattached(outside);
  }

  errors_free(opt->check.errors);
  opt->check.errors = errors;
  return r ? GUARD_REL_YES :
    (undecided ? GUARD_REL_INDETERMINATE : GUARD_REL_NO);
}

guard_rel_t literal_fits_type_leaving(ast_t* literal_expr, ast_t* target_type,
  ast_t* outer_stop, const lit_siblings_t* siblings, pass_opt_t* opt)
{
  ast_t* narrowed = (outer_stop != NULL) ?
    narrow_branch_target(target_type, literal_expr, outer_stop, true) :
    target_type;
  bool whole = (siblings != NULL) && siblings->whole;
  guard_rel_t r = GUARD_REL_NO;

  if(!whole)
    r = literal_fits_type_impl(literal_expr, narrowed, opt, true, target_type,
      outer_stop, NULL);

  if((r != GUARD_REL_YES) && (siblings != NULL))
    r = guard_rel_or(r, literal_fits_type_impl(literal_expr, narrowed, opt,
      true, target_type, outer_stop, siblings));

  if(narrowed != target_type)
    ast_free_unattached(narrowed);

  return r;
}

// The types that the literals in `ast`, a control expression, can take from its
// other branches. NULL if there are none or if a branch has no value. The type
// of `ast` joins the types of the branches. That can hide a number type, or
// merge two of them in a tuple. So this has the type of each branch.
// `pattern` is as for control_sibling_types. The caller frees the result
// with ast_free_unattached.
static ast_t* sibling_type(ast_t* ast, pass_opt_t* opt, ast_t* pattern)
{
  pony_assert(is_type_literal(ast_type(ast)));
  ast_t* joined = ast_type(ast_type(ast));

  // If a branch may have no value, the value of `ast` can't be used. The caller
  // reports its literals as unused.
  if((joined == NULL) || may_have_no_value(joined))
    return NULL;

  // Only the type of a control expression joins other types.
  ast_t* control = control_of_value(ast, opt);
  pony_assert(control != NULL);
  return control_sibling_types(opt, control, pattern);
}

bool literal_unify_iftype(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast_id(ast) == TK_IFTYPE_SET);

  pony_assert(is_type_literal(ast_type(ast)));

  // The literals get their types only from the other branches.
  ast_t* no_type = ast_from(ast, TK_DONTCARETYPE);
  lit_siblings_t siblings = {NULL, NULL, false, false};
  lit_chain_t chain;
  chain_init_head(&chain);
  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  bool ok = literal_can_coerce(ast, no_type, &chain, opt, true, true, NULL,
    &siblings, NULL);
  errors_free(opt->check.errors);
  opt->check.errors = errors;
  chain_clear_cache(&chain);

  // The literals that stay without a type aren't an error yet.
  bool r = !ok || coerce_literal_to_type(&ast, no_type, &chain, opt, true,
    true, NULL);
  chain_clear_cache(&chain);
  ast_free_unattached(no_type);
  return r;
}

bool coerce_literals(ast_t** astp, ast_t* target_type, pass_opt_t* opt)
{
  pony_assert(astp != NULL);
  ast_t* literal_expr = *astp;
  pony_assert(literal_expr != NULL);

  if(ast_id(literal_expr) == TK_NONE)
    return true;

  ast_t* lit_type = ast_type(literal_expr);

  if(lit_type != NULL && ast_id(lit_type) != TK_LITERAL &&
    ast_id(lit_type) != TK_OPERATORLITERAL)
    return true;

  // Only an iftype that is the whole value gives each element of a pattern the
  // types from its branches.
  ast_t* pattern = ((target_type != NULL) &&
    has_undeclared_element(target_type) &&
    (iftype_of_value(literal_expr) != NULL)) ? target_type : NULL;

  if(((target_type == NULL) || !has_declared_part(target_type)) &&
    !unify(literal_expr, opt, pattern, true))
    return false;

  lit_chain_t chain;
  chain_init_head(&chain);
  chain.pattern = pattern;

  bool ok = coerce_literal_to_type(astp, target_type, &chain, opt, true,
    target_type != NULL, NULL);
  chain_clear_cache(&chain);
  return ok;
}


// Unify all the branches of the given AST to the same type. `pattern` is as
// for control_sibling_types.
static bool unify(ast_t* ast, pass_opt_t* opt, ast_t* pattern,
  bool report_errors)
{
  pony_assert(ast != NULL);
  ast_t* type = ast_type(ast);

  if(is_typecheck_error(type))
    return false;

  if(!is_type_literal(type)) // Not literal, nothing to unify
    return true;

  if((ast_type(type) != NULL) &&
    control_value_too_large(opt, ast, report_errors))
    return false;

  ast_t* siblings = sibling_type(ast, opt, pattern);

  if(siblings != NULL)
  {
    lit_chain_t chain;
    chain_init_head(&chain);
    chain.siblings_of = ast;
    chain.pattern = pattern;

    // Sibling types are branch value types, not an outer expected type, so
    // inner iftype narrowings do not apply.
    bool ok = coerce_literal_to_type(&ast, siblings, &chain, opt,
      report_errors, false, NULL);
    chain_clear_cache(&chain);
    ast_free_unattached(siblings);
    return ok;
  }

  // Still a pure literal
  return true;
}


bool coerce_literals_no_target(ast_t** astp, pass_opt_t* opt)
{
  if(!is_type_literal(ast_type(*astp)))
    return true;

  ast_t* siblings = sibling_type(*astp, opt, NULL);

  // A control expression in a branch adds the types of its own other branches.
  // The coercion comes next and reports the errors.
  lit_siblings_t no_others = {NULL, NULL, false, true};
  guard_rel_t fits = literal_fits_type_impl(*astp, siblings, opt, false, NULL,
    NULL, &no_others);
  ast_free_unattached(siblings);
  return (fits == GUARD_REL_NO) || coerce_literals(astp, NULL, opt);
}


void literal_report_no_type(ast_t* ast, const char* message, pass_opt_t* opt)
{
  size_t errors = errors_get_count(opt->check.errors);

  if(unify(ast, opt, NULL, true) ||
    (errors_get_count(opt->check.errors) == errors))
    ast_error(opt->check.errors, ast, "%s", message);
}


bool literal_member_access(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  pony_assert(ast_id(ast) == TK_DOT || ast_id(ast) == TK_TILDE ||
    ast_id(ast) == TK_CHAIN);

  AST_GET_CHILDREN(ast, receiver, name_node);

  if(!coerce_literals_no_target(&receiver, opt) ||
    !unify(receiver, opt, NULL, true))
    return false;

  ast_t* recv_type = ast_type(receiver);

  if(is_typecheck_error(recv_type))
    return false;

  if(ast_id(recv_type) != TK_LITERAL) // Literals resolved
    return true;

  // Receiver is a pure literal expression
  // Look up member name
  pony_assert(ast_id(name_node) == TK_ID);
  const char* name = ast_name(name_node);
  lit_op_info_t const* op = lookup_literal_op(name);

  if(op == NULL || ast_id(ast_parent(ast)) != TK_CALL)
  {
    ast_error(opt->check.errors, ast, "Cannot look up member %s on a literal", name);
    return false;
  }

  // This is a literal operator
  ast_t* op_type = ast_from(ast, TK_OPERATORLITERAL);
  ast_setdata(op_type, (void*)op);
  ast_settype(ast, op_type);
  return true;
}


bool literal_call(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  pony_assert(ast_id(ast) == TK_CALL);

  AST_GET_CHILDREN(ast, receiver, positional_args, named_args, question);

  if(jumps_away_no_value(opt, receiver, "a receiver") ||
    !coerce_literals_no_target(&receiver, opt))
    return false;

  ast_t* recv_type = ast_type(receiver);

  if(is_typecheck_error(recv_type))
    return false;

  if(ast_id(recv_type) == TK_LITERAL)
  {
    ast_error(opt->check.errors, ast, "Cannot call a literal");
    return false;
  }

  if(ast_id(recv_type) != TK_OPERATORLITERAL) // Nothing to do
    return true;

  lit_op_info_t const* op = (lit_op_info_t const*)ast_data(recv_type);
  pony_assert(op != NULL);

  if(ast_childcount(named_args) != 0)
  {
    ast_error(opt->check.errors, named_args, "Cannot use named arguments with literal operator");
    return false;
  }

  ast_t* arg = ast_child(positional_args);

  if(arg != NULL)
  {
    if(jumps_away_no_value(opt, arg, "an argument"))
      return false;

    if(!unify(arg, opt, NULL, true))
      return false;

    ast_t* arg_type = ast_type(arg);

    if(is_typecheck_error(arg_type))
      return false;

    if(ast_id(arg_type) != TK_LITERAL)  // Apply argument type to receiver
      return coerce_literals(&receiver, arg_type, opt);

    if(!op->can_propogate_literal)
    {
      ast_error(opt->check.errors, ast, "Cannot infer operand type");
      return false;
    }
  }

  size_t arg_count = ast_childcount(positional_args);

  if(op->arg_count != arg_count)
  {
    ast_error(opt->check.errors, ast, "Invalid number of arguments to literal operator");
    return false;
  }

  make_literal_type(ast);
  return true;
}


bool literal_is(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  pony_assert(ast_id(ast) == TK_IS || ast_id(ast) == TK_ISNT);

  AST_GET_CHILDREN(ast, left, right);

  if(jumps_away_no_value(opt, left, "an operand of an identity comparison") ||
    jumps_away_no_value(opt, right, "an operand of an identity comparison"))
    return false;

  ast_t* l_type = ast_type(left);
  ast_t* r_type = ast_type(right);

  if(is_typecheck_error(l_type) || is_typecheck_error(r_type))
    return false;

  if(is_type_literal(l_type) && is_type_literal(r_type))
  {
    if(!coerce_literals_no_target(&left, opt) ||
      !coerce_literals_no_target(&right, opt))
      return false;

    l_type = ast_type(left);
    r_type = ast_type(right);
  }

  if(!is_type_literal(l_type) && !is_type_literal(r_type))
    // No literals here.
    return true;

  if(is_type_literal(l_type) && !is_type_literal(r_type))
  {
    // Coerce left to type of right.
    return coerce_literals(&left, r_type, opt);
  }

  if(!is_type_literal(l_type) && is_type_literal(r_type))
  {
    // Coerce right to type of left.
    return coerce_literals(&right, l_type, opt);
  }

  // Both sides are literals, that's a problem. If the other branches of a
  // control expression give one of them no type, that's the error.
  pony_assert(is_type_literal(l_type));
  pony_assert(is_type_literal(r_type));
  size_t errors = errors_get_count(opt->check.errors);

  if(unify(left, opt, NULL, true) && unify(right, opt, NULL, true) &&
    (errors_get_count(opt->check.errors) == errors))
    ast_error(opt->check.errors, ast, "Cannot infer type of operands");

  return false;
}


// Reports the error that uif_type reports for a single literal, for the first
// literal that `target_type` allows more than one type for, or that ponyc can't
// decide on a type for. Leaves out a literal that `siblings` gives a type. A
// literal in an iftype with a peer operand can still get its type from there,
// so that's an error only if ponyc can't decide. Returns false if there is no
// error.
static bool report_ambiguous_literal(ast_t* literal_expr, ast_t* target_type,
  lit_chain_t* chain, pass_opt_t* opt, const lit_siblings_t* siblings)
{
  ast_t* type = ast_type(literal_expr);

  if((type == NULL) || ((ast_id(type) != TK_LITERAL) &&
    (ast_id(type) != TK_OPERATORLITERAL)))
    return false;

  lit_chain_t* head = chain_base(chain);

  if((ast_id(literal_expr) == TK_IFTYPE_SET) && !head->only_undecided &&
    iftype_has_peer(literal_expr))
  {
    head->only_undecided = true;
    bool reported = report_ambiguous_literal(literal_expr, target_type, chain,
      opt, siblings);
    head->only_undecided = false;
    return reported;
  }

  // Control block literal
  if((ast_id(literal_expr) != TK_SEQ) && (ast_child(type) != NULL))
  {
    lit_fallback_t fallback;
    lit_siblings_t with_fallback;
    siblings = lit_siblings_add(literal_expr, siblings, chain, &fallback,
      &with_fallback, opt);
    bool reported = false;

    for(ast_t* p = ast_child(type); !reported && (p != NULL);
      p = ast_sibling(p))
      reported = report_ambiguous_literal((ast_t*)ast_data(p), target_type,
        chain, opt, siblings);

    ast_free_unattached(fallback.type);
    return reported;
  }

  if(group_start(chain, literal_expr))
  {
    bool reported = report_ambiguous_literal(literal_expr, target_type, chain,
      opt, siblings);
    group_end(chain);
    return reported;
  }

  switch(ast_id(literal_expr))
  {
    case TK_INT:
    case TK_FLOAT:
    {
      int r = uifset_with_fallbacks(opt, literal_expr, target_type, chain,
        NULL);

      if((r == UIF_NO_TYPES) || uifset_gives_type(r) ||
        (head->only_undecided && !uifset_is_undecided(r)) ||
        uifset_gives_type(uifset_with_fallbacks(opt, literal_expr, target_type,
          chain, siblings)))
        return false;

      uif_type(opt, literal_expr, target_type, head, head, false, NULL);
      return true;
    }

    case TK_SEQ:
      return report_ambiguous_literal(ast_childlast(literal_expr), target_type,
        chain, opt, siblings);

    case TK_TUPLE:
    case TK_ARRAY:
    {
      bool is_array = ast_id(literal_expr) == TK_ARRAY;
      ast_t* elements = is_array ? ast_childidx(literal_expr, 1) : literal_expr;
      bool reported = false;
      lit_chain_t link;
      chain_add(chain, &link,
        is_array ? CHAIN_CARD_ARRAY : ast_childcount(literal_expr));

      for(ast_t* p = ast_child(elements); !reported && (p != NULL);
        p = ast_sibling(p), link.index++)
        reported = report_ambiguous_literal(p, target_type, &link, opt,
          siblings);

      chain_remove(chain);
      return reported;
    }

    case TK_CALL:
    {
      ast_t* arg = ast_child(ast_childidx(literal_expr, 1));

      return report_ambiguous_literal(ast_child(literal_expr), target_type,
        chain, opt, siblings) ||
        ((arg != NULL) && report_ambiguous_literal(arg, target_type, chain, opt,
          siblings));
    }

    case TK_TILDE:
    case TK_CHAIN:
    case TK_DOT:
      return report_ambiguous_literal(ast_child(literal_expr), target_type,
        chain, opt, siblings);

    case TK_RECOVER:
      return report_ambiguous_literal(ast_childidx(literal_expr, 1),
        target_type, chain, opt, siblings);

    default:
      return false;
  }
}


bool literal_unify_control(ast_t* ast, ast_t* pattern, pass_opt_t* opt)
{
  // An expected type can still give the literals a type if the other branches
  // give none. unify reports no error then. The expected type isn't tried after
  // an error.
  size_t errors = errors_get_count(opt->check.errors);

  if(unify(ast, opt, pattern, false))
    return true;

  if(errors_get_count(opt->check.errors) == errors)
  {
    ast_t* type = ast_type(ast);

    // An error in one of the values has been reported already, or the check
    // that finds no type for the literals reports the limit.
    if(is_typecheck_error(type) || control_value_too_large(opt, ast, false))
      return true;

    // If the other branches allow more than one type, so does an expected type.
    // If ponyc can't decide on their types, no other type may be tried.
    lit_chain_t chain;
    chain_init_head(&chain);
    chain.siblings_of = ast;
    chain.pattern = pattern;

    lit_siblings_t no_others = {NULL, NULL, false, false};
    ast_t* others = sibling_type(ast, opt, pattern);
    bool reported = (others != NULL) &&
      report_ambiguous_literal(ast, others, &chain, opt, &no_others);
    ast_free_unattached(others);

    if(!reported)
      return true;
  }

  // The error type stops an enclosing expression from reporting a second error
  // for this value.
  ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
  return false;
}
