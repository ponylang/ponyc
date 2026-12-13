#include "cap.h"
#include "typealias.h"
#include "../ast/ast.h"
#include "../ast/token.h"
#include "../ast/lexer.h"
#include "../ast/lexint.h"
#include "../ast/astbuild.h"
#include "viewpoint.h"
#include "ponyassert.h"

// The resulting eph will always be TK_EPHEMERAL or TK_NONE.
void cap_aliasing(token_id* cap, token_id* eph)
{
  switch(*eph)
  {
    case TK_EPHEMERAL:
      switch(*cap)
      {
        case TK_ISO:
        case TK_TRN:
        case TK_CAP_SEND:
        case TK_CAP_ANY:
          break;

        default:
          // Everything else unaliases as itself, so use TK_NONE.
          *eph = TK_NONE;
      }
      break;

    case TK_ALIASED:
      switch(*cap)
      {
        case TK_ISO:
          // Alias as tag.
          *cap = TK_TAG;
          break;

        case TK_TRN:
          // Alias as box.
          *cap = TK_BOX;
          break;

        case TK_CAP_SEND:
          // Alias as #share.
          *cap = TK_CAP_SHARE;
          break;

        case TK_CAP_ANY:
          // Alias as #alias.
          *cap = TK_CAP_ALIAS;
          break;

        default: {}
      }

      *eph = TK_NONE;
      break;

    default: {}
  }
}

