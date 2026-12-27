#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "compattype.h"
#include "guard.h"
#include "type_assume.h"
#include "reify.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../pass/expr.h"
#include "ponyassert.h"

typedef enum recovery_t
{
  RECOVERY_NONE,
  RECOVERY_LIFTED_IMMUTABLE,
  RECOVERY_LIFTED_MUTABLE,
  RECOVERY_KEPT_MUTABLE
} recovery_t;

// Elements of one recovered tuple can share objects. Of the elements that can
// be ref or box, either all are lifted to val, all are kept as they are, or
// there is only one and it is lifted to iso or trn. Sendable elements can sit
// beside any of these.
static bool tuple_elem_add(recovery_t* state, recovery_t elem)
{
  if((*state != RECOVERY_NONE) &&
    ((*state != elem) || (elem == RECOVERY_LIFTED_MUTABLE)))
    return false;

  *state = elem;
  return true;
}

static ast_t* alias_single_core(ast_t* type, bool keep_ephemeral)
{
  if((ast_id(type) == TK_TYPEPARAMREF) && !cap_series_empty(type) &&
    !cap_series_ends_in_view(type) && cap_series_has_conversion(type))
  {
    token_id orig_cap = cap_series_last_conversion_result(type);
    token_id orig_eph = type_eph(type);
    bool keeps_eph = cap_series_conversion_keeps_eph(type);

    if((orig_cap != TK_NONE) && !is_cap_set(orig_cap) &&
      (!keeps_eph || (orig_eph == TK_EPHEMERAL)))
    {
      token_id c_cap = orig_cap;
      token_id c_eph = orig_eph;

      if(c_eph == TK_EPHEMERAL)
      {
        if(!keep_ephemeral)
          c_eph = TK_NONE;
      } else if((c_cap == TK_ISO) || (c_cap == TK_TRN)) {
        // Defer folding `iso!`/`trn!` on a type alias's own type parameters
        // so forwarding aliases (`type Wrap[Z] is DefaultIsoBang[Z]`) keep the
        // pre-alias capability for bare-type rejection at use sites.
        ast_t* def = (ast_t*)ast_data(type);
        bool is_alias_tp = (def != NULL) && (ast_id(def) == TK_TYPEPARAM) &&
          (ast_checkflag(def, AST_FLAG_ALIAS_TYPEPARAM) ||
            ((ast_parent(def) != NULL) &&
              (ast_parent(ast_parent(def)) != NULL) &&
              (ast_id(ast_parent(ast_parent(def))) == TK_TYPE)));

        if(is_alias_tp && cap_series_written_result(type, NULL, NULL))
        {
          if(orig_eph == TK_ALIASED)
            return type;

          ast_t* dup = ast_dup(type);
          type_set_eph(dup, TK_ALIASED);
          return dup;
        }

        c_cap = (c_cap == TK_ISO) ? TK_TAG : TK_BOX;
        c_eph = TK_NONE;
      } else if(!keep_ephemeral) {
        c_eph = TK_NONE;
      }

      if((c_cap == orig_cap) && (c_eph == orig_eph))
        return type;

      ast_t* dup = ast_dup(type);

      if((c_cap != orig_cap) || keeps_eph)
        type_convert(dup, CAPENTRY_ALIAS, c_cap, c_cap, TK_NONE, TK_NONE, dup);

      type_set_eph(dup, c_eph);
      typeparam_canonicalize_explicit_cap(dup, dup);
      return dup;
    }
  }

  cap_eph_op_t op = keep_ephemeral ? CAP_EPH_ALIAS_KEEP_EPH : CAP_EPH_ALIAS;

  if(cap_series_needs_eph_op(type, op))
  {
    type = ast_dup(type);
    type_apply_eph(type, op, type);
    return type;
  }

  if(cap_series_can_track_eph(type))
    return type;

  switch(type_eph(type))
  {
    case TK_EPHEMERAL:
      if(keep_ephemeral)
        return type;

      type = ast_dup(type);
      type_set_eph(type, TK_NONE);
      return type;

    case TK_NONE:
      if(cap_tracks_eph(type_cap(type)))
      {
        type = ast_dup(type);
        type_set_eph(type, TK_ALIASED);
      }

      return type;

    case TK_ALIASED:
      return type;

    default: {}
  }

  pony_assert(0);
  return NULL;
}

static ast_t* alias_single(ast_t* type, bool keep_ephemeral)
{
  ast_t* res = alias_single_core(type, keep_ephemeral);

  if((res != NULL) && !keep_ephemeral &&
    ast_checkflag(type_eph_node(res), AST_FLAG_WRITTEN_EPHEMERAL))
  {
    if(res == type)
      res = ast_dup(type);

    ast_clearflag(type_eph_node(res), AST_FLAG_WRITTEN_EPHEMERAL);
  }

  return res;
}

static void bare_deferred_clear(bare_deferred_info_t* info)
{
  if(info != NULL)
  {
    info->name = NULL;
    info->cap = TK_NONE;
    info->eph = TK_NONE;
  }
}

static ast_t* finalize_converted_typeparamref(ast_t* type, token_id cap,
  ast_t* pos, pass_opt_t* opt, bool check_bare,
  bare_deferred_info_t* bare_deferred)
{
  if(!cap_tracks_eph(cap))
    type_set_eph(type, TK_NONE);

  typeparam_canonicalize_explicit_cap(type, pos);

  if(check_bare && type_has_deferred_bare_leaves(type, opt))
  {
    if(bare_deferred != NULL)
    {
      bare_deferred->name = ast_name(ast_child(type));
      bare_deferred->cap = cap;
      bare_deferred->eph = TK_NONE;
      cap_series_last_conversion_resolved(type, &bare_deferred->cap,
        &bare_deferred->eph);
    }

    ast_free_unattached(type);
    return NULL;
  }

  return type;
}

static ast_t* recover_single(ast_t* type, token_id rcap,
  recovery_t* tuple_elem_recover, ast_t* pos, pass_opt_t* opt,
  bool check_bare, bare_deferred_info_t* bare_deferred)
{
  token_id tcap = type_cap(type);
  token_id written_rcap = rcap;
  bool rec_eph = false;

  // An aliased type has its alias's capability: trn! is box, and iso! is tag.
  if(type_eph(type) == TK_ALIASED)
  {
    token_id teph = TK_ALIASED;
    cap_aliasing(&tcap, &teph);
  }

  switch(tcap)
  {
    case TK_ISO:
    {
      if(rcap == TK_NONE)
        rcap = TK_ISO;

      // If ephemeral, any rcap is acceptable. Otherwise, only iso or tag is.
      // This is because the iso may have come from outside the recover
      // expression.
      if((type_eph(type) != TK_EPHEMERAL) && (rcap != TK_ISO) &&
        (rcap != TK_TAG))
        return NULL;
      break;
    }

    case TK_TRN:
    case TK_REF:
      // These recover as iso, so any rcap is acceptable. We also set the rcap
      // as ephemeral to allow direct recovery to iso or trn.
      if(rcap == TK_NONE)
        rcap = TK_ISO;

      // Lifting `ref` or `trn` to `iso^` or `trn^` on a type parameter that
      // can instantiate to a tuple is unsound because tuple elements may alias
      // each other.
      if((ast_id(type) == TK_TYPEPARAMREF) &&
        ((rcap == TK_ISO) || (rcap == TK_TRN)) &&
        type_can_be_tuple(type, opt))
      {
        ast_t* def = (ast_t*)ast_data(type);
        ast_t* con = (def != NULL) ? ast_childidx(def, 1) : NULL;

        if((opt == NULL) || (con == NULL) || (ast_id(con) == TK_NONE) ||
          !guard_constraint_unsatisfiable(con, opt))
          return NULL;
      }

      // A trn recovered as trn^ counts as a lift too: another element can
      // hold it.
      if(tuple_elem_recover != NULL)
      {
        switch(rcap)
        {
          case TK_ISO:
          case TK_TRN:
            if(!tuple_elem_add(tuple_elem_recover, RECOVERY_LIFTED_MUTABLE))
              return NULL;
            break;

          case TK_VAL:
            if(!tuple_elem_add(tuple_elem_recover, RECOVERY_LIFTED_IMMUTABLE))
              return NULL;
            break;

          default: {}
        }
      }

      rec_eph = true;
      break;

    case TK_VAL:
    case TK_BOX:
    case TK_CAP_READ:
      // These recover as val, so mutable rcaps are not acceptable.
      if(rcap == TK_NONE)
        rcap = TK_VAL;

      switch(rcap)
      {
        case TK_ISO:
        case TK_TRN:
        case TK_REF:
        case TK_CAP_READ:
        case TK_CAP_SEND:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          return NULL;

        case TK_VAL:
          if((tuple_elem_recover != NULL) &&
            ((tcap != TK_VAL) || cap_series_can_track_eph(type)) &&
            !tuple_elem_add(tuple_elem_recover, RECOVERY_LIFTED_IMMUTABLE))
            return NULL;
          break;

        case TK_BOX:
        case TK_TAG:
        case TK_CAP_SHARE:
          break;

        default:
          pony_assert(0);
          return NULL;
      }
      break;

    case TK_TAG:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      // Recovers as tag or is kept as it is.
      if(rcap == TK_NONE)
        rcap = type_cap(type);
      else if((rcap != TK_TAG) && (rcap != tcap))
        return NULL;

      // A kept #alias or #any element can be ref, so it can alias an object
      // that a lifted element holds.
      if((tuple_elem_recover != NULL) && (rcap != TK_TAG) &&
        ((tcap == TK_CAP_ALIAS) || (tcap == TK_CAP_ANY) ||
        (tcap == TK_CAP_ANY_STAR)) &&
        !tuple_elem_add(tuple_elem_recover, RECOVERY_KEPT_MUTABLE))
        return NULL;

      // A recorded conversion to #send* or #any* would lose which member the
      // type argument is.
      if(is_cap_star(rcap))
        return ast_dup(type);
      break;

    default:
      pony_assert(0);
      return NULL;
  }

  type = ast_dup(type);

  type_convert(type, CAPENTRY_RECOVER, rcap, written_rcap,
    (tuple_elem_recover != NULL) ? TK_TUPLETYPE : TK_NONE, type_eph(type),
    pos);

  if(rec_eph)
    type_set_eph(type, TK_EPHEMERAL);

  if(ast_id(type) == TK_TYPEPARAMREF)
    return finalize_converted_typeparamref(type, rcap, pos, opt, check_bare,
      bare_deferred);

  return type;
}

