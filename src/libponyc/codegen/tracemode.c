#include "tracemode.h"
#include "../type/cap.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../../libponyrt/pony.h"
#include "ponyassert.h"

// Adds the capabilities of the non-tag parts of an intersection.
static bool add_isect_parts(trace_caps_t* parts, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      token_id cap = cap_single(type);

      if(cap != TK_TAG)
        trace_caps_add(parts, cap);

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = add_isect_parts(parts, unfolded);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ISECTTYPE:
      for(ast_t* part = ast_child(type); part != NULL;
        part = ast_sibling(part))
      {
        if(!add_isect_parts(parts, part))
          return false;
      }

      return true;

    default: {}
  }

  return false;
}

token_id trace_member_cap(ast_t* member)
{
  switch(ast_id(member))
  {
    case TK_NOMINAL:
      return cap_single(member);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(member);

      if(unfolded == NULL)
        break;

      token_id cap = trace_member_cap(unfolded);
      ast_free_unattached(unfolded);
      return cap;
    }

    case TK_ISECTTYPE:
    {
      // A value of an intersection has every part's type, so code can take it
      // out through any part. So the capability comes from the non-tag parts.
      trace_caps_t parts = {false, false, false, false};

      if(!add_isect_parts(&parts, member))
        break;

      return trace_isect_cap(&parts);
    }

    default: {}
  }

  pony_assert(0);
  return TK_NONE;
}

token_id trace_nullable_target_cap(token_id outer, token_id target)
{
  switch(outer)
  {
    case TK_TAG:
      return TK_TAG;

    // Through a val, iso^ or trn^ viewpoint or recover val, code can read the
    // target as val. The collector traces the field under its declared box
    // type, and box->iso is tag, so an opaque trace would free fields that
    // code reads.
    case TK_BOX:
      if(target == TK_ISO)
        return TK_BOX;
      break;

    // Code can write the target through ref aliases of the NullablePointer.
    // Next to a val member, iso or trn would give an immutable trace, and ref
    // gives a mutable one.
    case TK_REF:
      if((target == TK_ISO) || (target == TK_TRN))
        return TK_REF;
      break;

    default: {}
  }

  // Otherwise, code reads the target, after it consumes the NullablePointer,
  // with the ephemeral viewpoint outer^->target.
  token_id cap = target;
  token_id eph = TK_NONE;

  if(!cap_view_upper(outer, TK_EPHEMERAL, &cap, &eph))
  {
    // Only a capability set fails here, and none is left after reification.
    pony_assert(0);
    return TK_TAG;
  }

  return cap;
}

bool trace_isect_has_union_part(ast_t* type)
{
  pony_assert(ast_id(type) == TK_ISECTTYPE);

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    switch(ast_id(child))
    {
      case TK_UNIONTYPE:
        return true;

      case TK_ISECTTYPE:
        if(trace_isect_has_union_part(child))
          return true;
        break;

      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(child);

        if(unfolded == NULL)
          break;

        bool r = (ast_id(unfolded) == TK_UNIONTYPE) ||
          ((ast_id(unfolded) == TK_ISECTTYPE) &&
            trace_isect_has_union_part(unfolded));
        ast_free_unattached(unfolded);

        if(r)
          return true;
        break;
      }

      default: {}
    }
  }

  return false;
}

token_id trace_isect_cap(const trace_caps_t* parts)
{
  if(!parts->local && !parts->val && !parts->unique)
    return TK_TAG;

  if(!parts->local && !parts->unique)
    return TK_VAL;

  if(!parts->local && !parts->val)
    return TK_ISO;

  return TK_REF;
}

void trace_caps_add(trace_caps_t* caps, token_id cap)
{
  switch(cap)
  {
    case TK_TAG:
      caps->tag = true;
      return;

    case TK_REF:
    case TK_BOX:
      caps->local = true;
      return;

    case TK_VAL:
      caps->val = true;
      return;

    case TK_ISO:
    case TK_TRN:
      caps->unique = true;
      return;

    default: {}
  }

  pony_assert(0);
  caps->tag = true;
}