bool is_cap_sub_cap(token_id sub, token_id subalias, token_id super,
  token_id supalias)
{
  // Transform the cap based on the aliasing info.
  cap_aliasing(&sub, &subalias);
  cap_aliasing(&super, &supalias);

  if(supalias == TK_EPHEMERAL)
  {
    // Sub must be ephemeral.
    if(subalias != TK_EPHEMERAL)
      return false;
  }

  if(super == TK_TAG)
    return true;

  if (subalias == TK_EPHEMERAL)
  {
    switch(sub)
    {
      case TK_ISO:
        return true;
      case TK_TRN:
        switch(super)
        {
          case TK_TRN:
          case TK_REF:
          case TK_VAL:
          case TK_BOX:
          case TK_CAP_READ:  // {ref, val, box}
          case TK_CAP_SHARE: // {val, tag}
          case TK_CAP_ALIAS: // {ref, val, box, tag}
            return true;

          case TK_ISO:
          case TK_CAP_SEND:  // {iso, val, tag}
          case TK_CAP_ANY:   // {iso, trn, ref, val, box, tag}
            return false;

          default: pony_assert(0);
        }
      default: {}
    }
    // fall through
  }

  // Every possible instantiation of sub must be a subtype of every possible
  // instantiation of super.
  switch(sub)
  {
    case TK_ISO:
      // tag and iso^ handled above
      return (super == TK_ISO);

    case TK_TRN:
      switch(super)
      {
        case TK_TRN:
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    case TK_REF:
      switch(super)
      {
        case TK_REF:
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    case TK_VAL:
      switch(super)
      {
        case TK_VAL:
        case TK_BOX:
        case TK_CAP_SHARE: // {val, tag}
          return true;

        default: {}
      }
      break;

    case TK_BOX:
    case TK_CAP_READ: // {ref, val, box}
      switch(super)
      {
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    default: {}
  }

  return false;
}

bool is_cap_sub_cap_constraint(token_id sub, token_id subalias, token_id super,
  token_id supalias)
{
  // Transform the cap based on the aliasing info.
  cap_aliasing(&sub, &subalias);
  cap_aliasing(&super, &supalias);

  if(supalias == TK_EPHEMERAL)
  {
    // Sub must be ephemeral.
    if(subalias != TK_EPHEMERAL)
      return false;
  }

  if((sub == super) || (super == TK_CAP_ANY))
    return true;

  // Every possible instantiation of sub must be a member of the set of every
  // possible instantiation of super.
  switch(super)
  {
    case TK_CAP_READ: // {ref, val, box}
      switch(sub)
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    case TK_CAP_SHARE: // {val, tag}
      switch(sub)
      {
        case TK_VAL:
        case TK_TAG:
          return true;

        default: {}
      }
      break;

    case TK_CAP_SEND: // {iso, val, tag}
      switch(sub)
      {
        case TK_ISO:
        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SHARE: // {val, tag}
          return true;

        default: {}
      }
      break;

    case TK_CAP_ALIAS: // {ref, val, box, tag}
      switch(sub)
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
        case TK_CAP_READ:  // {ref, val, box}
        case TK_CAP_SHARE: // {val, tag}
          return true;

        default: {}
      }
      break;

    default: {}
  }

  return false;
}

bool is_cap_sub_cap_bound(token_id sub, token_id subalias, token_id super,
  token_id supalias)
{
  // Transform the cap based on the aliasing info.
  cap_aliasing(&sub, &subalias);
  cap_aliasing(&super, &supalias);

  if(supalias == TK_EPHEMERAL)
  {
    // Sub must be ephemeral.
    if(subalias != TK_EPHEMERAL)
      return false;
  }

  if((sub == super) || (super == TK_TAG))
    return true;

  if (subalias == TK_EPHEMERAL)
  {
    switch(sub)
    {
      case TK_ISO:
        return true;
      case TK_TRN:
        switch(super)
        {
          case TK_TRN:
          case TK_REF:
          case TK_VAL:
          case TK_BOX:
          case TK_CAP_READ:  // {ref, val, box}
          case TK_CAP_SHARE: // {val, tag}
          case TK_CAP_ALIAS: // {ref, val, box, tag}
            return true;

          case TK_ISO:
          case TK_CAP_SEND:  // {iso, val, tag}
          case TK_CAP_ANY:   // {iso, trn, ref, val, box, tag}
            return false;

          default: pony_assert(0);
        }
      default: {}
    }
    // fall through
  }

  // Sub and super share the same initial bounds.
  //
  // If either rcap is a specific/singular capability, use the same rule
  // as in is_cap_sub_cap: every possible instantiation of sub must be a
  // subtype of every possible instantiation of super.
  //
  // If both rcaps are generic/set capabilities, use the following rule:
  // every instantiation of the super rcap must be a supertype of some
  // instantiation of the sub rcap (but not necessarily the same instantiation
  // of the sub rcap).
  switch(sub)
  {
    case TK_ISO:
      // tag and iso^ handled above
      return (super == TK_ISO);

    case TK_TRN:
      switch(super)
      {
        case TK_TRN:
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    case TK_REF:
      switch(super)
      {
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    case TK_VAL:
      switch(super)
      {
        case TK_BOX:
        case TK_CAP_SHARE: // {val, tag}
          return true;

        default: {}
      }
      break;

    case TK_CAP_READ: // {ref, val, box}
      switch(super)
      {
        case TK_BOX:
        case TK_CAP_SHARE: // {val, tag}
        case TK_CAP_ALIAS: // {ref, val, box, tag}
          return true;

        default: {}
      }
      break;

    case TK_CAP_SEND: // {iso, val, tag}
      switch(super)
      {
        case TK_CAP_READ:  // {ref, val, box}
        case TK_CAP_SHARE: // {val, tag}
        case TK_CAP_ALIAS: // {ref, val, box, tag}
        case TK_CAP_ANY:   // {iso, trn, ref, val, box, tag}
          return true;

        default: {}
      }
      break;

    case TK_CAP_ALIAS: // {ref, val, box, tag}
      switch(super)
      {
        case TK_CAP_READ:  // {ref, val, box}
        case TK_CAP_SHARE: // {val, tag}
          return true;

        default: {}
      }
      break;

    case TK_CAP_ANY: // {iso, trn, ref, val, box, tag}
      switch(super)
      {
        case TK_CAP_READ:  // {ref, val, box}
        case TK_CAP_SHARE: // {val, tag}
        case TK_CAP_SEND:  // {iso, val, tag}
        case TK_CAP_ALIAS: // {ref, val, box, tag}
          return true;

        default: {}
      }
      break;

    default: {}
  }

  return false;
}

bool is_cap_alias_compat_cap(token_id a, token_id b)
{
  if((a == TK_TAG) || (b == TK_TAG))
    return true;

  switch(a)
  {
    case TK_ISO:
      return false;

    case TK_TRN:
      return b == TK_BOX;

    case TK_REF:
      return (b == TK_REF) || (b == TK_BOX);

    case TK_VAL:
      return (b == TK_VAL) || (b == TK_BOX);

    case TK_BOX:
      return (b == TK_TRN) || (b == TK_REF) || (b == TK_VAL) || (b == TK_BOX);

    default:
      // Not a concrete capability.
      return false;
  }
}

bool is_cap_compat_cap(token_id left_cap, token_id left_eph,
  token_id right_cap, token_id right_eph, bool allow_ephemeral)
{
  // Transform the cap based on the aliasing info.
  cap_aliasing(&left_cap, &left_eph);
  cap_aliasing(&right_cap, &right_eph);

  if(!allow_ephemeral &&
    ((left_eph == TK_EPHEMERAL) || (right_eph == TK_EPHEMERAL)))
    return false;

  if((left_cap == TK_TAG) || (right_cap == TK_TAG))
    return true;

  // We assume that generic cap constraints came from the same source,
  // as with is_cap_sub_cap_constraint.
  switch(left_cap)
  {
    // special-case to keep current behavior
    // but this is a hack and is part of generic unsoundness
    // see: https://github.com/ponylang/ponyc/issues/1931
    case TK_CAP_ANY:
      switch(right_cap)
      {
        case TK_CAP_ANY:
          return true;

        case TK_CAP_ALIAS:
          return true; // same source, and any cap is compatible with its own alias

        default: {}
      }
      break;

    case TK_ISO:
      switch(right_cap)
      {
        case TK_ISO:
          return true;

        default: {}
      }
      break;

    case TK_TRN:
      switch(right_cap)
      {
        case TK_TRN:
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    case TK_REF:
      switch(right_cap)
      {
        case TK_REF:
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    case TK_VAL:
      switch(right_cap)
      {
        case TK_VAL:
        case TK_BOX:
        case TK_CAP_SHARE:
          return true;

        default: {}
      }
      break;

    case TK_BOX:
      switch(right_cap)
      {
        case TK_TRN:
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_CAP_READ:
        case TK_CAP_SHARE:
        case TK_CAP_ALIAS:
          return true;

        default: {}
      }
      break;

    case TK_CAP_READ:
      switch(right_cap)
      {
        case TK_CAP_READ:
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    case TK_CAP_ALIAS:
      switch(right_cap)
      {
        case TK_CAP_ANY: // same source, and any cap is compatible with its own alias
        case TK_CAP_ALIAS:
        case TK_BOX:
          return true;

        default: {}
      }
      break;

    case TK_CAP_SEND:
      break;

    case TK_CAP_SHARE:
      switch(right_cap)
      {
        case TK_VAL:
        case TK_BOX:
        case TK_CAP_SHARE:
          return true;

        default: {}
      }
      break;

    default: {}
  }

  return false;
}

// The capability node of a type. Its id is the type's current capability.
// When the type has recorded changes, its first child is a CAPENTRY_START
// entry and the changes follow it. Once a type has recorded changes, only the
// writers in this file set the id.
static ast_t* cap_node(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return ast_childidx(type, 3);

    case TK_TYPEPARAMREF:
      return ast_childidx(type, 1);

    case TK_TYPEALIASREF:
      return ast_childidx(type, 2);

    default: {}
  }

  pony_assert(0);
  return NULL;
}

ast_t* type_cap_pos(ast_t* type)
{
  return cap_node(type);
}

int cap_set_members(token_id cap, token_id* out)
{
  switch(cap)
  {
    case TK_CAP_READ:
      out[0] = TK_REF; out[1] = TK_VAL; out[2] = TK_BOX;
      return 3;

    case TK_CAP_SEND:
      out[0] = TK_ISO; out[1] = TK_VAL; out[2] = TK_TAG;
      return 3;

    case TK_CAP_SHARE:
      out[0] = TK_VAL; out[1] = TK_TAG;
      return 2;

    case TK_CAP_ALIAS:
      out[0] = TK_REF; out[1] = TK_VAL; out[2] = TK_BOX; out[3] = TK_TAG;
      return 4;

    case TK_CAP_ANY:
      out[0] = TK_ISO; out[1] = TK_TRN; out[2] = TK_REF; out[3] = TK_VAL;
      out[4] = TK_BOX; out[5] = TK_TAG;
      return 6;

    case TK_NONE:
      return 0;

    default: {}
  }

  out[0] = cap;
  return 1;
}

const char* cap_print(token_id id)
{
  switch(id)
  {
    case TK_NONE: return "";
    case TK_ISO: return "iso";
    case TK_TRN: return "trn";
    case TK_REF: return "ref";
    case TK_VAL: return "val";
    case TK_BOX: return "box";
    case TK_TAG: return "tag";
    case TK_CAP_READ: return "#read";
    case TK_CAP_SEND: return "#send";
    case TK_CAP_SHARE: return "#share";
    case TK_CAP_ALIAS: return "#alias";
    case TK_CAP_ANY: return "#any";
    case TK_EPHEMERAL: return "^";
    case TK_ALIASED: return "!";
    default: {}
  }

  return lexer_print(id);
}

// A recorded change is a TK_CAPENTRY child of a type's capability node, in
// the order the changes were made, after a CAPENTRY_START entry whose result
// field is the capability the type starts from. It is a single node, because
// types are copied often. Its integer value holds six 16-bit fields:
//   low  bits  0-15: the kind
//   low  bits 16-31: the capability the change gives
//   low  bits 32-47: the ephemerality the change gives (views only)
//   low  bits 48-63: the first operand of the rule that made the change
//   high bits  0-15: the second operand
//   high bits 16-31: the ephemerality the type had before the change
// For a view, the operands are the viewing capability and its ephemerality.
// A recorded change is never modified after it is made.

typedef enum cap_entry_field_t
{
  CAP_ENTRY_KIND,
  CAP_ENTRY_RESULT,
  CAP_ENTRY_RESULT_EPH,
  CAP_ENTRY_OP1,
  CAP_ENTRY_OP2,
  CAP_ENTRY_IN_EPH
} cap_entry_field_t;

static ast_t* cap_entry_new(ast_t* pos, capentry_kind_t kind, token_id result,
  token_id result_eph, token_id op1, token_id op2, token_id in_eph)
{
  uint64_t low = (uint64_t)kind | ((uint64_t)result << 16) |
    ((uint64_t)result_eph << 32) | ((uint64_t)op1 << 48);
  uint64_t high = (uint64_t)op2 | ((uint64_t)in_eph << 16);

  ast_t* entry = ast_from_capentry(pos, low, high);

  // An entry is a record, not source: mark it as past every pass, so that no
  // pass processes it.
  ast_pass_record(entry, pass_prev(PASS_ALL));
  return entry;
}

static uint32_t cap_entry_field(ast_t* entry, cap_entry_field_t field)
{
  pony_assert(ast_id(entry) == TK_CAPENTRY);
  lexint_t* v = ast_int(entry);

  if(field <= CAP_ENTRY_OP1)
    return (uint32_t)((v->low >> (16 * field)) & 0xFFFF);

  return (uint32_t)((v->high >> (16 * (field - CAP_ENTRY_OP2))) & 0xFFFF);
}

capentry_kind_t cap_entry_kind(ast_t* entry)
{
  return (capentry_kind_t)cap_entry_field(entry, CAP_ENTRY_KIND);
}

static token_id cap_entry_token(ast_t* entry, cap_entry_field_t field)
{
  return (token_id)cap_entry_field(entry, field);
}

pony_static_assert(TK_TEST_EXTRA < 0x10000, "token ids must fit in 16 bits");

static const char* const cap_entry_kind_names[] =
{
  "consume", "recover", "chain", "recover-outer", "constructor",
  "unisolated", "alias", "lookup-receiver", "need", "view-upper",
  "view-lower", "start"
};

pony_static_assert(
  (sizeof(cap_entry_kind_names) / sizeof(cap_entry_kind_names[0])) ==
  (CAPENTRY_START + 1), "a name for each kind of recorded change");

// The CAPENTRY_START entry of a type with changes, or NULL.
static ast_t* cap_start_entry(ast_t* type)
{
  ast_t* first = ast_child(cap_node(type));

  if((first != NULL) && (cap_entry_kind(first) == CAPENTRY_START))
    return first;

  return NULL;
}

// The first recorded change of a type, or NULL if it has none.
static ast_t* cap_first_change(ast_t* type)
{
  ast_t* first = ast_child(cap_node(type));

  if((first != NULL) && (cap_entry_kind(first) == CAPENTRY_START))
    return ast_sibling(first);

  return first;
}

static bool cap_entry_is_view(ast_t* entry)
{
  switch(cap_entry_kind(entry))
  {
    case CAPENTRY_VIEW_UPPER:
    case CAPENTRY_VIEW_LOWER:
      return true;

    default: {}
  }

  return false;
}

bool cap_series_replay(ast_t* type, token_id start, token_id start_eph,
  token_id* out_cap, token_id* out_eph)
{
  token_id cap = start;
  token_id eph = start_eph;
  bool prev_view = false;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(!cap_entry_is_view(entry))
    {
      // A conversion gives the same capability whatever it starts from.
      pony_assert(!prev_view || (ast_id(type) != TK_TYPEPARAMREF));
      cap = cap_entry_token(entry, CAP_ENTRY_RESULT);
      eph = start_eph;
      prev_view = false;
      continue;
    }

    // The first view of a run reads the ephemerality the type had when the
    // view was made. A later view reads what the view before it gave.
    token_id r_cap = cap;
    token_id r_eph = prev_view ? eph :
      cap_entry_token(entry, CAP_ENTRY_IN_EPH);
    token_id k = cap_entry_token(entry, CAP_ENTRY_OP1);
    token_id k_eph = cap_entry_token(entry, CAP_ENTRY_OP2);
    bool ok;

    if(cap_entry_kind(entry) == CAPENTRY_VIEW_UPPER)
      ok = cap_view_upper(k, k_eph, &r_cap, &r_eph);
    else
      ok = cap_view_lower(k, k_eph, &r_cap, &r_eph);

    if(!ok)
      return false;

    cap = r_cap;
    eph = r_eph;
    prev_view = true;
  }

  *out_cap = cap;

  if(out_eph != NULL)
    *out_eph = eph;

  return true;
}

bool cap_series_replay_split(ast_t* type, token_id start, token_id start_eph,
  token_id* caps, token_id* ephs, int* count)
{
  // Each state is one capability the value can have so far, with its
  // ephemerality. A conversion gives every state the same result. A view
  // whose viewing capability is a set gives each state one result per member
  // of the set, and a member that gives no result is left out.
  token_id s_cap[CAP_SPLIT_MAX];
  token_id s_eph[CAP_SPLIT_MAX];
  int n = 1;
  bool prev_view = false;
  s_cap[0] = start;
  s_eph[0] = start_eph;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(!cap_entry_is_view(entry))
    {
      s_cap[0] = cap_entry_token(entry, CAP_ENTRY_RESULT);
      s_eph[0] = start_eph;
      n = 1;
      prev_view = false;
      continue;
    }

    token_id k_members[6];
    int k_count = cap_set_members(cap_entry_token(entry, CAP_ENTRY_OP1),
      k_members);
    token_id k_eph = cap_entry_token(entry, CAP_ENTRY_OP2);
    token_id n_cap[CAP_SPLIT_MAX];
    token_id n_eph[CAP_SPLIT_MAX];
    int m = 0;

    for(int i = 0; i < n; i++)
    {
      for(int j = 0; j < k_count; j++)
      {
        token_id r_cap = s_cap[i];
        token_id r_eph = prev_view ? s_eph[i] :
          cap_entry_token(entry, CAP_ENTRY_IN_EPH);
        bool ok;

        if(cap_entry_kind(entry) == CAPENTRY_VIEW_UPPER)
          ok = cap_view_upper(k_members[j], k_eph, &r_cap, &r_eph);
        else
          ok = cap_view_lower(k_members[j], k_eph, &r_cap, &r_eph);

        if(!ok)
          continue;

        bool seen = false;

        for(int l = 0; l < m; l++)
        {
          if((n_cap[l] == r_cap) && (n_eph[l] == r_eph))
            seen = true;
        }

        if(!seen && (m < CAP_SPLIT_MAX))
        {
          n_cap[m] = r_cap;
          n_eph[m] = r_eph;
          m++;
        }
      }
    }

    if(m == 0)
      return false;

    for(int i = 0; i < m; i++)
    {
      s_cap[i] = n_cap[i];
      s_eph[i] = n_eph[i];
    }

    n = m;
    prev_view = true;
  }

  for(int i = 0; i < n; i++)
  {
    caps[i] = s_cap[i];
    ephs[i] = s_eph[i];
  }

  *count = n;
  return true;
}

// The capabilities that the starts of two references to the same type
// parameter both allow, written into `out`, which has room for six.
static int cap_series_shared_starts(ast_t* a, ast_t* b, token_id* out)
{
  token_id a_caps[6];
  token_id b_caps[6];
  int a_count = cap_set_members(type_start_cap(a), a_caps);
  int b_count = cap_set_members(type_start_cap(b), b_caps);
  int count = 0;

  for(int i = 0; i < a_count; i++)
  {
    for(int j = 0; j < b_count; j++)
    {
      if(a_caps[i] == b_caps[j])
      {
        out[count++] = a_caps[i];
        break;
      }
    }
  }

  return count;
}

// Replay a type's recorded changes from the start `k`, with the type's own
// ephemerality after a conversion.
static bool cap_series_replay_from(ast_t* type, token_id k, token_id* out_cap,
  token_id* out_eph)
{
  return cap_series_replay(type, k, type_eph(type), out_cap, out_eph);
}

bool cap_series_has_conversion(ast_t* type)
{
  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(!cap_entry_is_view(entry))
      return true;
  }

  return false;
}

bool cap_series_ends_in_view(ast_t* type)
{
  if(cap_first_change(type) == NULL)
    return false;

  return cap_entry_is_view(ast_childlast(cap_node(type)));
}

bool cap_series_compare(ast_t* sub, ast_t* super, cap_compare_t* cmp,
  token_id sub_eph, cap_series_failure_t* fail)
{
  token_id caps[6];
  int count = cap_series_shared_starts(sub, super, caps);

  fail->k = TK_NONE;

  if(count == 0)
    return false;

  for(int i = 0; i < count; i++)
  {
    token_id sc, se, pc, pe;

    if(!cap_series_replay_from(sub, caps[i], &sc, &se) ||
      !cap_series_replay_from(super, caps[i], &pc, &pe))
    {
      fail->k = caps[i];
      fail->sub_cap = type_cap(sub);
      fail->sub_eph = type_eph(sub);
      fail->super_cap = type_cap(super);
      fail->super_eph = type_eph(super);
      return false;
    }

    if(sub_eph != TK_NONE)
      se = sub_eph;

    if(!cmp(sc, se, pc, pe))
    {
      fail->k = caps[i];
      fail->sub_cap = sc;
      fail->sub_eph = se;
      fail->super_cap = pc;
      fail->super_eph = pe;
      return false;
    }
  }

  return true;
}

bool cap_series_empty(ast_t* type)
{
  return cap_first_change(type) == NULL;
}

// Set the capability node's id to the type's changes replayed from its start.
static void cap_recompute(ast_t* type)
{
  ast_t* start = cap_start_entry(type);
  pony_assert((start != NULL) && (ast_sibling(start) != NULL));
  token_id start_cap = cap_entry_token(start, CAP_ENTRY_RESULT);

  // While the start isn't known, as sanitise leaves it until the passes set
  // it again, the capability isn't known either.
  token_id cap = TK_NONE;

  // A lower view recorded on a capability set can give no result from one
  // of its members, such as #read viewing trn. The result it recorded covers
  // every member of the set, so the type keeps the last recorded result.
  if((start_cap != TK_NONE) &&
    !cap_series_replay(type, start_cap, TK_NONE, &cap, NULL))
    cap = cap_entry_token(ast_childlast(cap_node(type)), CAP_ENTRY_RESULT);

  ast_setid(cap_node(type), cap);
}

// Make sure a type that is about to get a change has its start entry.
static void cap_ensure_start(ast_t* type)
{
  if(cap_start_entry(type) != NULL)
    return;

  ast_t* node = cap_node(type);
  ast_add(node, cap_entry_new(node, CAPENTRY_START, ast_id(node), TK_NONE,
    TK_NONE, TK_NONE, TK_NONE));
}

void cap_series_append(ast_t* dst, ast_t* src)
{
  ast_t* change = cap_first_change(src);

  if(change == NULL)
    return;

  cap_ensure_start(dst);
  ast_t* d = cap_node(dst);

  for(; change != NULL; change = ast_sibling(change))
    ast_append(d, ast_dup(change));

  cap_recompute(dst);
}

int cap_entry_snprint(char* buf, size_t size, ast_t* entry)
{
  const char* kind = cap_entry_kind_names[cap_entry_kind(entry)];
  token_id op1 = cap_entry_token(entry, CAP_ENTRY_OP1);
  token_id op2 = cap_entry_token(entry, CAP_ENTRY_OP2);
  token_id in_eph = cap_entry_token(entry, CAP_ENTRY_IN_EPH);
  token_id result = cap_entry_token(entry, CAP_ENTRY_RESULT);

  if(cap_entry_is_view(entry))
  {
    return snprintf(buf, size, "(capentry %s %s%s->_%s=%s%s)", kind,
      cap_print(op1), cap_print(op2), cap_print(in_eph), cap_print(result),
      cap_print(cap_entry_token(entry, CAP_ENTRY_RESULT_EPH)));
  }

  return snprintf(buf, size, "(capentry %s%s%s%s%s %s->%s)", kind,
    (op1 != TK_NONE) ? " " : "", cap_print(op1),
    (op2 != TK_NONE) ? " " : "", cap_print(op2),
    cap_print(in_eph), cap_print(result));
}

void cap_entry_fprint(FILE* fp, ast_t* entry)
{
  char buf[128];
  cap_entry_snprint(buf, sizeof(buf), entry);
  fprintf(fp, "%s", buf);
}

bool cap_entry_same(ast_t* a, ast_t* b)
{
  pony_assert(ast_id(a) == TK_CAPENTRY);
  pony_assert(ast_id(b) == TK_CAPENTRY);
  return lexint_cmp(ast_int(a), ast_int(b)) == 0;
}

bool cap_series_equal(ast_t* a, ast_t* b)
{
  ast_t* ea = cap_first_change(a);
  ast_t* eb = cap_first_change(b);

  while((ea != NULL) && (eb != NULL))
  {
    if(!cap_entry_same(ea, eb))
      return false;

    ea = ast_sibling(ea);
    eb = ast_sibling(eb);
  }

  return (ea == NULL) && (eb == NULL);
}

token_id type_cap(ast_t* type)
{
  return ast_id(cap_node(type));
}

token_id type_eph(ast_t* type)
{
  return ast_id(ast_sibling(cap_node(type)));
}

void type_set_eph(ast_t* type, token_id eph)
{
  ast_setid(ast_sibling(cap_node(type)), eph);
}

bool is_cap_set(token_id cap)
{
  switch(cap)
  {
    case TK_CAP_READ:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
      return true;

    default: {}
  }

  return false;
}

void type_convert(ast_t* type, capentry_kind_t kind, token_id result,
  token_id op1, token_id op2, token_id in_eph, ast_t* pos)
{
  pony_assert(pos != NULL);
  pony_assert(ast_id(type) != TK_TYPEALIASREF);
  pony_assert((kind != CAPENTRY_VIEW_UPPER) && (kind != CAPENTRY_VIEW_LOWER));

  // A change to the capability a type already has changes nothing on a
  // concrete type, whose start is exact, or when the result is a set, which
  // leaves each capability in it as it is. A type parameter's start is only
  // its constraint, which a type argument with a stronger capability
  // satisfies, so any other change to it is recorded.
  if(((ast_id(type) == TK_NOMINAL) || is_cap_set(result)) &&
    (result == type_cap(type)))
    return;

  cap_ensure_start(type);
  ast_append(cap_node(type), cap_entry_new(pos, kind, result, TK_NONE, op1,
    op2, in_eph));
  cap_recompute(type);
}

void type_view(ast_t* type, capentry_kind_t kind, token_id result,
  token_id result_eph, token_id k, token_id k_eph, token_id in_eph,
  ast_t* pos)
{
  pony_assert(pos != NULL);
  pony_assert(ast_id(type) != TK_TYPEALIASREF);
  pony_assert((kind == CAPENTRY_VIEW_UPPER) || (kind == CAPENTRY_VIEW_LOWER));

  // On a concrete type, a view that changes neither the capability nor the
  // ephemerality is the identity, so there is nothing to record. On a type
  // parameter it can still change individual capabilities of a set.
  if((ast_id(type) == TK_NOMINAL) && (result == type_cap(type)) &&
    (result_eph == in_eph))
  {
    type_set_eph(type, result_eph);
    return;
  }

  cap_ensure_start(type);
  ast_append(cap_node(type), cap_entry_new(pos, kind, result, result_eph, k,
    k_eph, in_eph));
  cap_recompute(type);
  type_set_eph(type, result_eph);
}

token_id type_start_cap(ast_t* type)
{
  ast_t* start = cap_start_entry(type);

  if(start != NULL)
    return cap_entry_token(start, CAP_ENTRY_RESULT);

  return ast_id(cap_node(type));
}

void type_set_start_cap(ast_t* type, token_id cap)
{
  pony_assert(cap_series_empty(type) || (ast_id(type) == TK_TYPEPARAMREF));
  ast_t* node = cap_node(type);
  ast_t* start = cap_start_entry(type);

  if(start == NULL)
  {
    ast_setid(node, cap);
    return;
  }

  // A recorded entry is never modified, so the start entry is replaced.
  ast_t* r_start = cap_entry_new(node, CAPENTRY_START, cap, TK_NONE, TK_NONE,
    TK_NONE, TK_NONE);
  ast_replace(&start, r_start);
  cap_recompute(type);
}

void type_clear_changes(ast_t* type)
{
  pony_assert((ast_id(type) == TK_TYPEPARAMREF) ||
    (ast_id(type) == TK_NOMINAL));
  ast_t* node = cap_node(type);
  token_id start = type_start_cap(type);

  while(ast_child(node) != NULL)
    ast_free(ast_pop(node));

  ast_setid(node, start);
}

void type_replace_cap(ast_t* type, token_id cap)
{
  ast_t* node = cap_node(type);

  while(ast_child(node) != NULL)
  {
    ast_t* entry = ast_pop(node);
    ast_free(entry);
  }

  ast_setid(node, cap);
}

void type_normalize_caps(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(!cap_series_empty(type))
        type_replace_cap(type, type_cap(type));
      break;

    case TK_CAPENTRY:
      return;

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    type_normalize_caps(child);
}

void cap_series_fingerprint(ast_t* type, void (*append)(uint32_t))
{
  uint32_t count = 0;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
    count++;

  append(count);

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    for(int f = CAP_ENTRY_KIND; f <= CAP_ENTRY_IN_EPH; f++)
      append(cap_entry_field(entry, (cap_entry_field_t)f));
  }
}

token_id cap_single(ast_t* type)
{
  token_id tcap = type_cap(type);
  token_id teph = type_eph(type);
  cap_aliasing(&tcap, &teph);

  return tcap;
}

token_id cap_dispatch(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      // Use the least specific capability.
      ast_t* child = ast_child(type);
      token_id cap = cap_dispatch(child);
      child = ast_sibling(child);

      while(child != NULL)
      {
        token_id child_cap = cap_dispatch(child);

        if(is_cap_sub_cap(cap, TK_NONE, child_cap, TK_NONE))
          cap = child_cap;
        else if(!is_cap_sub_cap(child_cap, TK_NONE, cap, TK_NONE))
          cap = TK_BOX;

        child = ast_sibling(child);
      }

      return cap;
    }

    case TK_ISECTTYPE:
    {
      // Use the most specific capability. Because all capabilities will be
      // locally compatible, there is a subtype relationship. A tuple member
      // has no methods, so the method is dispatched on the other members.
      token_id cap = TK_NONE;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        token_id child_cap = cap_dispatch(child);

        if(child_cap == TK_NONE)
          continue;

        if((cap == TK_NONE) ||
          is_cap_sub_cap(child_cap, TK_NONE, cap, TK_NONE))
          cap = child_cap;
      }

      return cap;
    }

    case TK_NOMINAL:
      return cap_single(type);

    case TK_TUPLETYPE:
      // A tuple has no methods.
      return TK_NONE;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return TK_NONE;

      token_id result = cap_dispatch(unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default: {}
  }

  pony_assert(0);
  return TK_NONE;
}