// What consuming does with a type that is already ephemeral.
typedef enum
{
  // Keep it ephemeral.
  EPH_KEEP,

  // Reject a type that is `iso^` or `trn^`, or a viewpoint with an `iso^` or
  // `trn^` left side that can be `iso^` or `trn^`.
  EPH_DENY_UNIQUE,

  // Also reject an ephemeral capability set that includes `iso` or `trn`,
  // such as `#send^` or `#any^`, and a viewpoint that is `iso^` or `trn^` for
  // some type arguments.
  EPH_DENY_MAYBE_UNIQUE
} eph_rule_t;

// Make `type` ephemeral, before a `consume` with a capability converts it.
// Unlike type_change_eph, this keeps a `!` in type_eph, and it doesn't record a
// change after a view, unless the type starts as #send* or #any*: then a `^`
// can only be a recorded change.
static void consume_before_convert(ast_t* type, ast_t* pos)
{
  if(cap_series_owns_eph(type) &&
    (!cap_series_ends_in_view(type) || is_cap_star(type_start_cap(type))))
    type_apply_eph(type, CAP_EPH_CONSUME, (pos != NULL) ? pos : type);
  else if(type_eph(type) == TK_NONE)
    type_set_eph(type, TK_EPHEMERAL);
}

static ast_t* consume_single(ast_t* type, token_id ccap, eph_rule_t rule,
  ast_t* pos, pass_opt_t* opt, bare_deferred_info_t* bare_deferred)
{
  type = ast_dup(type);
  token_id tcap = type_cap(type);
  token_id teph = type_eph(type);

  if(rule != EPH_KEEP)
  {
    if(cap_series_owns_eph(type))
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!cap_series_possible_caps(type, caps, ephs, &count, false) ||
        (count == 0))
      {
        ast_free_unattached(type);
        return NULL;
      }

      for(int i = 0; i < count; i++)
      {
        token_id c = caps[i];
        token_id e = ephs[i];
        cap_aliasing(&c, &e);

        if((e == TK_EPHEMERAL) && ((c == TK_ISO) || (c == TK_TRN)))
        {
          ast_free_unattached(type);
          return NULL;
        }
      }
    }
    else
    {
      token_id c = tcap;
      token_id e = teph;

      if(rule == EPH_DENY_MAYBE_UNIQUE)
        cap_aliasing(&c, &e);

      if((e == TK_EPHEMERAL) &&
        ((c == TK_ISO) || (c == TK_TRN) || (rule == EPH_DENY_MAYBE_UNIQUE)))
      {
        ast_free_unattached(type);
        return NULL;
      }
    }
  }

  if((ccap == TK_NONE) || (ccap == TK_ALIASED))
  {
    if(cap_series_can_track_eph(type))
    {
      cap_eph_op_t op = (ccap == TK_ALIASED) ?
        CAP_EPH_UNALIAS : CAP_EPH_CONSUME;
      type_apply_eph(type, op, (pos != NULL) ? pos : type);
      return type;
    }

    // A `^` changes none of the capabilities that this type can have. If it has
    // only `!` and `^` changes, or starts as #send* or #any*, it stays as it
    // is: type_set_eph can't give it a `^`.
    if(cap_series_eph_only(type) ||
      (cap_series_owns_eph(type) && is_cap_star(type_start_cap(type))))
      return type;

    if(teph == TK_NONE)
    {
      if(!type_is_non_tracking_eph_leaf(type))
        type_set_eph(type, TK_EPHEMERAL);
    } else if((teph == TK_ALIASED) && (ccap == TK_ALIASED)) {
      type_set_eph(type, TK_NONE);
    }

    return type;
  }

  consume_before_convert(type, pos);
  tcap = type_cap(type);

  // We're only modifying the cap, not the type, so the bounds are the same.
  if(!is_cap_sub_cap_bound(tcap, type_eph(type), ccap, TK_NONE))
  {
    ast_free_unattached(type);
    return NULL;
  }

  pony_assert(pos != NULL);
  type_convert(type, CAPENTRY_CONSUME, ccap, ccap, TK_NONE, teph, pos);

  if(ast_id(type) == TK_TYPEPARAMREF)
    return finalize_converted_typeparamref(type, ccap, pos, opt, true,
      bare_deferred);

  return type;
}

// What a type alias that is an element of a tuple becomes when alias() or
// consume_type() changes the tuple.
typedef enum
{
  // The same reference, because nothing in it changes.
  ELEMENT_UNCHANGED,

  // The expansion, after alias() or consume_type().
  ELEMENT_EXPANDS,

  // A reference to the same type alias: without `^` or `!`, with `^`, and with
  // `!`.
  ELEMENT_PLAIN,
  ELEMENT_EPHEMERAL,
  ELEMENT_ALIASED
} element_form_t;

// The type aliases that are elements of tuples, for one call of alias() or
// consume_type(). A member of a union that is an alias counts too, because
// `(P | None)` can be an element, and because `(P | (P, B))` uses `P` twice.
// consume_type() puts the expansion of each of these aliases in the result, and
// alias() does so for each one that changes, unless they repeat often
// (alias_repeats_often). The size of the result would then double with each
// level of aliases that use the level below twice. In that case, a second walk
// puts a reference to the alias in the result, if there is one that unfolds to
// the type that the alias becomes. Types with few repeats get the expansion,
// because code that compares types as written tells an alias in a tuple apart
// from its expansion (type_written_same).
typedef struct elements_t
{
  // Whether this walk keeps references.
  bool keep;

  // Whether the first walk stopped because aliases repeat often. Its result is
  // NULL then.
  bool often;

  // Whether this call started the second walk.
  bool restarted;

  // How many elements the first walk came to, and how many different ones.
  size_t visits;
  size_t count;

  // In the first walk, the different elements counted. In the second walk, what
  // each different element became, as an element_form_t.
  alias_memo_t* found;
} elements_t;

// Whether a second walk is in progress on this thread. An unfold in that walk
// that applies a `^` or `!` also has to keep references, even to aliases that
// don't repeat often. Otherwise its result has an expansion where the walk has
// a reference, and find_element_form doesn't find a match.
static __pony_thread_local bool keeping_elements;

bool alias_keeping_elements()
{
  return keeping_elements;
}

static elements_t elements_start()
{
  elements_t elements = {keeping_elements, false, false, 0, 0, NULL};
  return elements;
}

// After a walk, returns true if the caller has to walk again. The second walk
// keeps references until elements_finish.
static bool elements_restart(elements_t* elements)
{
  if(!elements->often)
    return false;

  alias_memo_free(elements->found);
  elements->found = NULL;
  elements->often = false;
  elements->keep = true;
  elements->restarted = true;
  keeping_elements = true;
  return true;
}

static void elements_finish(elements_t* elements)
{
  alias_memo_free(elements->found);

  if(elements->restarted)
    keeping_elements = false;
}

static ast_t* element_reference(ast_t* ref, element_form_t form)
{
  ast_t* r_type = ast_dup(ref);

  switch(form)
  {
    case ELEMENT_EPHEMERAL: type_set_eph(r_type, TK_EPHEMERAL); break;
    case ELEMENT_ALIASED: type_set_eph(r_type, TK_ALIASED); break;
    default: type_set_eph(r_type, TK_NONE); break;
  }

  return r_type;
}

// The form of an element that is the reference `ref` and becomes `changed`: the
// first of `ref` with a `^`, with no modifier and with a `!` that unfolds to
// `changed`. One that unfolds to exactly the same tree goes before one that
// differs by a `^` on a val, box or tag, which is still the same type. If none
// does, it's ELEMENT_EXPANDS. With `type P is (A iso, B ref)`, that happens in
// a consume of `P!`, which gives `(A iso!, B ref^)`.
//
// A recursive alias always expands. With `type Tree is (None | Array[Tree])`,
// type argument inference tells `Tree` and `(None | Array[Tree])` apart. Its
// expansion refers to it again only in type arguments, which stay as they are.
static element_form_t find_element_form(ast_t* ref, ast_t* changed)
{
  static const element_form_t forms[] =
    {ELEMENT_EPHEMERAL, ELEMENT_PLAIN, ELEMENT_ALIASED};
  element_form_t form = ELEMENT_EXPANDS;

  if(typealias_is_recursive((ast_t*)ast_data(ref)))
    return form;

  for(size_t i = 0; i < (sizeof(forms) / sizeof(forms[0])); i++)
  {
    ast_t* r_type = element_reference(ref, forms[i]);
    ast_t* unfolded = typealias_unfold(r_type);
    ast_free_unattached(r_type);

    if(unfolded == NULL)
      continue;

    bool exact = type_same_tree(unfolded, changed);

    if(exact || ((form == ELEMENT_EXPANDS) &&
      type_written_same(unfolded, changed)))
      form = forms[i];

    ast_free_unattached(unfolded);

    if(exact)
      break;
  }

  return form;
}