int trace_caps_mode(const trace_caps_t* caps)
{
  // With no capability, neither mode is safe: opaque can free fields that
  // code reads, and mutable can read another actor's object.
  if(!(caps->tag || caps->local || caps->val || caps->unique))
  {
    pony_assert(0);
    return PONY_TRACE_OPAQUE;
  }

  if(caps->tag)
    return PONY_TRACE_OPAQUE;

  if(caps->local)
    return PONY_TRACE_MUTABLE;

  if(caps->val)
    return PONY_TRACE_IMMUTABLE;

  return PONY_TRACE_MUTABLE;
}

void trace_unique_tuple_modes(int* modes, size_t count)
{
  for(size_t i = 0; i < count; i++)
  {
    if(modes[i] == PONY_TRACE_IMMUTABLE)
      modes[i] = PONY_TRACE_MUTABLE;
  }
}

// Appends to `out` the members of `type` with unions flattened, aliases
// unfolded and intersections distributed over unions. Each member appended
// is a nominal, a tuple, or a TK_ISECTTYPE whose parts are nominals or
// tuples. Any other type is left out.
static void holder_members(ast_t* type, ast_t* out)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TUPLETYPE:
      ast_append(out, ast_dup(type));
      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
      {
        holder_members(unfolded, out);
        ast_free_unattached(unfolded);
      }
      return;
    }

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        holder_members(child, out);
      return;

    case TK_ISECTTYPE:
    {
      // Each combination so far is a TK_ISECTTYPE of the parts chosen.
      ast_t* combos = ast_from(type, TK_UNIONTYPE);
      ast_append(combos, ast_from(type, TK_ISECTTYPE));

      for(ast_t* part = ast_child(type); part != NULL;
        part = ast_sibling(part))
      {
        ast_t* choices = ast_from(type, TK_UNIONTYPE);
        holder_members(part, choices);
        ast_t* next = ast_from(type, TK_UNIONTYPE);

        for(ast_t* combo = ast_child(combos); combo != NULL;
          combo = ast_sibling(combo))
        {
          for(ast_t* choice = ast_child(choices); choice != NULL;
            choice = ast_sibling(choice))
          {
            ast_t* joined = ast_dup(combo);

            if(ast_id(choice) == TK_ISECTTYPE)
            {
              for(ast_t* p = ast_child(choice); p != NULL; p = ast_sibling(p))
                ast_append(joined, ast_dup(p));
            } else {
              ast_append(joined, ast_dup(choice));
            }

            ast_append(next, joined);
          }
        }

        ast_free_unattached(choices);
        ast_free_unattached(combos);
        combos = next;
      }

      for(ast_t* combo = ast_child(combos); combo != NULL;
        combo = ast_sibling(combo))
      {
        if(ast_childcount(combo) == 1)
          ast_append(out, ast_dup(ast_child(combo)));
        else
          ast_append(out, ast_dup(combo));
      }

      ast_free_unattached(combos);
      return;
    }

    default: {}
  }
}

static bool is_empty_interface(ast_t* type, pass_opt_t* opt)
{
  return (ast_id(type) == TK_NOMINAL) &&
    (ast_id((ast_t*)ast_data(type)) == TK_INTERFACE) &&
    is_top_type(type, true, opt);
}