static bool tuple_cap_collect(ast_t* type, bool* has_iso, bool* has_trn,
  bool* has_ref, bool* has_val, bool* has_box, bool* has_tag,
  bool* all_ephemeral, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);
      while(child != NULL)
      {
        if(!tuple_cap_collect(child, has_iso, has_trn, has_ref, has_val,
          has_box, has_tag, all_ephemeral, opt))
          return false;
        child = ast_sibling(child);
      }
      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id cap = type_cap(type);
      token_id eph = type_eph(type);
      cap_aliasing(&cap, &eph);

      if(eph != TK_EPHEMERAL)
      {
        // Non-ephemeral element prevents the tuple from being ephemeral,
        // unless the cap is val or tag (which don't meaningfully alias).
        if(cap != TK_VAL && cap != TK_TAG)
          *all_ephemeral = false;
      }

      switch(cap)
      {
        case TK_ISO: *has_iso = true; return true;
        case TK_TRN: *has_trn = true; return true;
        case TK_REF: *has_ref = true; return true;
        case TK_VAL: *has_val = true; return true;
        case TK_BOX: *has_box = true; return true;
        case TK_TAG: *has_tag = true; return true;

        case TK_CAP_READ:
          *has_ref = true; *has_val = true; *has_box = true;
          *all_ephemeral = false;
          return true;

        case TK_CAP_SEND:
          *has_iso = true; *has_val = true; *has_tag = true;
          return true;

        case TK_CAP_SHARE:
          *has_val = true; *has_tag = true;
          return true;

        case TK_CAP_ALIAS:
          *has_ref = true; *has_val = true; *has_box = true; *has_tag = true;
          *all_ephemeral = false;
          return true;

        case TK_CAP_ANY:
          *has_iso = true; *has_trn = true; *has_ref = true;
          *has_val = true; *has_box = true; *has_tag = true;
          *all_ephemeral = false;
          return true;

        default: return false;
      }
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);
      while(child != NULL)
      {
        if(!tuple_cap_collect(child, has_iso, has_trn, has_ref, has_val,
          has_box, has_tag, all_ephemeral, opt))
          return false;
        child = ast_sibling(child);
      }
      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return false;
      bool ok = tuple_cap_collect(unfolded, has_iso, has_trn, has_ref,
        has_val, has_box, has_tag, all_ephemeral, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      ast_t* upper = viewpoint_upper(type, opt);
      if(upper == NULL)
        return false;
      bool ok = tuple_cap_collect(upper, has_iso, has_trn, has_ref,
        has_val, has_box, has_tag, all_ephemeral, opt);
      ast_free_unattached(upper);
      return ok;
    }

    default:
      return false;
  }
}