// Returns false if the caller has to compute what the element `type` becomes.
// Otherwise returns true, and `*r_type` is what it becomes: `type` itself, a
// new type, or NULL if the walk has to stop because aliases repeat often.
static bool find_element(elements_t* elements, ast_t* type, ast_t** r_type)
{
  if(ast_id(type) != TK_TYPEALIASREF)
    return false;

  *r_type = NULL;

  if(elements->often)
    return true;

  const void* found;

  if(!elements->keep)
  {
    elements->visits++;

    if(!alias_memo_get(elements->found, type, &found))
    {
      elements->count++;
      alias_memo_add(&elements->found, type, NULL);
    }

    elements->often = alias_repeats_often(elements->visits, elements->count);
    return elements->often;
  }

  if(!alias_memo_get(elements->found, type, &found))
    return false;

  element_form_t form = (element_form_t)(uintptr_t)found;

  switch(form)
  {
    case ELEMENT_EXPANDS: return false;
    case ELEMENT_UNCHANGED: *r_type = type; return true;
    default: *r_type = element_reference(type, form); return true;
  }
}

// In a second walk, records the form of the element `type`. `changed` is what
// it became, or NULL if it fails, which ends the walk. Returns the type to use
// for the element. If that's a reference in place of `changed`, frees
// `changed`.
static ast_t* record_element(elements_t* elements, ast_t* type, ast_t* changed)
{
  const void* found;

  if((changed == NULL) || !elements->keep ||
    (ast_id(type) != TK_TYPEALIASREF) ||
    alias_memo_get(elements->found, type, &found))
    return changed;

  element_form_t form;

  if(changed == type)
    form = ELEMENT_UNCHANGED;
  else
    form = find_element_form(type, changed);

  alias_memo_add(&elements->found, type, (const void*)(uintptr_t)form);

  if((form == ELEMENT_UNCHANGED) || (form == ELEMENT_EXPANDS))
    return changed;

  ast_free_unattached(changed);
  return element_reference(type, form);
}

static ast_t* alias_impl(ast_t* type, bool keep_ephemeral,
  elements_t* elements, pass_opt_t* opt);

// `seen` in alias_members has the address of this for an alias whose members
// changed.
static const char members_changed = 0;

// Aliases each member of the union or intersection `type` and appends it to
// `r_type`, which is the same kind of type. `last` is the last member of
// `r_type`, or NULL. A nested type of that kind, or an alias to one, adds its
// own members instead if any of them changes, except when a second walk keeps
// the alias (elements_t). Sets `changed` if any member changes. Returns false
// if a type alias can't be unfolded, or if the walk has to stop because aliases
// repeat often.
// `seen` records, for each alias to a nested type of that kind that isn't kept,
// whether its members changed. If the alias repeats, changed members aren't
// added again, and an unchanged alias is added again as it is.
static bool alias_members(ast_t* type, ast_t* r_type, ast_t** last,
  alias_memo_t* seen, bool keep_ephemeral, bool* changed,
  elements_t* elements, pass_opt_t* opt)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* member = child;

    // A member that waits gets its own step, as in alias_impl.
    if((ast_id(child) == TK_TYPEALIASREF) &&
      !viewpoint_waits_for_aliases(child))
    {
      const void* found;

      if(alias_memo_get(seen, child, &found))
      {
        if(found == &members_changed)
          *changed = true;
        else
          ast_list_append(r_type, last, child);

        continue;
      }

      member = typealias_unfold(child);

      if(member == NULL)
        return false;
    }

    bool ok = true;
    bool nests = ast_id(member) == ast_id(r_type);
    bool counts = (member != child) && (ast_id(r_type) == TK_UNIONTYPE);
    ast_t* aliased = NULL;

    if(nests && !(counts && elements->keep))
    {
      if(counts && find_element(elements, child, &aliased))
      {
        ast_free_unattached(member);
        return false;
      }

      aliased = ast_from(type, ast_id(type));
      ast_t* nested_last = NULL;
      bool nested_changed = false;
      ok = alias_members(member, aliased, &nested_last, seen, keep_ephemeral,
        &nested_changed, elements, opt);

      if(!ok || !nested_changed)
      {
        ast_free_unattached(aliased);
        aliased = ok ? child : NULL;
      }
    } else if(!counts || !find_element(elements, child, &aliased)) {
      aliased = alias_impl(member, keep_ephemeral, elements, opt);

      if(aliased == member)
        aliased = child;

      if(counts)
        aliased = record_element(elements, child, aliased);
    }

    ok = aliased != NULL;
    bool member_changed = ok && (aliased != child);

    if(member_changed)
      *changed = true;

    // A kept reference can repeat, so that a union never has only one member.
    bool kept = counts && elements->keep && ok &&
      (ast_id(aliased) == TK_TYPEALIASREF);

    if(member_changed && nests && (ast_id(aliased) == ast_id(r_type)))
    {
      for(ast_t* m = ast_pop(aliased); m != NULL; m = ast_pop(aliased))
        ast_list_append(r_type, last, m);

      ast_free_unattached(aliased);
    } else if(ok) {
      ast_list_append(r_type, last, aliased);
    }

    if(ok && nests && (member != child) && !kept)
      alias_memo_put(seen, child, member_changed ? &members_changed : NULL);

    if(member != child)
      ast_free_unattached(member);

    if(!ok)
      return false;
  }

  return true;
}

// A copy of `arrow`, which can't be reduced yet, that records the step `op`.
static ast_t* add_waiting_step(ast_t* arrow, cap_eph_op_t op)
{
  ast_t* whole = ast_dup(arrow);
  arrow_mods_append(whole, op, arrow);
  return whole;
}

// `ref` with the step `op`, where `ref` is a reference to an alias that can't
// be opened yet (viewpoint_waits_for_aliases). The alias can lead to types that
// have no capability yet, or to more default type arguments, without end.
static ast_t* add_waiting_alias_step(ast_t* ref, cap_eph_op_t op)
{
  if((op == CAP_EPH_ALIAS) || (op == CAP_EPH_CONSUME))
  {
    ast_t* modified = typealias_defer_modifier(ref,
      (op == CAP_EPH_ALIAS) ? TK_ALIASED : TK_EPHEMERAL);

    if(modified != NULL)
      return modified;
  }

  // The reference can't hold another step, but a viewpoint can. `ref->T` is the
  // same type as T. viewpoint_only_steps takes the viewpoint away again.
  BUILD(arrow, ref, NODE(TK_ARROW, NODE(TK_REF) TREE(ref)));
  arrow_mods_append(arrow, op, ref);
  ast_setflag(arrow, AST_FLAG_RECORDED_STEPS);
  return arrow;
}

ast_t* viewpoint_recorded_type(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  return ast_checkflag(arrow, AST_FLAG_RECORDED_STEPS) ?
    ast_childidx(arrow, 1) : NULL;
}

ast_t* add_step(ast_t* type, cap_eph_op_t op, pass_opt_t* opt)
{
  ast_t* result = NULL;

  switch(op)
  {
    case CAP_EPH_ALIAS:
      result = alias(type, opt);
      break;

    case CAP_EPH_CONSUME:
      result = consume_type(type, TK_NONE, true, NULL, opt);
      break;

    case CAP_EPH_UNALIAS:
      result = consume_type(type, TK_ALIASED, true, NULL, opt);
      break;

    // Each of these two is two steps: `!` then `^`, and `^` then `!`.
    case CAP_EPH_ALIAS_KEEP_EPH:
    case CAP_EPH_STRIP:
    {
      bool alias_first = (op == CAP_EPH_ALIAS_KEEP_EPH);
      ast_t* first = alias_first ? alias(type, opt) :
        consume_type(type, TK_NONE, true, NULL, opt);

      if(first == NULL)
        break;

      result = alias_first ? consume_type(first, TK_NONE, true, NULL, opt) :
        alias(first, opt);

      if((first != type) && (first != result))
        ast_free_unattached(first);

      break;
    }
  }

  if(result != type)
    ast_free_unattached(type);

  return result;
}

ast_t* add_steps(ast_t* type, const cap_eph_op_t* ops, size_t count,
  pass_opt_t* opt)
{
  ast_t* result = ast_dup(type);

  for(size_t i = 0; (i < count) && (result != NULL); i++)
    result = add_step(result, ops[i], opt);

  return result;
}

ast_t* viewpoint_only_steps(ast_t* arrow, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  if((ast_id(ast_child(arrow)) != TK_REF) || viewpoint_waits_for_aliases(arrow))
    return NULL;

  cap_eph_op_t ops[2];
  size_t count = arrow_mods_ops(arrow, ops);
  return (count == 0) ? NULL :
    add_steps(ast_childidx(arrow, 1), ops, count, opt);
}

