#include "tracemode.h"
#include "../type/cap.h"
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

int trace_cap_mode(token_id cap)
{
  trace_caps_t caps = {false, false, false, false};
  trace_caps_add(&caps, cap);
  return trace_caps_mode(&caps);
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
  bool any_mutable = false;

  for(size_t i = 0; i < count; i++)
    any_mutable = any_mutable || (modes[i] == PONY_TRACE_MUTABLE);

  if(!any_mutable)
    return;

  for(size_t i = 0; i < count; i++)
  {
    if(modes[i] == PONY_TRACE_IMMUTABLE)
      modes[i] = PONY_TRACE_MUTABLE;
  }
}