void tuple_cap_and_eph(ast_t* type, token_id* out_cap, token_id* out_eph,
  pass_opt_t* opt)
{
  pony_assert(ast_id(type) == TK_TUPLETYPE);

  bool has_iso = false;
  bool has_trn = false;
  bool has_ref = false;
  bool has_val = false;
  bool has_box = false;
  bool has_tag = false;
  bool all_ephemeral = true;

  if(!tuple_cap_collect(type, &has_iso, &has_trn, &has_ref, &has_val,
    &has_box, &has_tag, &all_ephemeral, opt))
  {
    *out_cap = TK_REF;
    *out_eph = TK_NONE;
    return;
  }

  // Sylvan's rule: the tuple cap is derived from element caps using
  // the viewpoint adaptation table and safe-to-write constraints.
  // A tuple is never tag because its fields are always accessible.
  if(!has_iso && !has_trn && !has_ref && !has_box)
    *out_cap = TK_VAL;
  else if(!has_iso && !has_trn && !has_ref)
    *out_cap = TK_BOX;
  else if(!has_trn && !has_ref && !has_box)
    *out_cap = TK_ISO;
  else if(!has_ref && !has_box)
    *out_cap = TK_TRN;
  else
    *out_cap = TK_REF;

  // The tuple is ephemeral only if the derived cap is iso or trn
  // (caps that are meaningful with ephemeral) and all elements that
  // contribute that cap are ephemeral.
  if(all_ephemeral && (*out_cap == TK_ISO || *out_cap == TK_TRN))
    *out_eph = TK_EPHEMERAL;
  else
    *out_eph = TK_NONE;
}