static ast_t* alias_impl(ast_t* type, bool keep_ephemeral,
  elements_t* elements, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* r_type = ast_from(type, ast_id(type));
      alias_memo_t* seen = alias_memo_create();
      ast_t* last = NULL;
      bool changed = false;
      bool ok = alias_members(type, r_type, &last, seen, keep_ephemeral,
        &changed, elements, opt);
      alias_memo_free(seen);

      if(ok && changed)
        return r_type;

      ast_free_unattached(r_type);
      return ok ? type : NULL;
    }

    case TK_TUPLETYPE:
    {
      // Alias each element, returning type unchanged if no element changes.
      ast_t* r_type = NULL;
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* aliased_child;

        if(!find_element(elements, child, &aliased_child))
          aliased_child = record_element(elements, child,
            alias_impl(child, keep_ephemeral, elements, opt));

        if(aliased_child == NULL)
        {
          ast_free_unattached(r_type);
          return NULL;
        }

        if((r_type == NULL) && (aliased_child != child))
        {
          r_type = ast_from(type, ast_id(type));

          for(ast_t* prev = ast_child(type); prev != child;
            prev = ast_sibling(prev))
            ast_append(r_type, ast_dup(prev));
        }

        if(r_type != NULL)
        {
          ast_append(r_type,
            (aliased_child == child) ? ast_dup(child) : aliased_child);
        }

        child = ast_sibling(child);
      }

      return (r_type != NULL) ? r_type : type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return alias_single(type, keep_ephemeral);

    case TK_TYPEALIASREF:
    {
      if(viewpoint_waits_for_aliases(type))
        return add_waiting_alias_step(type,
          keep_ephemeral ? CAP_EPH_ALIAS_KEEP_EPH : CAP_EPH_ALIAS);

      unfold_scope_begin();
      ast_t* unfolded = typealias_unfold(type);
      ast_t* result = (unfolded != NULL) ?
        alias_impl(unfolded, keep_ephemeral, elements, opt) : NULL;

      if((result != NULL) && (result == unfolded))
      {
        // Unfolding to a single type parameter is strictly simpler and drops
        // the alias wrapper so recursive-alias step resolution sees the
        // underlying parameter.
        if(ast_id(unfolded) == TK_TYPEPARAMREF)
        {
          unfold_scope_end();
          return unfolded;
        }

        result = type;
      }

      ast_free_unattached(unfolded);
      unfold_scope_end();
      return result;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      // As for an alias. The flatten pass applies the step to what the
      // viewpoint reduces to.
      if(viewpoint_waits_for_aliases(type))
        return add_waiting_step(type,
          keep_ephemeral ? CAP_EPH_ALIAS_KEEP_EPH : CAP_EPH_ALIAS);

      // A left side that can only be val, box or tag gives only val, box and
      // tag for every right side, and each of those is its own alias. Aliasing
      // the right side instead would be wrong: val->(iso!) is val->tag, a tag,
      // but (val->iso)! is a val.
      if(arrow_mods_empty(type) &&
        !viewpoint_arrow_left_can_pass_mutable(type, opt))
        return type;

      // Aliasing applies to the whole viewpoint: (iso->A)! is the alias of an
      // iso, a tag, where iso->(A!) would still be an iso for a ref A.
      if(viewpoint_arrow_takes_whole_eph(type, opt))
      {
        ast_t* whole = ast_dup(type);
        viewpoint_arrow_apply_eph(whole, keep_ephemeral ?
          CAP_EPH_ALIAS_KEEP_EPH : CAP_EPH_ALIAS, type, opt);

        if(arrow_mods_equal(whole, type))
        {
          ast_free_unattached(whole);
          return type;
        }

        return whole;
      }

      // The left side can be ref, and can't be iso or trn. Aliasing the right
      // side instead is exact when the left side is a ref. When the left side
      // can also be val, that gives tag for an iso right side, where the whole
      // viewpoint's alias would be val.
      ast_t* aliased_right = alias_impl(right, keep_ephemeral, elements, opt);

      if(aliased_right == NULL)
        return NULL;

      if(aliased_right == right)
        return type;

      return ast_from_arrow(type, left, aliased_right);
    }

    case TK_LAMBDATYPE:
    case TK_BARELAMBDATYPE:
    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return type;

    default: {}
  }

  pony_assert(0);
  return NULL;
}

static ast_t* alias_whole_type(ast_t* type, bool keep_ephemeral,
  pass_opt_t* opt)
{
  elements_t elements = elements_start();
  ast_t* aliased = alias_impl(type, keep_ephemeral, &elements, opt);

  if(elements_restart(&elements))
    aliased = alias_impl(type, keep_ephemeral, &elements, opt);

  elements_finish(&elements);
  return aliased;
}

ast_t* alias(ast_t* type, pass_opt_t* opt)
{
  return alias_whole_type(type, false, opt);
}

ast_t* alias_keep_ephemeral(ast_t* type, pass_opt_t* opt)
{
  return alias_whole_type(type, true, opt);
}

// Adds each distinct member of `isect` to `members`. A nested intersection, or
// an alias to one, adds its own members instead. Returns false if a member
// isn't compatible with one already in `members`, or if an alias can't be
// unfolded. `seen` has the aliases to intersections that were already added.
// Other aliases aren't in it, because a member that repeats must be compatible
// with itself.
static bool add_compatible_members(ast_t* isect, ast_t* members,
  alias_memo_t* seen, bool allow_ephemeral, pass_opt_t* opt)
{
  for(ast_t* child = ast_child(isect); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* member = child;

    if(ast_id(child) == TK_TYPEALIASREF)
    {
      const void* ignored;

      if(alias_memo_get(seen, child, &ignored))
        continue;

      member = typealias_unfold(child);

      if(member == NULL)
        return false;

      if(ast_id(member) == TK_ISECTTYPE)
        alias_memo_put(seen, child, NULL);
    }

    bool ok = true;

    if(ast_id(member) == TK_ISECTTYPE)
    {
      ok = add_compatible_members(member, members, seen, allow_ephemeral, opt);
    } else {
      bool found = false;

      for(ast_t* m = ast_child(members); ok && (m != NULL);
        m = ast_sibling(m))
      {
        ok = is_compat_type(m, member, allow_ephemeral, opt);
        found = found || type_same_tree(m, member);
      }

      if(ok && !found)
        ast_append(members, member);
    }

    if(member != child)
      ast_free_unattached(member);

    if(!ok)
      return false;
  }

  return true;
}

bool is_isect_compatible(ast_t* isect, bool allow_ephemeral, pass_opt_t* opt)
{
  // With `type B is (A & A)`, `type C is (B & B)` and so on, each level doubles
  // the number of members, so expand each alias to an intersection only once.
  ast_t* members = ast_from(isect, TK_ISECTTYPE);
  alias_memo_t* seen = alias_memo_create();
  bool ok = add_compatible_members(isect, members, seen, allow_ephemeral, opt);
  alias_memo_free(seen);
  ast_free_unattached(members);
  return ok;
}

ast_t* apply_modifier(ast_t* type, token_id eph, pass_opt_t* opt)
{
  ast_t* r_type;

  switch(eph)
  {
    case TK_EPHEMERAL:
      r_type = consume_type(type, TK_NONE, true, NULL, opt);
      break;

    case TK_ALIASED:
      r_type = alias(type, opt);
      break;

    default:
      return type;
  }

  // NULL when the modifier can't apply, such as `^` on an incompatible
  // intersection. The type is then used without it.
  if(r_type == NULL)
    return type;

  return r_type;
}

static bool cap_can_be_mutable(token_id cap, token_id eph)
{
  cap_aliasing(&cap, &eph);

  cap_member_t members[CAP_MEMBERS_MAX];
  int n = cap_members(cap, eph, members);

  for(int i = 0; i < n; i++)
  {
    if(cap_mutable(members[i].cap))
      return true;
  }

  return false;
}

static bool type_can_be_mutable(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
      return true;

    case TK_THISTYPE:
      return viewpoint_this_can_be_ref(opt);

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(cap_series_ends_in_view(type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!viewpoint_possible_caps(type, caps, ephs,
          &count, opt) || (count == 0))
          return true;

        for(int i = 0; i < count; i++)
        {
          if(cap_can_be_mutable(caps[i], ephs[i]))
            return true;
        }

        return false;
      }

      return cap_can_be_mutable(type_cap(type), type_eph(type));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = type_can_be_mutable(unfolded, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_can_be_mutable(child, opt))
          return true;
      }
      return false;

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(viewpoint_possible_caps(type, caps, ephs, &count, opt) && (count > 0))
      {
        for(int i = 0; i < count; i++)
        {
          token_id c = caps[i];
          token_id e = ephs[i];
          cap_aliasing(&c, &e);

          if(cap_mutable(c))
            return true;
        }

        return false;
      }

      ast_t* right = ast_childidx(type, 1);
      return viewpoint_arrow_left_can_pass_mutable(type, opt) &&
        type_can_be_mutable(right, opt);
    }

    default:
      return false;
  }
}

// Whether some instantiation of the viewpoint `type` is `iso^` or `trn^`. Sets
// `listed` to false, and returns false, if its capabilities can't be listed or
// the list is empty.
static bool arrow_maybe_unique_ephemeral(ast_t* type,
  bool* listed, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  *listed = viewpoint_possible_caps(type, caps, ephs,
    &count, opt) && (count > 0);

  if(!*listed)
    return false;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if(e == TK_EPHEMERAL)
      return true;
  }

  return false;
}

