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

      if(!parts.local && !parts.val && !parts.unique)
        return TK_TAG;

      if(!parts.local && !parts.unique)
        return TK_VAL;

      if(!parts.local && !parts.val)
        return TK_ISO;

      return TK_REF;
    }

    default: {}
  }

  pony_assert(0);
  return TK_NONE;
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