token_id cap_for_this(typecheck_t* t)
{
  // If this is a primitive, it's a val.
  if(ast_id(t->frame->type) == TK_PRIMITIVE)
    return TK_VAL;

  // If we aren't in a method, we're in a field initialiser.
  if(t->frame->method == NULL)
    return TK_REF;

  // If it's a function, get the capability from the signature.
  if(ast_id(t->frame->method) == TK_FUN)
    return ast_id(ast_child(t->frame->method));

  // If it's a behaviour or a constructor, it's a ref.
  return TK_REF;
}

bool cap_view_upper(token_id left_cap, token_id left_eph,
  token_id* right_cap, token_id* right_eph)
{
  cap_aliasing(&left_cap, &left_eph);
  cap_aliasing(right_cap, right_eph);

  // Can't see through these viewpoints.
  switch(left_cap)
  {
    case TK_TAG:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
      return false;

    default: {}
  }

  // A tag is always seen as a tag.
  if(*right_cap == TK_TAG)
    return true;

  switch(left_cap)
  {
    case TK_ISO:
    {
      switch(*right_cap)
      {
        case TK_ISO:
        case TK_TRN:
        case TK_REF:
          *right_cap = TK_ISO;
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          else
            *right_eph = TK_NONE;
          break;

        case TK_CAP_SEND:
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          break;

        case TK_VAL:
        case TK_CAP_SHARE:
          break;

        case TK_BOX:
          if(left_eph == TK_EPHEMERAL)
            *right_cap = TK_VAL;
          else
            *right_cap = TK_TAG;
          *right_eph = TK_NONE;
          break;

        case TK_CAP_READ:
          if(left_eph == TK_EPHEMERAL)
            *right_cap = TK_VAL;
          else
            *right_cap = TK_TAG;
          *right_eph = TK_NONE;
          break;

        default:
          *right_cap = TK_TAG;
          *right_eph = TK_NONE;
      }
      break;
    }

    case TK_TRN:
    {
      switch(*right_cap)
      {
        case TK_ISO:
        case TK_CAP_SEND:
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          break;

        case TK_TRN:
        case TK_REF:
          *right_cap = TK_TRN;
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          else
            *right_eph = TK_NONE;
          break;

        case TK_VAL:
        case TK_CAP_SHARE:
          break;

        case TK_BOX:
          if(left_eph == TK_EPHEMERAL)
            *right_cap = TK_VAL;
          *right_eph = TK_NONE;
          break;

        case TK_CAP_READ:
          if(left_eph == TK_EPHEMERAL)
            *right_cap = TK_VAL;
          else
            *right_cap = TK_BOX;
          *right_eph = TK_NONE;
          break;

        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          *right_cap = TK_TAG;
          *right_eph = TK_NONE;
          break;

        default:
          *right_cap = TK_BOX;
          *right_eph = TK_NONE;
      }
      break;
    }

    case TK_REF:
      break;

    case TK_VAL:
    {
      switch(*right_cap)
      {
        case TK_CAP_SEND:
        case TK_CAP_SHARE:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          *right_cap = TK_CAP_SHARE;
          break;

        default:
          *right_cap = TK_VAL;
      }

      *right_eph = TK_NONE;
      break;
    }

    case TK_BOX:
    {
      switch(*right_cap)
      {
        case TK_ISO:
          *right_cap = TK_TAG;
          break;

        case TK_VAL:
        case TK_CAP_SHARE:
          break;

        case TK_CAP_SEND:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          *right_cap = TK_TAG;
          break;

        default:
          *right_cap = TK_BOX;
      }

      *right_eph = TK_NONE;
      break;
    }

    case TK_CAP_READ:
    {
      switch(*right_cap)
      {
        case TK_ISO:
          *right_cap = TK_TAG;
          break;

        case TK_VAL:
        case TK_CAP_SHARE:
          break;

        case TK_CAP_SEND:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          *right_cap = TK_TAG;
          break;

        default:
          *right_cap = TK_BOX;
      }

      *right_eph = TK_NONE;
      break;
    }

    default:
      pony_assert(0);
      return false;
  }

  return true;
}