// `type`, the right side of a viewpoint, with `cap` recorded as a consume and
// every arrow dropped. Doesn't check that the value can be consumed to `cap`:
// the caller must check that against the whole viewpoint.
static ast_t* consume_view_target(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, bare_deferred_info_t* bare_deferred)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return consume_view_target(ast_childidx(type, 1), cap, pos, opt,
        bare_deferred);

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      ast_t* r_type = ast_dup(type);
      token_id eph = type_eph(r_type);
      pony_assert(pos != NULL);
      consume_before_convert(r_type, pos);
      type_convert(r_type, CAPENTRY_CONSUME, cap, cap, TK_NONE, eph, pos);

      if(ast_id(r_type) == TK_TYPEPARAMREF)
      {
        if(cap_tracks_eph(cap) && !is_cap_set(cap))
          type_set_eph(r_type, TK_EPHEMERAL);

        return finalize_converted_typeparamref(r_type, cap, pos, opt, true,
          bare_deferred);
      }

      if(!cap_tracks_eph(cap))
        type_set_eph(r_type, TK_NONE);

      return r_type;
    }

    default: {}
  }

  // A viewpoint over a union, an intersection, a tuple or a type alias is
  // distributed over it before it is the type of a value.
  pony_assert(0);
  return NULL;
}

// Whether some capability an arrow with whole-type steps can have is iso^ or
// trn^. When the capabilities can't be listed, whether the steps can leave the
// value ephemeral.
static bool modified_arrow_maybe_unique_ephemeral(ast_t* type, pass_opt_t* opt)
{
  bool listed;

  if(arrow_maybe_unique_ephemeral(type, &listed, opt))
    return true;

  return !listed && arrow_mods_may_leave_ephemeral(type);
}

// Whether every capability that `consumed`, a consumed viewpoint, can have
// is one it can be consumed to `cap` from. When the capabilities can't be
// listed, judges the viewpoint's upper bound.
static bool arrow_caps_consume_to(ast_t* consumed, token_id cap,
  pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(viewpoint_possible_caps(consumed, caps, ephs, &count, opt) && (count > 0))
  {
    for(int i = 0; i < count; i++)
    {
      if(!is_cap_sub_cap_bound(caps[i], ephs[i], cap, TK_NONE))
        return false;
    }

    return true;
  }

  ast_t* upper = viewpoint_upper(consumed, opt);

  if(upper == NULL)
    return false;

  bool ok = is_cap_sub_cap_bound(type_cap(upper), type_eph(upper), cap,
    TK_NONE);
  ast_free_unattached(upper);
  return ok;
}

static ast_t* consume_type_rule(ast_t* type, token_id cap, eph_rule_t rule,
  elements_t* elements, ast_t* pos, pass_opt_t* opt,
  bare_deferred_info_t* bare_deferred);

// Consume an arrow without whole-type steps: check it against `rule`, then
// record the consume on the whole arrow when its left side can be iso or trn,
// or on its right side otherwise.
static ast_t* consume_unmodified_arrow(ast_t* type, token_id cap,
  eph_rule_t rule, elements_t* elements, ast_t* pos, pass_opt_t* opt,
  bare_deferred_info_t* bare_deferred)
{
  bool allow_ephemeral = (rule == EPH_KEEP);
  AST_GET_CHILDREN(type, left, right);

  bool reject = !allow_ephemeral &&
    viewpoint_left_is_ephemeral_isolated(left, NULL, opt) &&
    (viewpoint_arrow_downgrade(type, opt) != VIEWPOINT_DOWNGRADE_ALWAYS) &&
    type_can_be_mutable(right, opt);

  if(reject)
    return NULL;

  // A viewpoint is `iso^` or `trn^` only if its left side can be `iso`,
  // `trn`, or `ref`: `box->A^` is never `iso^` even when `A^` is or can
  // be.
  eph_rule_t right_rule = rule;

  if(!allow_ephemeral)
  {
    if(!viewpoint_arrow_left_can_pass_mutable(type, opt))
    {
      right_rule = EPH_KEEP;
    }
    else
    {
      // Judge the viewpoint by the capabilities it can have. If none is `iso^`
      // or `trn^`, accept it, although its right side can be: `iso->trn^` is
      // `iso`. If one is, EPH_DENY_MAYBE_UNIQUE rejects it. Otherwise, or if
      // the capabilities can't be listed, judge the right side by `rule`.
      bool listed;
      bool maybe_unique = arrow_maybe_unique_ephemeral(type, &listed, opt);

      if(maybe_unique && (rule == EPH_DENY_MAYBE_UNIQUE))
        return NULL;

      if(listed && !maybe_unique)
        right_rule = EPH_KEEP;
    }
  }

  bool to_cap = (cap != TK_NONE) && (cap != TK_ALIASED);

  // `right` can have another rule or capability, so the same reference can
  // become something else there. In a first walk, `count` can then include a
  // reference once for each arrow. The second walk then starts later or not at
  // all, which costs time but doesn't change the type.
  alias_memo_t* found = elements->found;
  elements->found = NULL;
  ast_t* r_right = consume_type_rule(right, to_cap ? TK_NONE : cap,
    right_rule, elements, pos, opt, bare_deferred);
  alias_memo_free(elements->found);
  elements->found = found;

  if(r_right == NULL)
    return NULL;

  if(viewpoint_arrow_takes_whole_eph(type, opt))
  {
    if(r_right != right)
      ast_free_unattached(r_right);

    ast_t* whole = ast_dup(type);
    viewpoint_arrow_apply_eph(whole,
      (cap == TK_ALIASED) ? CAP_EPH_UNALIAS : CAP_EPH_CONSUME,
      (pos != NULL) ? pos : type, opt);
    return whole;
  }

  return ast_from_arrow(type, left, r_right);
}

bool add_member_copy(alias_memo_t** added, ast_t* member, token_id kind,
  ast_t* last)
{
  bool one = (kind == TK_UNIONTYPE) && (last != NULL) &&
    (ast_child(ast_parent(last)) != last);
  const void* copies = NULL;
  alias_memo_get(*added, member, &copies);

  if((uintptr_t)copies >= (one ? 1 : 2))
    return false;

  alias_memo_add(added, member, (const void*)((uintptr_t)copies + 1));
  return true;
}

// Consumes each member of the union or intersection `type` and appends it to
// `r_type`, which is the same kind of type. `last` is the last member of
// `r_type`, or NULL. A nested type of that kind, or an alias to one, adds its
// own members instead, except when a second walk keeps the alias (elements_t).
// Returns false if a member can't be consumed, if a type alias can't be
// unfolded, or if the walk has to stop because aliases repeat often.
// `seen` has the aliases to nested types of that kind that aren't kept. They
// add nothing when they repeat. `added` has the members that those aliases
// add, for add_member_copy, which limits the copies only of members that come
// from such an alias. `in_alias` is whether `type` was reached through one.
static bool consume_members(ast_t* type, ast_t* r_type, ast_t** last,
  alias_memo_t* seen, alias_memo_t** added, bool in_alias, token_id cap,
  eph_rule_t rule, elements_t* elements, ast_t* pos, pass_opt_t* opt,
  bare_deferred_info_t* bare_deferred)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* member = child;

    // A member that waits gets its own step, as in alias_impl.
    if((ast_id(child) == TK_TYPEALIASREF) &&
      !viewpoint_waits_for_aliases(child))
    {
      const void* ignored;

      if(alias_memo_get(seen, child, &ignored))
        continue;

      member = typealias_unfold(child);

      if(member == NULL)
        return false;
    }

    bool ok = true;
    bool nests = ast_id(member) == ast_id(r_type);
    bool counts = (member != child) && (ast_id(r_type) == TK_UNIONTYPE);
    ast_t* consumed = NULL;

    if(nests && (member != child) && !(counts && elements->keep))
      alias_memo_put(seen, child, NULL);

    if(counts && find_element(elements, child, &consumed))
    {
      ok = consumed != NULL;

      if(ok)
        ast_list_append(r_type, last, consumed);
    } else if(nests && !(counts && elements->keep)) {
      ok = consume_members(member, r_type, last, seen, added,
        in_alias || (member != child), cap, rule, elements, pos, opt,
        bare_deferred);
    } else if(nests || !in_alias || add_member_copy(added, member,
      ast_id(r_type), *last))
    {
      consumed = consume_type_rule(member, cap, rule, elements, pos, opt,
        bare_deferred);

      // If `consumed` is `member`, the code below adds it to `r_type` or frees
      // it, so don't free it again.
      if(consumed == member)
        member = child;

      if(counts)
        consumed = record_element(elements, child, consumed);

      ok = consumed != NULL;

      // A kept reference can repeat, so that a union never has only one member.
      // An alias that expands adds its members once, and add_member_copy limits
      // how often each of them repeats.
      if(ok && nests && (ast_id(consumed) == ast_id(r_type)))
      {
        alias_memo_put(seen, child, NULL);

        for(ast_t* m = ast_pop(consumed); m != NULL; m = ast_pop(consumed))
        {
          if(add_member_copy(added, m, ast_id(r_type), *last))
            ast_list_append(r_type, last, m);
          else
            ast_free_unattached(m);
        }

        ast_free_unattached(consumed);
      } else if(ok) {
        ast_list_append(r_type, last, consumed);
      }
    }

    if(member != child)
      ast_free_unattached(member);

    if(!ok)
      return false;
  }

  return true;
}

