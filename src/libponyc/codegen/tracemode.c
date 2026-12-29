#include "tracemode.h"
#include "../type/cap.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../../libponyrt/pony.h"
#include "ponyassert.h"
#include <string.h>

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
      trace_caps_t parts = {false, false, false, false, false};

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


token_id trace_isect_cap(const trace_caps_t* parts)
{
  if(!parts->ref && !parts->unique)
    return parts->box ? TK_BOX : (parts->val ? TK_VAL : TK_TAG);

  if(!parts->ref && !parts->box && !parts->val)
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
      caps->ref = true;
      return;

    case TK_BOX:
      caps->box = true;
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

bool trace_caps_none(const trace_caps_t* caps)
{
  return !caps->tag && !caps->ref && !caps->box && !caps->val &&
    !caps->unique;
}

int trace_caps_mode(const trace_caps_t* caps)
{
  // With no capability, neither mode is safe: opaque can free fields that
  // code reads, and mutable can read another actor's object.
  if(trace_caps_none(caps))
  {
    pony_assert(0);
    return PONY_TRACE_OPAQUE;
  }

  if(caps->tag)
    return PONY_TRACE_OPAQUE;

  if(caps->ref || caps->box)
    return PONY_TRACE_MUTABLE;

  if(caps->val)
    return PONY_TRACE_IMMUTABLE;

  return PONY_TRACE_MUTABLE;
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

// Whether a member from holder_members is a tuple or an intersection with one.
static bool has_tuple_part(ast_t* member)
{
  if(ast_id(member) == TK_ISECTTYPE)
  {
    for(ast_t* p = ast_child(member); p != NULL; p = ast_sibling(p))
    {
      if(ast_id(p) == TK_TUPLETYPE)
        return true;
    }

    return false;
  }

  return ast_id(member) == TK_TUPLETYPE;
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

bool trace_tuple_may_be_mutable(ast_t* tuple, pass_opt_t* opt)
{
  pony_assert(ast_id(tuple) == TK_TUPLETYPE);
  bool found = false;

  for(ast_t* elem = ast_child(tuple); (elem != NULL) && !found;
    elem = ast_sibling(elem))
  {
    ast_t* members = ast_from(elem, TK_UNIONTYPE);
    holder_members(elem, members);

    for(ast_t* m = ast_child(members); (m != NULL) && !found;
      m = ast_sibling(m))
    {
      if(has_tuple_part(m))
        continue;

      token_id cap = trace_member_cap(m);
      found = (cap != TK_VAL) && (cap != TK_TAG);
    }

    ast_free_unattached(members);

    if(found)
      break;

    ast_t* tuples;
    ast_t* ifaces;
    trace_holder_split(elem, &tuples, &ifaces, opt);

    for(ast_t* x = ast_child(tuples); (x != NULL) && !found;
      x = ast_sibling(x))
      found = trace_tuple_may_be_mutable(x, opt);

    ast_free_unattached(tuples);
    ast_free_unattached(ifaces);
  }

  return found;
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

// Whether the row matches when only the checks of rows a, b and d hold.
static bool matches_with(const trace_row_t* rows, size_t row, size_t a,
  size_t b, size_t d)
{
  for(size_t i = 0; i < rows[row].check_count; i++)
  {
    size_t check = rows[row].checks[i];

    if(!has_check(&rows[a], check) && !has_check(&rows[b], check) &&
      !has_check(&rows[d], check))
      return false;
  }

  return true;
}

static void add_leaf(trace_leaf_t* to, const trace_leaf_t* from)
{
  to->caps.tag |= from->caps.tag;
  to->caps.ref |= from->caps.ref;
  to->caps.box |= from->caps.box;
  to->caps.val |= from->caps.val;
  to->caps.unique |= from->caps.unique;

  if((from->unique_level != 0) &&
    ((to->unique_level == 0) || (from->unique_level < to->unique_level)))
    to->unique_level = from->unique_level;

  if(from->mutable_level > to->mutable_level)
    to->mutable_level = from->mutable_level;
}

// The trace mode of the object when only the checks of rows a, b and d hold.
static int matching_mode(const trace_row_t* rows, size_t count, size_t a,
  size_t b, size_t d)
{
  trace_leaf_t sum;
  memset(&sum, 0, sizeof(trace_leaf_t));

  for(size_t i = 0; i < count; i++)
  {
    if(matches_with(rows, i, a, b, d))
      add_leaf(&sum, &rows[i].leaf);
  }

  int mode = trace_caps_mode(&sum.caps);

  // See trace_tuple_may_be_mutable.
  if((mode == PONY_TRACE_IMMUTABLE) && (sum.unique_level != 0) &&
    (sum.unique_level <= sum.mutable_level))
    return PONY_TRACE_MUTABLE;

  return mode;
}

// This compares each row R without `only_with_other` with each other row. It
// also compares R and a second row together with each other row, if the second
// row has `only_with_other` and a `unique_level`. Such a row can be half of an
// upgrade, but a comparison doesn't start from it.
//
// Why that's enough: "R alone" means that only R's checks hold. Then each row
// that needs no other checks matches too. In a set of answers that a value can
// have, a row R without `only_with_other` matches. If there's no conflict, R
// alone gives the same mode as the whole set. Any two such sets are part of a
// third one that has all their checks, so all of them give the same mode.
//
// The mode of the set comes from one of these. Adding the named rows to R gives
// the mode of the set, so if R alone gives another mode, there's a conflict.
//
// - A row with `tag` matches: R and that row.
// - Otherwise, a row with `ref` or `box` matches: R and that row.
// - Otherwise, a row with `val` matches, and a row U with a `unique_level` and
//   a row M with a `mutable_level` upgrade the object: R, U and M. If R and U,
//   or R and M, already give another mode than R, that's the conflict.
//   Otherwise, R alone, R with U and R with M make the object immutable. If U
//   has `only_with_other`, the three rows are compared. If not, and U alone
//   makes the object mutable, U and R are the conflict. If U alone makes it
//   immutable, U and M are.
// - Otherwise, a row with `val` matches: R and that row.
// - Otherwise, all rows that match have only `iso` or `trn`, and so does R.
void trace_row_conflicts(const trace_row_t* rows, size_t count,
  trace_conflict_fn fn, void* arg)
{
  for(size_t i = 0; i < count; i++)
  {
    if(rows[i].only_with_other)
      continue;

    for(size_t second = 0; second < count; second++)
    {
      if((second != i) && (!rows[second].only_with_other ||
        (rows[second].leaf.unique_level == 0)))
        continue;

      int mode = matching_mode(rows, count, i, second, second);

      for(size_t other = 0; other < count; other++)
      {
        if(matching_mode(rows, count, i, second, other) != mode)
          fn(arg, i, second, other);
      }
    }
  }
}