bool cap_view_lower(token_id left_cap, token_id left_eph,
  token_id* right_cap, token_id* right_eph)
{
  cap_aliasing(&left_cap, &left_eph);
  cap_aliasing(right_cap, right_eph);

  // Can't see through these viewpoints.
  switch(left_cap)
  {
    case TK_TAG:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
      return false;

    default: {}
  }

  // A tag is always seen as a tag.
  if(*right_cap == TK_TAG)
    return true;

  switch(left_cap)
  {
    case TK_ISO:
    {
      switch(*right_cap)
      {
        case TK_ISO:
        case TK_TRN:
        case TK_REF:
          *right_cap = TK_ISO;
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          else
            *right_eph = TK_NONE;
          break;

        case TK_CAP_SEND:
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          break;

        case TK_VAL:
        case TK_CAP_SHARE:
          break;

        case TK_BOX:
          if(left_eph == TK_EPHEMERAL)
            *right_cap = TK_VAL;
          else
            *right_cap = TK_TAG;
          *right_eph = TK_NONE;
          break;

        case TK_CAP_READ:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          *right_cap = TK_CAP_SEND;

          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          break;

        default:
          *right_cap = TK_TAG;
          *right_eph = TK_NONE;
      }
      break;
    }

    case TK_TRN:
    {
      switch(*right_cap)
      {
        case TK_ISO:
        case TK_CAP_SEND:
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          break;

        case TK_TRN:
        case TK_REF:
          *right_cap = TK_TRN;
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          else
            *right_eph = TK_NONE;
          break;

        case TK_VAL:
        case TK_CAP_SHARE:
          break;

        case TK_BOX:
          if(left_eph == TK_EPHEMERAL)
            *right_cap = TK_VAL;
          *right_eph = TK_NONE;
          break;

        case TK_CAP_READ:
        case TK_CAP_ALIAS:
          *right_cap = TK_TRN;
          *right_eph = TK_EPHEMERAL;
          break;

        case TK_CAP_ANY:
          *right_cap = TK_ISO;
          *right_eph = TK_EPHEMERAL;
          break;

        default:
          *right_cap = TK_BOX;
          *right_eph = TK_NONE;
      }
      break;
    }

    case TK_REF:
      break;

    case TK_VAL:
    {
      switch(*right_cap)
      {
        case TK_CAP_SEND:
        case TK_CAP_SHARE:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          *right_cap = TK_CAP_SHARE;
          break;

        default:
          *right_cap = TK_VAL;
      }

      *right_eph = TK_NONE;
      break;
    }

    case TK_BOX:
    {
      switch(*right_cap)
      {
        case TK_ISO:
          *right_cap = TK_TAG;
          break;

        case TK_VAL:
        case TK_CAP_SHARE:
          break;

        case TK_CAP_SEND:
          *right_cap = TK_CAP_SHARE;
          break;

        case TK_CAP_READ:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          *right_cap = TK_VAL;
          break;

        default:
          *right_cap = TK_BOX;
      }

      *right_eph = TK_NONE;
      break;
    }

    case TK_CAP_READ:
    {
      switch(*right_cap)
      {
        case TK_ISO:
          *right_cap = TK_CAP_SEND;
          break;

        case TK_TRN:
          return false;

        case TK_REF:
          *right_cap = TK_CAP_READ;
          break;

        case TK_BOX:
          *right_cap = TK_VAL;
          break;

        default: {}
      }
      break;
    }

    default:
      pony_assert(0);
      return false;
  }

  return true;
}