static ast_t* consume_type_rule(ast_t* type, token_id cap, eph_rule_t rule,
  elements_t* elements, ast_t* pos, pass_opt_t* opt,
  bare_deferred_info_t* bare_deferred)
{
  bool allow_ephemeral = (rule == EPH_KEEP);

  switch(ast_id(type))
  {
    case TK_DONTCARETYPE:
      return type;

    case TK_ISECTTYPE:
    {
      if(!is_isect_compatible(type, allow_ephemeral, opt))
        return NULL;
    }
    // fall-through
    case TK_UNIONTYPE:
    {
      ast_t* r_type = ast_from(type, ast_id(type));
      alias_memo_t* seen = alias_memo_create();
      alias_memo_t* added = NULL;
      ast_t* last = NULL;
      bool ok = consume_members(type, r_type, &last, seen, &added, false, cap,
        rule, elements, pos, opt, bare_deferred);
      alias_memo_free(seen);
      alias_memo_free(added);

      if(!ok)
      {
        ast_free_unattached(r_type);
        return NULL;
      }

      return r_type;
    }

    case TK_TUPLETYPE:
    {
      // Consume each element.
      ast_t* r_type = ast_from(type, ast_id(type));
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* r_right;

        if(!find_element(elements, child, &r_right))
          r_right = record_element(elements, child,
            consume_type_rule(child, cap, rule, elements, pos, opt,
              bare_deferred));

        if(r_right == NULL)
        {
          ast_free_unattached(r_type);
          return NULL;
        }

        ast_append(r_type, r_right);
        child = ast_sibling(child);
      }

      return r_type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return consume_single(type, cap, rule, pos, opt, bare_deferred);

    case TK_TYPEALIASREF:
    {
      // As in alias_impl.
      if(allow_ephemeral && ((cap == TK_NONE) || (cap == TK_ALIASED)) &&
        viewpoint_waits_for_aliases(type))
        return add_waiting_alias_step(type,
          (cap == TK_ALIASED) ? CAP_EPH_UNALIAS : CAP_EPH_CONSUME);

      unfold_scope_begin();
      ast_t* unfolded = typealias_unfold(type);
      ast_t* result = (unfolded != NULL) ?
        consume_type_rule(unfolded, cap, rule, elements, pos, opt,
          bare_deferred) : NULL;

      if(result != unfolded)
        ast_free_unattached(unfolded);

      unfold_scope_end();
      return result;
    }

    case TK_ARROW:
    {
      ast_t* right = ast_childidx(type, 1);
      bool to_cap = (cap != TK_NONE) && (cap != TK_ALIASED);
      ast_t* consumed = NULL;

      // As in alias_impl.
      if(allow_ephemeral && !to_cap && viewpoint_waits_for_aliases(type))
        return add_waiting_step(type,
          (cap == TK_ALIASED) ? CAP_EPH_UNALIAS : CAP_EPH_CONSUME);

      if(!arrow_mods_empty(type))
      {
        // Judge an arrow with whole-type steps by the capabilities it can
        // have, which include the steps.
        if(!allow_ephemeral && modified_arrow_maybe_unique_ephemeral(type, opt))
          return NULL;

        consumed = ast_dup(type);
        viewpoint_arrow_apply_eph(consumed,
          (cap == TK_ALIASED) ? CAP_EPH_UNALIAS : CAP_EPH_CONSUME,
          (pos != NULL) ? pos : type, opt);
      } else {
        consumed = consume_unmodified_arrow(type, cap, rule, elements, pos,
          opt, bare_deferred);

        if(consumed == NULL)
          return NULL;
      }

      if(!to_cap)
        return consumed;

      // The value's capability is what the consumed viewpoint gives at each
      // instantiation, not the right side's. A name whose type is a viewpoint
      // without whole-type steps owns its value: a value goes into such a
      // binding only as the consumed viewpoint, and an untyped binding of a
      // viewpoint gets the alias of the whole viewpoint.
      bool ok = arrow_caps_consume_to(consumed, cap, opt);
      ast_free_unattached(consumed);

      if(!ok)
        return NULL;

      // A value consumed to a fixed capability doesn't depend on the
      // viewpoint: T->String ref consumed to box is String box for every T.
      return consume_view_target(right, cap, pos, opt, bare_deferred);
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return type;

    default: {}
  }

  pony_assert(0);
  return NULL;
}

static ast_t* consume_whole_type(ast_t* type, token_id cap, eph_rule_t rule,
  ast_t* pos, pass_opt_t* opt, bare_deferred_info_t* bare_deferred)
{
  elements_t elements = elements_start();
  ast_t* consumed = consume_type_rule(type, cap, rule, &elements, pos, opt,
    bare_deferred);

  if(elements_restart(&elements))
  {
    bare_deferred_clear(bare_deferred);

    consumed = consume_type_rule(type, cap, rule, &elements, pos, opt,
      bare_deferred);
  }

  elements_finish(&elements);
  return consumed;
}

// consume_whole_type for a type that has to hold a value.
static ast_t* consume_value_type(ast_t* type, token_id cap, eph_rule_t rule,
  ast_t* pos, pass_opt_t* opt, bare_deferred_info_t* bare_deferred)
{
  bare_deferred_info_t local_bare = { NULL, TK_NONE, TK_NONE };
  bare_deferred_info_t* out = (bare_deferred != NULL) ? bare_deferred :
    &local_bare;

  // Folding compares every two members of a union, and it's needed only when a
  // member can't hold a value.
  ast_t* consumed = consume_whole_type(type, cap, rule, pos, opt, out);

  if(consumed != NULL)
    return consumed;

  if(out->name != NULL)
    return NULL;

  ast_t* folded = fold_as_value(type, opt);

  if(folded == type)
    return NULL;

  consumed = consume_whole_type(folded, cap, rule, pos, opt, out);

  if(consumed != folded)
    ast_free_unattached(folded);

  return consumed;
}

ast_t* consume_type_checked(ast_t* type, token_id cap, bool allow_ephemeral,
  ast_t* pos, pass_opt_t* opt, bare_deferred_info_t* bare_deferred)
{
  bare_deferred_clear(bare_deferred);

  if(allow_ephemeral)
    return consume_whole_type(type, cap, EPH_KEEP, pos, opt, bare_deferred);

  return consume_value_type(type, cap, EPH_DENY_UNIQUE, pos, opt,
    bare_deferred);
}

ast_t* consume_type(ast_t* type, token_id cap, bool allow_ephemeral,
  ast_t* pos, pass_opt_t* opt)
{
  return consume_type_checked(type, cap, allow_ephemeral, pos, opt, NULL);
}

ast_t* consume_binding_type(ast_t* type, pass_opt_t* opt)
{
  return consume_value_type(type, TK_NONE, EPH_DENY_MAYBE_UNIQUE, NULL, opt,
    NULL);
}

static void note_star_typeparam_walk(errorframe_t* frame, ast_t* pos,
  ast_t* type, alias_memo_t** seen)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        note_star_typeparam_walk(frame, pos, child, seen);

      return;

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      break;

    default:
      return;
  }

  const void* known;

  if(alias_memo_get(*seen, type, &known))
    return;

  alias_memo_add(seen, type, NULL);

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold_nested(type);

    if(unfolded != NULL)
    {
      note_star_typeparam_walk(frame, pos, unfolded, seen);
      ast_free_unattached(unfolded);
    }

    return;
  }

  // For the `^` of an `A!`, writing `A!` isn't the answer.
  if(!is_ephemeral_star(type) || (type_modifier_text(type, 1) != NULL))
    return;

  const char* name = ast_nice_name(ast_child(type));
  ast_error_frame(frame, pos, "%s has the capability %s, so it can be "
    "ephemeral. Use %s! in place of %s", name,
    cap_print(type_start_cap(type)), name, name);
}

void note_star_typeparam(errorframe_t* frame, ast_t* pos, ast_t* type)
{
  alias_memo_t* seen = NULL;
  note_star_typeparam_walk(frame, pos, type, &seen);
  alias_memo_free(seen);
}

bool is_binding_type_maybe_unique_only(ast_t* type, pass_opt_t* opt)
{
  ast_t* strict = consume_binding_type(type, opt);

  if(strict != NULL)
  {
    if(strict != type)
      ast_free_unattached(strict);

    return false;
  }

  ast_t* plain = consume_type(type, TK_NONE, false, NULL, opt);

  if(plain == NULL)
    return false;

  if(plain != type)
    ast_free_unattached(plain);

  return true;
}

static ast_t* recover_type_inner(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover, bool check_bare,
  bare_deferred_info_t* bare_deferred);

static ast_t* recover_complex(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover, bool check_bare,
  bare_deferred_info_t* bare_deferred)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      break;

    default:
      pony_assert(false);
      break;
  }

  // recover each element
  ast_t* r_type = ast_from(type, ast_id(type));
  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    ast_t* r_right = recover_type_inner(child, cap, pos, opt,
      tuple_elem_recover, check_bare, bare_deferred);

    if(r_right == NULL)
    {
      ast_free_unattached(r_type);
      return NULL;
    }

    ast_append(r_type, r_right);
    child = ast_sibling(child);
  }

  return r_type;
}