// Adds one member from holder_members to `tuples` or `ifaces`, or leaves it
// out.
static void split_member(ast_t* member, ast_t* tuples, ast_t* ifaces,
  pass_opt_t* opt)
{
  switch(ast_id(member))
  {
    case TK_TUPLETYPE:
      ast_append(tuples, ast_dup(member));
      return;

    case TK_NOMINAL:
      if(is_empty_interface(member, opt))
        ast_append(ifaces, ast_dup(member));
      return;

    case TK_ISECTTYPE:
    {
      ast_t* tuple = NULL;
      size_t arity = 0;

      for(ast_t* part = ast_child(member); part != NULL;
        part = ast_sibling(part))
      {
        if(ast_id(part) == TK_TUPLETYPE)
        {
          if(tuple == NULL)
          {
            tuple = part;
            arity = ast_childcount(part);
          } else if(ast_childcount(part) != arity) {
            return;
          }
        } else if(!is_empty_interface(part, opt)) {
          return;
        }
      }

      if(tuple == NULL)
      {
        ast_append(ifaces, ast_dup(member));
        return;
      }

      // Element j of the result is the intersection of element j of each
      // tuple part and every interface part.
      ast_t* result = ast_from(tuple, TK_TUPLETYPE);

      for(size_t j = 0; j < arity; j++)
      {
        ast_t* elem = ast_from(tuple, TK_ISECTTYPE);

        for(ast_t* part = ast_child(member); part != NULL;
          part = ast_sibling(part))
        {
          if(ast_id(part) == TK_TUPLETYPE)
            ast_append(elem, ast_dup(ast_childidx(part, j)));
          else
            ast_append(elem, ast_dup(part));
        }

        ast_append(result, elem);
      }

      ast_append(tuples, result);
      return;
    }

    default: {}
  }
}

void trace_holder_split(ast_t* holder, ast_t** tuples, ast_t** ifaces,
  pass_opt_t* opt)
{
  ast_t* members = ast_from(holder, TK_UNIONTYPE);
  holder_members(holder, members);
  *tuples = ast_from(holder, TK_UNIONTYPE);
  *ifaces = ast_from(holder, TK_UNIONTYPE);

  for(ast_t* member = ast_child(members); member != NULL;
    member = ast_sibling(member))
    split_member(member, *tuples, *ifaces, opt);

  ast_free_unattached(members);
}

static bool has_check(const trace_row_t* row, size_t check)
{
  for(size_t i = 0; i < row->check_count; i++)
  {
    if(row->checks[i] == check)
      return true;
  }

  return false;
}

// Whether the row matches when only the checks of `a` and `b` hold.
static bool matches_with(const trace_row_t* row, const trace_row_t* a,
  const trace_row_t* b)
{
  for(size_t i = 0; i < row->check_count; i++)
  {
    if(!has_check(a, row->checks[i]) && !has_check(b, row->checks[i]))
      return false;
  }

  return true;
}

static void add_leaf(trace_leaf_t* to, const trace_leaf_t* from)
{
  to->caps.tag |= from->caps.tag;
  to->caps.local |= from->caps.local;
  to->caps.val |= from->caps.val;
  to->caps.unique |= from->caps.unique;
  to->unique_tuple |= from->unique_tuple;
}

// The trace mode of the object when only the checks of `a` and `b` hold.
static int matching_mode(const trace_row_t* rows, size_t count,
  const trace_row_t* a, const trace_row_t* b)
{
  trace_leaf_t sum = {{false, false, false, false}, false};

  for(size_t i = 0; i < count; i++)
  {
    if(matches_with(&rows[i], a, b))
      add_leaf(&sum, &rows[i].leaf);
  }

  int mode = trace_caps_mode(&sum.caps);

  if(sum.unique_tuple)
    trace_unique_tuple_modes(&mode, 1);

  return mode;
}

// Why it's enough to compare two rows at a time: if some answers give the
// object another mode than it has if all checks hold, this function returns
// true for some two rows.
//
// For a set of answers, one of the rows that match decides the mode: the first
// that has `tag`, then `ref`, `box` or `unique_tuple`, then `val`, then `iso`
// or `trn`. If only that row's checks hold, fewer rows match, but it still
// does, so the mode stays the same.
//
// Let A be the row that decides for the given answers, and B the row that
// decides if all checks hold. With only A's checks, the mode is that of the
// given answers. With the checks of A and B, it's that of all checks. The two
// modes differ, so the function returns true for A and B.
bool trace_row_changes(const trace_row_t* rows, size_t count, size_t index,
  size_t other)
{
  return matching_mode(rows, count, &rows[index], &rows[index]) !=
    matching_mode(rows, count, &rows[index], &rows[other]);
}