bool cap_safetomove(token_id into, token_id cap, direction direction)
{
  switch(into)
  {
    case TK_ISO:
      switch(cap)
      {
        case TK_ISO:
        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SEND:
        case TK_CAP_SHARE:
          return true;

        default: {}
      }
      break;

    case TK_TRN:
    // when recovering to val, anything which has no
    // writable aliases elsewhere is fine
    case TK_VAL:
      switch(cap)
      {
        case TK_ISO:
        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SEND:
        case TK_CAP_SHARE:
          return true;

        case TK_TRN:
          return direction == WRITE;

        case TK_BOX:
          return direction == EXTRACT;

        default: {}
      }
      break;

    case TK_REF:
      return true;

    default: {}
  }

  return false;
}


bool cap_sendable(token_id cap)
{
  switch(cap)
  {
    case TK_ISO:
    case TK_VAL:
    case TK_TAG:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
      return true;

    default: {}
  }

  return false;
}

bool cap_mutable(token_id cap)
{
  switch(cap)
  {
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_READ:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
      return false;

    case TK_ISO:
    case TK_TRN:
    case TK_REF:
      return true;

    default:
      pony_assert(0);
      return false;
  }
}

/**
 * Reads/writes the given capability/ephemeral values
 * and returns true if they were changed
 */