static ast_t* recover_type_inner(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover, bool check_bare,
  bare_deferred_info_t* bare_deferred)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return recover_complex(type, cap, pos, opt, tuple_elem_recover,
        check_bare, bare_deferred);

    case TK_TUPLETYPE:
    {
      if(tuple_elem_recover)
        return recover_complex(type, cap, pos, opt, tuple_elem_recover,
          check_bare, bare_deferred);

      recovery_t elem_recover = RECOVERY_NONE;
      return recover_complex(type, cap, pos, opt, &elem_recover,
        check_bare, bare_deferred);
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return recover_single(type, cap, tuple_elem_recover, pos, opt,
        check_bare, bare_deferred);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = recover_type_inner(unfolded, cap, pos, opt,
        tuple_elem_recover, check_bare, bare_deferred);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      // An arrow with whole-type steps can't be recovered by recovering its
      // right side, which the steps don't apply to. It is recovered as its
      // target with the least upper bound of the capabilities it can have, so
      // the tuple recover rule treats this element as that capability.
      if(!arrow_mods_empty(type))
      {
        ast_t* bound = viewpoint_arrow_lub_target(type, CAPENTRY_NEED,
          (pos != NULL) ? pos : type, opt);

        if(bound == NULL)
          return NULL;

        bool keep_sendable = ((cap == TK_NONE) || (cap == TK_ISO)) &&
          sendable(type, opt);
        ast_t* r_bound = recover_type_inner(bound, cap, pos, opt,
          tuple_elem_recover, !keep_sendable && check_bare,
          keep_sendable ? NULL : bare_deferred);

        if(r_bound != bound)
          ast_free_unattached(bound);

        // When the bound recovers, a sendable arrow under a bare or iso
        // recover stays as it is: a tag can't become an iso.
        if((r_bound != NULL) && keep_sendable)
        {
          ast_free_unattached(r_bound);
          return ast_dup(type);
        }

        return r_bound;
      }

      // The value's capability is what the viewpoint gives, not the right
      // side's, so the value can only be recovered if the viewpoint's upper
      // bound can be.
      ast_t* upper = viewpoint_upper(type, opt);

      if(upper == NULL)
        return NULL;

      // Only the bound's capability matters here.
      type_normalize_caps(upper);
      recovery_t state = (tuple_elem_recover != NULL) ?
        *tuple_elem_recover : RECOVERY_NONE;
      ast_t* r_upper = recover_type_inner(upper, cap, pos, opt,
        (tuple_elem_recover != NULL) ? &state : NULL, false, NULL);

      if(r_upper == NULL)
      {
        ast_free_unattached(upper);
        return NULL;
      }

      token_id right_cap = cap;

      // Bare `recover` on `box->(A: String ref)` recovers the upper bound to
      // `val`; recursing with `TK_NONE` would recover the right side to `iso^`
      // (`box->iso^` = `tag`).
      if((cap == TK_NONE) &&
        ((ast_id(r_upper) == TK_NOMINAL) ||
          (ast_id(r_upper) == TK_TYPEPARAMREF)) &&
        (type_cap(r_upper) == TK_VAL))
      {
        right_cap = TK_VAL;
      }

      if(r_upper != upper)
        ast_free_unattached(r_upper);

      ast_free_unattached(upper);

      // A sendable arrow (`iso`, `iso^`, `val`, `tag`) is unchanged under bare
      // `recover` or `recover iso` (for `recover iso`, `val` and `tag` fail
      // the `r_upper` check above). Recursing into `right` would recover the
      // unadapted right side (turning `iso->(box->A #read)` into `val` or
      // `iso->A ref` into `iso^`).
      if(((cap == TK_NONE) || (cap == TK_ISO)) && sendable(type, opt))
        return ast_dup(type);

      // A sendable viewpoint, such as val->T, is safe beside a lifted element,
      // whatever its right side is.
      recovery_t scratch = RECOVERY_NONE;
      recovery_t* right_recover = tuple_elem_recover;

      if((right_recover != NULL) && sendable(type, opt))
        right_recover = &scratch;

      ast_t* r_right = recover_type_inner(right, right_cap, pos, opt,
        right_recover, check_bare, bare_deferred);

      if(r_right == NULL)
        return NULL;

      return ast_from_arrow(type, left, r_right);
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return type;

    default: {}
  }

  pony_assert(0);
  return NULL;
}

ast_t* recover_type_checked(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, bare_deferred_info_t* bare_deferred)
{
  bare_deferred_clear(bare_deferred);

  return recover_type_inner(type, cap, pos, opt, NULL, true, bare_deferred);
}

ast_t* recover_type(ast_t* type, token_id cap, ast_t* pos, pass_opt_t* opt)
{
  return recover_type_checked(type, cap, pos, opt, NULL);
}

// What a chain does to a receiver: `cap` and `eph` are the least capability
// that covers everything the receiver can be afterwards. `weakened` is false
// when no method weakens a receiver that is an iso^ or a trn^. `aliased` is
// true when a method can move a receiver that is an iso or a trn out of where
// the call read it. If `weakened` is true, `cap` covers an alias of that
// receiver too.
typedef struct chain_result_t
{
  token_id cap;
  token_id eph;
  bool weakened;
  bool aliased;
} chain_result_t;

// Add one capability that the receiver can have before the chain, and the
// capabilities that the methods can leave it with.
static void chain_result_add(chain_result_t* result, token_id cap,
  token_id eph, const token_id* fun_caps, int fun_count, bool keep_unique)
{
  cap_aliasing(&cap, &eph);
  cap_lub(&result->cap, &result->eph, cap, eph);

  // A receiver that isn't ephemeral wasn't consumed, so no method weakens it.
  if((eph != TK_EPHEMERAL) || ((cap != TK_ISO) && (cap != TK_TRN)))
    return;

  for(int i = 0; i < fun_count; i++)
  {
    token_id after = fun_caps[i];

    switch(after)
    {
      case TK_ISO:
        // The body can send `this` to another actor as an iso, so only a tag is
        // safe. A trn^ can't call an iso method.
        if(cap == TK_TRN)
          continue;

        after = TK_TAG;
        break;

      case TK_TRN:
        // The body can store `this` as a val, so the receiver can't be written
        // to again.
        after = TK_BOX;
        break;

      case TK_REF:
        if(keep_unique)
          continue;
        break;

      case TK_BOX:
        // A trn^ stays writable next to a box.
        if(keep_unique || (cap == TK_TRN))
          continue;
        break;

      case TK_VAL:
        break;

      case TK_TAG:
        continue;

      default:
        pony_assert(0);
    }

    result->weakened = true;
    cap_lub(&result->cap, &result->eph, after, TK_NONE);
  }
}

// Whether a method can move a receiver with this capability out of where the
// call read it.
static bool chain_can_move(token_id cap, token_id eph, chain_keep_t keep)
{
  cap_aliasing(&cap, &eph);

  // An ephemeral receiver isn't there any more.
  return (eph != TK_EPHEMERAL) &&
    (((cap == TK_ISO) && !keep.iso) || ((cap == TK_TRN) && !keep.trn));
}

// Add every capability that a receiver of type `type` can have. Every member of
// an intersection is a type of the same object, so what the chain does to one
// member's capability holds for all of them. That includes a member without the
// method. A valid intersection has one capability for all of its members, so
// adding that member doesn't change the result.
static void chain_result_add_type(chain_result_t* result, ast_t* type,
  const token_id* fun_caps, int fun_count, chain_keep_t keep, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        chain_result_add_type(result, child, fun_caps, fun_count, keep, opt);

      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);
      chain_result_add_type(result, unfolded, fun_caps, fun_count, keep, opt);
      ast_free_unattached(unfolded);
      return;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(!cap_series_ends_in_view(type) ||
        !cap_series_possible_caps(type, caps, ephs, &count, false) ||
        (count == 0))
      {
        cap_member_t members[CAP_MEMBERS_MAX];
        count = cap_members(type_cap(type), type_eph(type), members);

        for(int i = 0; i < count; i++)
        {
          caps[i] = members[i].cap;
          ephs[i] = members[i].eph;
        }
      }
      break;

    case TK_ARROW:
      if(!viewpoint_possible_caps(type, caps, ephs, &count, opt) ||
        (count == 0))
      {
        // The arrow's capabilities can't be listed, so assume that it can be
        // an iso^, or an iso that a method can move. A tag method accepts any
        // receiver, so with one of those, assume that it can be a tag too.
        caps[0] = TK_ISO;
        ephs[0] = TK_EPHEMERAL;
        count = 1;

        if(!keep.iso)
          result->aliased = true;

        for(int i = 0; i < fun_count; i++)
        {
          if(fun_caps[i] == TK_TAG)
          {
            caps[1] = TK_TAG;
            ephs[1] = TK_NONE;
            count = 2;
          }
        }
      }
      break;

    case TK_TUPLETYPE:
      // A tuple can't be a member of an intersection type. That error is
      // already reported, and the method that uses the type is still checked. A
      // tuple has no methods, so the other members decide.
      return;

    default:
      pony_assert(0);
      return;
  }

  pony_assert(count > 0);

  for(int i = 0; i < count; i++)
    chain_result_add(result, caps[i], ephs[i], fun_caps, fun_count,
      keep.unique);

  if(keep.iso && keep.trn)
    return;

  // A constraint such as (X trn | X ref), or an iftype, can allow fewer
  // capabilities than the set that a type parameter reference has.
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    token_id p_caps[CAP_SPLIT_MAX];
    token_id p_ephs[CAP_SPLIT_MAX];
    int p_count = 0;

    if(typeparamref_possible_caps(type, p_caps, p_ephs, &p_count))
    {
      for(int i = 0; i < p_count; i++)
        result->aliased |= chain_can_move(p_caps[i], p_ephs[i], keep);

      return;
    }
  }

  for(int i = 0; i < count; i++)
    result->aliased |= chain_can_move(caps[i], ephs[i], keep);
}

// `type` with the capability `cap` for every member.
static ast_t* chain_convert(ast_t* type, token_id cap, ast_t* pos)
{
  switch(ast_id(type))
  {
    // A tuple is only here as a member of an intersection type, which is an
    // error that is already reported.
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* c_type = ast_from(type, ast_id(type));
      ast_t* last = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* child_res = chain_convert(child, cap, pos);

        if(child_res == NULL)
        {
          ast_free_unattached(c_type);
          return NULL;
        }

        ast_list_append(c_type, &last, child_res);
      }

      return c_type;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);
      ast_t* c_type = chain_convert(unfolded, cap, pos);
      ast_free_unattached(unfolded);
      return c_type;
    }

    case TK_ARROW:
    {
      // A viewpoint over a union, an intersection, a tuple or a type alias is
      // distributed over it before it is the type of a value.
      ast_t* target = viewpoint_arrow_target(type);
      pony_assert(target != NULL);
      return chain_convert(target, cap, pos);
    }

    default:
    {
      ast_t* c_type = ast_dup(type);

      if((ast_id(c_type) == TK_TYPEPARAMREF) && cap_tracks_eph(cap))
      {
        type_convert(c_type, CAPENTRY_ALIAS, cap, cap, TK_NONE, TK_NONE, pos);
        type_set_eph(c_type, TK_NONE);
        typeparam_canonicalize_explicit_cap(c_type, pos);
      } else {
        type_convert(c_type, CAPENTRY_CHAIN, cap, TK_NONE, TK_NONE,
          type_eph(c_type), pos);
        type_set_eph(c_type, TK_NONE);
      }

      return c_type;
    }
  }
}

ast_t* chain_type(ast_t* type, const token_id* fun_caps, int fun_count,
  chain_keep_t keep, ast_t* pos, pass_opt_t* opt)
{
  // Every capability covers an iso^.
  chain_result_t result = {TK_ISO, TK_EPHEMERAL, false, false};
  chain_result_add_type(&result, type, fun_caps, fun_count, keep, opt);

  if(!result.weakened)
  {
    ast_t* c_type = ast_dup(type);

    if(!result.aliased)
      return c_type;

    ast_t* aliased = alias_keep_ephemeral(c_type, opt);

    if(aliased != c_type)
      ast_free_unattached(c_type);

    return aliased;
  }

  return chain_convert(type, result.cap, pos);
}

// `seen` has the aliases that were already tested. The first type that isn't
// sendable ends the search, so each alias needs one test.
static bool sendable_walk(ast_t* type, alias_memo_t** seen, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      // Test each element.
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(!sendable_walk(child, seen, opt))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(!cap_series_ends_in_view(type))
        return cap_sendable(type_cap(type));
      /* fall through */

    case TK_ARROW:
    {
      // Every capability the viewpoint can give has to be sendable. The upper
      // bound isn't enough: box->(A #any) upper-bounds to tag, but is A box
      // when A is ref.
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(type, caps, ephs,
        &count, opt) || (count == 0))
        return false;

      for(int i = 0; i < count; i++)
      {
        if(!cap_sendable(caps[i]))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return true;

      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      alias_memo_add(seen, type, NULL);
      bool ok = sendable_walk(unfolded, seen, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
    case TK_COMPILE_INTRINSIC:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

bool is_type_sendable(ast_t* type, pass_opt_t* opt)
{
  alias_memo_t* seen = NULL;
  bool ok = sendable_walk(type, &seen, opt);
  alias_memo_free(seen);
  return ok;
}

bool sendable(ast_t* type, pass_opt_t* opt)
{
  if(is_type_sendable(type, opt))
    return true;

  ast_t* folded = fold_as_value(type, opt);

  if(folded == type)
    return false;

  bool ok = is_type_sendable(folded, opt);
  ast_free_unattached(folded);
  return ok;
}

#define STRIP_MAX_DEPTH 32

// An alias reference that is being unfolded.
typedef struct strip_link_t
{
  ast_t* ref;
  const struct strip_link_t* parent;
} strip_link_t;

// Whether strip_ephemeral would remove something from `type`. This reads the
// bodies of aliases as they are written, each alias once for each distinct
// reference to it, so it doesn't unfold any.
static bool has_strippable(ast_t* type, alias_memo_t** seen)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      // The iso^ and trn^ of #send* and #any* aren't in the ephemerality.
      pony_assert(!is_cap_star(type_cap(type)) ||
        cap_series_owns_eph(type));

      if(((type_eph(type) == TK_EPHEMERAL) && cap_tracks_eph(type_cap(type))) ||
        (cap_series_owns_eph(type) &&
        cap_series_needs_eph_op(type, CAP_EPH_STRIP)))
        return true;

      if(ast_id(type) != TK_TYPEALIASREF)
        break;

      if(*seen == NULL)
        *seen = alias_memo_create();

      const void* known;

      if(!alias_memo_get(*seen, type, &known))
      {
        alias_memo_put(*seen, type, NULL);
        ast_t* body = typealias_body((ast_t*)ast_data(type));

        if((body != NULL) && has_strippable(body, seen))
          return true;
      }
      break;
    }

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(has_strippable(child, seen))
      return true;
  }

  return false;
}

static bool has_strippable_ephemeral(ast_t* type)
{
  alias_memo_t* seen = NULL;
  bool r = has_strippable(type, &seen);

  if(seen != NULL)
    alias_memo_free(seen);

  return r;
}

static ast_t* strip_type(ast_t* type, const strip_link_t* links, size_t depth);

// Replaces each child of `parent` with a stripped copy.
static bool strip_children(ast_t* parent, const strip_link_t* links,
  size_t depth)
{
  for(ast_t* child = ast_child(parent); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* stripped = strip_type(child, links, depth + 1);

    if(stripped == NULL)
      return false;

    ast_replace(&child, stripped);
  }

  return true;
}

static ast_t* strip_type(ast_t* type, const strip_link_t* links, size_t depth)
{
  if(!has_strippable_ephemeral(type))
    return ast_dup(type);

  if(depth >= STRIP_MAX_DEPTH)
    return NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    for(const strip_link_t* l = links; l != NULL; l = l->parent)
    {
      if(type_assume_same(l->ref, type, true))
        return NULL;
    }

    // Unfold first, because an alias can use `^`: with
    // `type Aliased[A] is A!`, Aliased[C iso^] is C iso, not C iso!.
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return NULL;

    strip_link_t link = {type, links};
    ast_t* stripped = strip_type(unfolded, &link, depth + 1);
    ast_free_unattached(unfolded);
    return stripped;
  }

  ast_t* copy = ast_dup(type);
  bool ok = true;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      ok = strip_children(ast_childidx(copy, 2), links, depth);
      // fall through

    case TK_TYPEPARAMREF:
      if(cap_series_owns_eph(copy))
        ok = ok && (!cap_series_needs_eph_op(copy, CAP_EPH_STRIP) ||
          type_apply_eph(copy, CAP_EPH_STRIP, copy));
      else if(type_eph(copy) == TK_EPHEMERAL)
        type_set_eph(copy, TK_NONE);
      break;

    case TK_ARROW:
    {
      // Only the right side: `iso^->box` is `val`, and `iso->box` is `tag`.
      ast_t* right = ast_childidx(copy, 1);
      ast_t* stripped = strip_type(right, links, depth + 1);
      ok = stripped != NULL;

      if(ok)
        ast_replace(&right, stripped);
      break;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      ok = strip_children(copy, links, depth);
      break;

    default: {}
  }

  if(ok)
    return copy;

  ast_free_unattached(copy);
  return NULL;
}

// A copy of `type` after consume_type with `cap`. consume_type gives NULL for
// an intersection that no value can have, such as `(A iso & A ref)`. This
// changes the members of one too.
static ast_t* consume_each(ast_t* type, token_id cap, pass_opt_t* opt)
{
  ast_t* consumed = consume_type(type, cap, true, NULL, opt);

  if(consumed == type)
    return ast_dup(type);

  if(consumed != NULL)
    return consumed;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* r_type = ast_from(type, ast_id(type));

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        ast_append(r_type, consume_each(child, cap, opt));

      return r_type;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return ast_dup(type);

      ast_t* r_type = consume_each(unfolded, cap, opt);
      ast_free_unattached(unfolded);
      return r_type;
    }

    default:
      return ast_dup(type);
  }
}

ast_t* apply_eph_changes(ast_t* type, ast_t* from, pass_opt_t* opt)
{
  cap_eph_op_t ops[CAP_EPH_OPS_MAX];
  int count = cap_series_eph_ops(from, ops);
  ast_t* result = ast_dup(type);

  for(int i = 0; i < count; i++)
  {
    ast_t* next = NULL;

    switch(ops[i])
    {
      case CAP_EPH_ALIAS:
        next = alias(result, opt);
        break;

      case CAP_EPH_ALIAS_KEEP_EPH:
        next = alias_keep_ephemeral(result, opt);
        break;

      case CAP_EPH_CONSUME:
        next = consume_each(result, TK_NONE, opt);
        break;

      case CAP_EPH_UNALIAS:
        next = consume_each(result, TK_ALIASED, opt);
        break;

      case CAP_EPH_STRIP:
        next = strip_ephemeral(result);
        break;
    }

    // NULL is for a type alias that can't be unfolded, or that nests too deep.
    if((next != NULL) && (next != result))
    {
      ast_free_unattached(result);
      result = next;
    }
  }

  return result;
}

ast_t* strip_ephemeral(ast_t* type)
{
  return strip_type(type, NULL, 0);
}