typedef bool cap_mutation(token_id* cap, token_id* eph);

static ast_t* modified_cap_single(ast_t* type, cap_mutation* mutation,
  ast_t* pos)
{
  token_id cap_token = type_cap(type);
  token_id eph_token = type_eph(type);

  token_id old_eph = eph_token;

  if (mutation(&cap_token, &eph_token))
  {
    type = ast_dup(type);
    type_convert(type, CAPENTRY_UNISOLATED, cap_token, TK_NONE, TK_NONE,
      old_eph, pos);
    type_set_eph(type, eph_token);
  }
  return type;
}

/**
 * Returns a type whose outermost capabilities `mutation` changed, recording
 * each change as unisolated. For an arrow, both sides change.
 */
static ast_t* modified_cap(ast_t* type, cap_mutation* mutation, ast_t* pos)
{
  token_id id = ast_id(type);
  switch(id)
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* r_type = ast_from(type, ast_id(type));
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_append(r_type, modified_cap(child, mutation, pos));
        child = ast_sibling(child);
      }

      return r_type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return modified_cap_single(type, mutation, pos);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = modified_cap(unfolded, mutation, pos);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      // Alias just the right side. The left side is either 'this' or a type
      // parameter, and stays the same.
      AST_GET_CHILDREN(type, left, right);

      ast_t* new_left = modified_cap(left, mutation, pos);
      ast_t* new_right = modified_cap(right, mutation, pos);

      if (new_left != left || new_right != right)
      {
        BUILD(r_type, type,
          NODE(TK_ARROW,
            TREE(new_left)
            TREE(new_right)));
        return r_type;
      }
      return type;

    }

    case TK_ISO:
    case TK_TRN:
    case TK_VAL:
    case TK_REF:
    case TK_BOX:
    case TK_TAG:
    {
      token_id cap = id;
      token_id eph = TK_NONE;

      if (mutation(&cap, &eph))
      {
        pony_assert(eph == TK_NONE);
        type = ast_dup(type);

        ast_setid(type, cap);
      }
      return type;
    }


    case TK_THIS:
    case TK_THISTYPE:

    case TK_LAMBDATYPE:
    case TK_BARELAMBDATYPE:
    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return type;

    default: {
      ast_print(type, 80);
      //ponyint_assert_fail(token_print(&id), __FILE__, __LINE__, __func__);
      pony_assert(0);
    }
  }

  pony_assert(0);
  return NULL;
}


bool unisolated_mod(token_id* cap, token_id* eph)
{
  // Ephemeral caps have no isolation guarantees
  // to maintain
  if (*eph == TK_EPHEMERAL)
    return false;

  switch(*cap)
  {
    case TK_ISO:
    case TK_TRN:
      *cap = TK_REF;
      return true;

    default:
      return false;
  }
}

token_id unisolated_cap(token_id cap, token_id eph)
{
  unisolated_mod(&cap, &eph);
  return cap;
}

ast_t* unisolated(ast_t* type, ast_t* pos)
{
  return modified_cap(type, unisolated_mod, pos);
}
