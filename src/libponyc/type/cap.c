#include "cap.h"
#include "typealias.h"
#include "typeparam.h"
#include "../ast/ast.h"
#include "../ast/token.h"
#include "../ast/lexer.h"
#include "../ast/lexint.h"
#include "../ast/astbuild.h"
#include "viewpoint.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

bool is_cap_star(token_id cap)
{
  return (cap == TK_CAP_SEND_STAR) || (cap == TK_CAP_ANY_STAR);
}

token_id cap_star_plain(token_id cap)
{
  return (cap == TK_CAP_SEND_STAR) ? TK_CAP_SEND : TK_CAP_ANY;
}

// The resulting eph will always be TK_EPHEMERAL or TK_NONE.
void cap_aliasing(token_id* cap, token_id* eph)
{
  if(is_cap_star(*cap))
  {
    // Aliased, iso^ is an iso, and iso is a tag. Consumed, iso is an iso^.
    if(*eph != TK_NONE)
      *cap = cap_star_plain(*cap);

    if(*eph == TK_ALIASED)
      *eph = TK_NONE;

    return;
  }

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

// Whether `test` holds for each member of `l` with each member of `r`. False if
// either has no members.
static bool cap_each_pair(token_id l, token_id l_eph, token_id r,
  token_id r_eph, cap_compare_t* test)
{
  cap_member_t ls[CAP_MEMBERS_MAX];
  cap_member_t rs[CAP_MEMBERS_MAX];
  int l_count = cap_members(l, l_eph, ls);
  int r_count = cap_members(r, r_eph, rs);

  for(int i = 0; i < l_count; i++)
  {
    for(int j = 0; j < r_count; j++)
    {
      if(!test(ls[i].cap, ls[i].eph, rs[j].cap, rs[j].eph))
        return false;
    }
  }

  return (l_count > 0) && (r_count > 0);
}

bool is_cap_sub_cap(token_id sub, token_id subalias, token_id super,
  token_id supalias)
{
  // Transform the cap based on the aliasing info.
  cap_aliasing(&sub, &subalias);
  cap_aliasing(&super, &supalias);

  // Every member of the sub has to be below every member of the super, and the
  // ephemeral members change nothing. What is above an iso or a trn is above an
  // iso^ or a trn^. Only an iso^ is below both an iso and a val, and it's below
  // an iso^ and a trn^ too.
  if(is_cap_star(sub))
    sub = cap_star_plain(sub);

  if(is_cap_star(super))
    super = cap_star_plain(super);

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

bool cap_has_iso_or_trn(token_id cap)
{
  switch(cap)
  {
    case TK_ISO:
    case TK_TRN:
    case TK_CAP_SEND:
    case TK_CAP_ANY:
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      return true;

    default:
      return false;
  }
}

bool is_cap_sub_cap_constraint(token_id sub, token_id subalias, token_id super,
  token_id supalias)
{
  capset_t set = capset_of(sub, subalias);
  return (set != CAPSET_NONE) && ((set & ~capset_of(super, supalias)) == 0);
}

bool is_cap_sub_cap_bound(token_id sub, token_id subalias, token_id super,
  token_id supalias)
{
  // Transform the cap based on the aliasing info.
  cap_aliasing(&sub, &subalias);
  cap_aliasing(&super, &supalias);

  if(is_cap_star(sub) || is_cap_star(super))
    return cap_each_pair(sub, subalias, super, supalias, is_cap_sub_cap_bound);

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

// Makes an iso or a trn, or a capability set that has one of them, ephemeral.
static void cap_make_eph(token_id* cap, token_id* eph)
{
  cap_aliasing(cap, eph);

  if(!cap_has_iso_or_trn(*cap))
    return;

  // Without the difference between an iso and an iso^, #send* is #send^.
  if(is_cap_star(*cap))
    *cap = cap_star_plain(*cap);

  *eph = TK_EPHEMERAL;
}

bool is_cap_sub_cap_ignore_eph(token_id sub, token_id subalias, token_id super,
  token_id supalias)
{
  cap_make_eph(&sub, &subalias);
  cap_make_eph(&super, &supalias);
  return is_cap_sub_cap(sub, subalias, super, supalias);
}

bool is_cap_sub_cap_bound_ignore_eph(token_id sub, token_id subalias,
  token_id super, token_id supalias)
{
  cap_make_eph(&sub, &subalias);
  cap_make_eph(&super, &supalias);
  return is_cap_sub_cap_bound(sub, subalias, super, supalias);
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

static bool cap_compat(token_id left_cap, token_id left_eph,
  token_id right_cap, token_id right_eph)
{
  return is_cap_compat_cap(left_cap, left_eph, right_cap, right_eph, false);
}

static bool cap_compat_ephemeral(token_id left_cap, token_id left_eph,
  token_id right_cap, token_id right_eph)
{
  return is_cap_compat_cap(left_cap, left_eph, right_cap, right_eph, true);
}

bool is_cap_compat_cap(token_id left_cap, token_id left_eph,
  token_id right_cap, token_id right_eph, bool allow_ephemeral)
{
  // Transform the cap based on the aliasing info.
  cap_aliasing(&left_cap, &left_eph);
  cap_aliasing(&right_cap, &right_eph);

  if(is_cap_star(left_cap) || is_cap_star(right_cap))
    return cap_each_pair(left_cap, left_eph, right_cap, right_eph,
      allow_ephemeral ? cap_compat_ephemeral : cap_compat);

  if(!allow_ephemeral &&
    ((left_eph == TK_EPHEMERAL) || (right_eph == TK_EPHEMERAL)))
    return false;

  if((left_cap == TK_TAG) || (right_cap == TK_TAG))
    return true;

  // We assume that generic cap constraints came from the same source.
  switch(left_cap)
  {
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

// The capability that each bit of a capset_t stands for.
static const cap_member_t capset_bits[CAP_MEMBERS_MAX] = {
  {TK_ISO, TK_NONE},
  {TK_TRN, TK_NONE},
  {TK_REF, TK_NONE},
  {TK_VAL, TK_NONE},
  {TK_BOX, TK_NONE},
  {TK_TAG, TK_NONE},
  {TK_ISO, TK_EPHEMERAL},
  {TK_TRN, TK_EPHEMERAL}
};

// The set that `cap` stands for when it has no ephemerality of its own.
static capset_t capset_of_token(token_id cap)
{
  switch(cap)
  {
    case TK_NONE: return CAPSET_NONE;
    case TK_ISO: return CAPSET_ISO;
    case TK_TRN: return CAPSET_TRN;
    case TK_REF: return CAPSET_REF;
    case TK_VAL: return CAPSET_VAL;
    case TK_BOX: return CAPSET_BOX;
    case TK_TAG: return CAPSET_TAG;
    case TK_CAP_READ: return CAPSET_READ;
    case TK_CAP_SEND: return CAPSET_SEND;
    case TK_CAP_SHARE: return CAPSET_SHARE;
    case TK_CAP_ALIAS: return CAPSET_ALIAS;
    case TK_CAP_ANY: return CAPSET_ANY;
    case TK_CAP_SEND_STAR: return CAPSET_SEND_STAR;
    case TK_CAP_ANY_STAR: return CAPSET_ANY_STAR;
    default: {}
  }

  pony_assert(0);
  return CAPSET_NONE;
}

int cap_members(token_id cap, token_id eph, cap_member_t* out)
{
  int count = capset_members(capset_of_token(cap), out);
  pony_assert(!is_cap_star(cap) || (eph == TK_NONE));

  if(is_cap_star(cap))
    return count;

  for(int i = 0; i < count; i++)
    out[i].eph = eph;

  return count;
}

int capset_members(capset_t set, cap_member_t* out)
{
  int count = 0;

  for(int i = 0; i < CAP_MEMBERS_MAX; i++)
  {
    if((set & (1 << i)) != 0)
      out[count++] = capset_bits[i];
  }

  return count;
}

int capset_permitted_members(capset_t set, cap_member_t* out)
{
  int count = capset_members(set, out);

  if((set & CAPSET_TAG) != 0)
  {
    out[count].cap = TK_ISO;
    out[count].eph = TK_ALIASED;
    count++;
  }

  if((set & CAPSET_BOX) != 0)
  {
    out[count].cap = TK_TRN;
    out[count].eph = TK_ALIASED;
    count++;
  }

  return count;
}

capset_t capset_of(token_id cap, token_id eph)
{
  cap_aliasing(&cap, &eph);
  capset_t set = capset_of_token(cap);

  if(eph != TK_EPHEMERAL)
    return set;

  capset_t ephemeral = (capset_t)(set & ~(CAPSET_ISO | CAPSET_TRN));

  if((set & CAPSET_ISO) != 0)
    ephemeral |= CAPSET_ISO_EPH;

  if((set & CAPSET_TRN) != 0)
    ephemeral |= CAPSET_TRN_EPH;

  return ephemeral;
}

bool capset_name(capset_t set, token_id* cap, token_id* eph)
{
  static const token_id caps[] = {TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX,
    TK_TAG, TK_CAP_READ, TK_CAP_SEND, TK_CAP_SHARE, TK_CAP_ALIAS, TK_CAP_ANY,
    TK_CAP_SEND_STAR, TK_CAP_ANY_STAR};
  static const token_id ephs[] = {TK_NONE, TK_EPHEMERAL};

  for(size_t e = 0; e < (sizeof(ephs) / sizeof(ephs[0])); e++)
  {
    for(size_t c = 0; c < (sizeof(caps) / sizeof(caps[0])); c++)
    {
      if(capset_of(caps[c], ephs[e]) == set)
      {
        *cap = caps[c];
        *eph = ephs[e];
        return true;
      }
    }
  }

  return false;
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
    case TK_CAP_SEND_STAR: return "#send*";
    case TK_CAP_ANY_STAR: return "#any*";
    case TK_EPHEMERAL: return "^";
    case TK_ALIASED: return "!";
    default: {}
  }

  return lexer_print(id);
}

// A recorded change is a TK_CAPENTRY child of a type's capability node, in
// the order the changes were made, after a CAPENTRY_START entry whose result
// and result_eph fields record the capability and ephemerality the type starts
// from. It is a single node, because types are copied often. Its integer value
// holds six 16-bit fields:
//   low  bits  0-15: the kind
//   low  bits 16-31: the capability the change gives
//   low  bits 32-47: the ephemerality the change gives (start and views)
//   low  bits 48-63: the first operand (or cap_eph_op_t for CAPENTRY_EPH, or
//                    TK_TRUE on CAPENTRY_START for a pending alias capset)
//   high bits  0-15: the second operand
//   high bits 16-31: the ephemerality the type had before the change
// For a view, the operands are the viewing capability and its ephemerality.
// A CAPENTRY_EPH entry never directly follows a conversion. Without a view
// before it, it's for a type parameter: one with #send* or #any*, or one that
// got a second `!` or `^` before its capability was known. A recorded change is
// never modified after it is made.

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
  "consume", "recover", "recover-view", "chain", "recover-outer",
  "constructor", "unisolated", "alias", "lookup-receiver", "need", "view-upper",
  "view-lower", "eph", "start"
};

pony_static_assert(
  (sizeof(cap_entry_kind_names) / sizeof(cap_entry_kind_names[0])) ==
  (CAPENTRY_START + 1), "a name for each kind of recorded change");

static const char* const cap_eph_op_names[] =
{
  "alias", "alias-keep-eph", "consume", "unalias", "strip"
};

pony_static_assert(
  (sizeof(cap_eph_op_names) / sizeof(cap_eph_op_names[0])) ==
  (CAP_EPH_STRIP + 1), "a name for each ephemerality operation");

bool cap_tracks_eph(token_id cap)
{
  switch(cap)
  {
    case TK_ISO:
    case TK_TRN:
    case TK_CAP_SEND:
    case TK_CAP_ANY:
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
    case TK_NONE:
      return true;

    default: {}
  }

  return false;
}

token_id cap_apply_eph(token_id cap, token_id eph, cap_eph_op_t op)
{
  // A step changes the capability of #send* and #any*, not only the
  // ephemerality.
  pony_assert(!is_cap_star(cap));

  switch(op)
  {
    case CAP_EPH_ALIAS:
      if(eph == TK_EPHEMERAL)
        return TK_NONE;

      if(eph == TK_NONE)
        return cap_tracks_eph(cap) ? TK_ALIASED : TK_NONE;

      return eph;

    case CAP_EPH_ALIAS_KEEP_EPH:
      if(eph == TK_NONE)
        return cap_tracks_eph(cap) ? TK_ALIASED : TK_NONE;

      return eph;

    case CAP_EPH_CONSUME:
      if(eph == TK_ALIASED)
        return TK_ALIASED;

      return cap_tracks_eph(cap) ? TK_EPHEMERAL : TK_NONE;

    case CAP_EPH_UNALIAS:
      if(eph == TK_ALIASED)
        return TK_NONE;

      return cap_tracks_eph(cap) ? TK_EPHEMERAL : TK_NONE;

    case CAP_EPH_STRIP:
      return (eph == TK_EPHEMERAL) ? TK_NONE : eph;
  }

  pony_assert(0);
  return eph;
}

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

// Whether a change of this kind replaces the earlier changes and the
// ephemerality. Any other conversion to iso or trn keeps the `^` or the `!`
// that the type has. So a change that records the result for a whole viewpoint
// on its target must be of a kind that replaces, unless that result is never an
// iso or trn without a `^`.
static bool kind_replaces_changes(capentry_kind_t kind)
{
  switch(kind)
  {
    case CAPENTRY_RECOVER_VIEW:
    case CAPENTRY_ALIAS:
    case CAPENTRY_NEED:
      return true;

    case CAPENTRY_CONSUME:
    case CAPENTRY_RECOVER:
    case CAPENTRY_CHAIN:
    case CAPENTRY_RECOVER_OUTER:
    case CAPENTRY_CONSTRUCTOR:
    case CAPENTRY_UNISOLATED:
    case CAPENTRY_LOOKUP_RECEIVER:
    case CAPENTRY_VIEW_UPPER:
    case CAPENTRY_VIEW_LOWER:
    case CAPENTRY_EPH:
    case CAPENTRY_START:
      return false;
  }

  pony_assert(0);
  return false;
}

// Whether the first change of a type is of a kind that replaces, see
// kind_replaces_changes. Recording one removes the earlier changes, so it's
// always the first.
static bool cap_series_starts_with_replacement(ast_t* type)
{
  ast_t* first = cap_first_change(type);
  return (first != NULL) && kind_replaces_changes(cap_entry_kind(first));
}

// Whether the changes of a type start with a CAPENTRY_ALIAS.
static bool cap_series_is_written(ast_t* type)
{
  ast_t* first = cap_first_change(type);
  return (first != NULL) && (cap_entry_kind(first) == CAPENTRY_ALIAS);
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

static bool cap_entry_is_eph(ast_t* entry)
{
  return cap_entry_kind(entry) == CAPENTRY_EPH;
}

static bool cap_entry_is_conversion(ast_t* entry)
{
  pony_assert(cap_entry_kind(entry) != CAPENTRY_START);
  return !cap_entry_is_view(entry) && !cap_entry_is_eph(entry);
}

void cap_lub(token_id* lub_cap, token_id* lub_eph, token_id cap, token_id eph)
{
  cap_aliasing(lub_cap, lub_eph);
  cap_aliasing(&cap, &eph);

  if((*lub_cap == cap) && (*lub_eph == eph))
    return;

  if(is_cap_sub_cap(*lub_cap, *lub_eph, cap, eph))
  {
    *lub_cap = cap;
    *lub_eph = eph;
    return;
  }

  if(is_cap_sub_cap(cap, eph, *lub_cap, *lub_eph))
    return;

  if(is_cap_sub_cap(*lub_cap, *lub_eph, TK_BOX, TK_NONE) &&
    is_cap_sub_cap(cap, eph, TK_BOX, TK_NONE))
    *lub_cap = TK_BOX;
  else
    *lub_cap = TK_TAG;

  *lub_eph = TK_NONE;
}

bool cap_glb(token_id* glb_cap, token_id* glb_eph, token_id cap, token_id eph)
{
  cap_aliasing(glb_cap, glb_eph);
  cap_aliasing(&cap, &eph);

  if(is_cap_sub_cap(cap, eph, *glb_cap, *glb_eph))
  {
    *glb_cap = cap;
    *glb_eph = eph;
    return true;
  }

  if(is_cap_sub_cap(*glb_cap, *glb_eph, cap, eph))
    return true;

  if(is_cap_sub_cap(TK_TRN, TK_EPHEMERAL, *glb_cap, *glb_eph) &&
    is_cap_sub_cap(TK_TRN, TK_EPHEMERAL, cap, eph))
  {
    *glb_cap = TK_TRN;
    *glb_eph = TK_EPHEMERAL;
    return true;
  }

  if(is_cap_sub_cap(TK_ISO, TK_EPHEMERAL, *glb_cap, *glb_eph) &&
    is_cap_sub_cap(TK_ISO, TK_EPHEMERAL, cap, eph))
  {
    *glb_cap = TK_ISO;
    *glb_eph = TK_EPHEMERAL;
    return true;
  }

  return false;
}

static bool cap_series_replay_single(ast_t* type, token_id start,
  token_id start_eph, token_id* out_cap, token_id* out_eph,
  bool* out_saw_set, bool* out_seen_eph, int* out_view_count,
  capentry_kind_t* out_last_view)
{
  token_id cap = start;
  token_id eph = start_eph;
  bool after_conv = false;
  bool saw_set = is_cap_set(start);
  bool seen_eph = false;
  int view_count = 0;
  capentry_kind_t last_view = CAPENTRY_START;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_conversion(entry))
    {
      // A conversion gives the same capability whatever it starts from.
      cap = cap_entry_token(entry, CAP_ENTRY_RESULT);
      eph = type_eph(type);
      after_conv = true;
      saw_set = is_cap_set(cap);
      seen_eph = false;
      view_count = 0;
      last_view = CAPENTRY_START;
      continue;
    }

    if(cap_entry_is_eph(entry))
    {
      pony_assert(!after_conv);
      cap_eph_op_t op = (cap_eph_op_t)cap_entry_field(entry, CAP_ENTRY_OP1);
      eph = cap_apply_eph(cap, eph, op);
      seen_eph = true;
      continue;
    }

    // A view right after a conversion reads the ephemerality recorded when
    // that view was made; any other view reads the replayed ephemerality.
    token_id r_cap = cap;
    token_id r_eph = after_conv ?
      cap_entry_token(entry, CAP_ENTRY_IN_EPH) : eph;
    token_id k = cap_entry_token(entry, CAP_ENTRY_OP1);
    token_id k_eph = cap_entry_token(entry, CAP_ENTRY_OP2);
    capentry_kind_t kind = cap_entry_kind(entry);
    bool ok;

    if(kind == CAPENTRY_VIEW_UPPER)
      ok = cap_view_upper(k, k_eph, &r_cap, &r_eph);
    else
      ok = cap_view_lower(k, k_eph, &r_cap, &r_eph);

    if(!ok)
      return false;

    if(is_cap_set(k))
      saw_set = true;

    cap = r_cap;
    eph = r_eph;
    after_conv = false;
    view_count++;
    last_view = kind;
  }

  *out_cap = cap;

  if(out_eph != NULL)
    *out_eph = eph;

  if(out_saw_set != NULL)
    *out_saw_set = saw_set;

  if(out_seen_eph != NULL)
    *out_seen_eph = seen_eph;

  if(out_view_count != NULL)
    *out_view_count = view_count;

  if(out_last_view != NULL)
    *out_last_view = last_view;

  return true;
}

static bool cap_pair_add(token_id cap, token_id eph, token_id* caps,
  token_id* ephs, int* count)
{
  for(int i = 0; i < *count; i++)
  {
    if((caps[i] == cap) && (ephs[i] == eph))
      return true;
  }

  if(*count >= CAP_SPLIT_MAX)
    return false;

  caps[*count] = cap;
  ephs[*count] = eph;
  (*count)++;
  return true;
}

// Whether `start` or the result of a conversion in the changes of `type` is
// #send* or #any*.
static bool cap_series_meets_star(ast_t* type, token_id start)
{
  if(is_cap_star(start))
    return true;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_conversion(entry) &&
      is_cap_star(cap_entry_token(entry, CAP_ENTRY_RESULT)))
      return true;
  }

  return false;
}

// A capability that is above each of the `count` in `caps` if `upper` is true,
// and below each of them if not. Returns false if there is none. `count` isn't
// zero.
static bool cap_bound(const token_id* caps, const token_id* ephs, int count,
  bool upper, token_id* out_cap, token_id* out_eph)
{
  *out_cap = caps[0];
  *out_eph = ephs[0];
  cap_aliasing(out_cap, out_eph);

  for(int i = 1; i < count; i++)
  {
    if(upper)
      cap_lub(out_cap, out_eph, caps[i], ephs[i]);
    else if(!cap_glb(out_cap, out_eph, caps[i], ephs[i]))
      return false;
  }

  return true;
}

// Combine `count` capabilities, all that a type can have, into one: the one
// that is exactly these, or else one that is above each of them if `upper` is
// true and below each of them if not. Returns false if there is none.
static bool cap_combine(const token_id* caps, const token_id* ephs, int count,
  bool upper, token_id* out_cap, token_id* out_eph)
{
  capset_t set = CAPSET_NONE;

  for(int i = 0; i < count; i++)
    set |= capset_of(caps[i], ephs[i]);

  if(capset_name(set, out_cap, out_eph))
    return true;

  return (count > 0) && cap_bound(caps, ephs, count, upper, out_cap, out_eph);
}

// Append what the changes of `type` give from each member of `start` to `caps`
// and `ephs`, as cap_series_possible_caps does.
static bool cap_series_split_from(ast_t* type, token_id start,
  token_id start_eph, bool allow_partial, token_id* caps, token_id* ephs,
  int* count)
{
  cap_member_t starts[CAP_MEMBERS_MAX];
  int n = cap_members(start, start_eph, starts);

  for(int i = 0; i < n; i++)
  {
    token_id s_caps[CAP_SPLIT_MAX];
    token_id s_ephs[CAP_SPLIT_MAX];
    int s_count = 0;

    if(!cap_series_replay_split(type, starts[i], s_caps, s_ephs, &s_count))
    {
      if(!allow_partial)
        return false;

      continue;
    }

    for(int j = 0; j < s_count; j++)
    {
      if(!cap_pair_add(s_caps[j], s_ephs[j], caps, ephs, count))
        return false;
    }
  }

  return true;
}

// cap_series_replay when cap_series_meets_star holds. Each member of the set
// changes in its own way, so replay them one at a time.
static bool cap_series_replay_star(ast_t* type, token_id start,
  token_id start_eph, token_id* out_cap, token_id* out_eph)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  bool upper = true;

  if(!cap_series_split_from(type, start, start_eph, false, caps, ephs, &count))
    return false;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_view(entry))
      upper = cap_entry_kind(entry) == CAPENTRY_VIEW_UPPER;
  }

  return cap_combine(caps, ephs, count, upper, out_cap, out_eph);
}

bool cap_series_replay(ast_t* type, token_id start, token_id start_eph,
  token_id* out_cap, token_id* out_eph)
{
  if(cap_series_meets_star(type, start))
  {
    token_id eph;
    return cap_series_replay_star(type, start, start_eph, out_cap,
      (out_eph != NULL) ? out_eph : &eph);
  }

  token_id cap = TK_NONE;
  token_id eph = TK_NONE;
  bool saw_set = false;
  bool seen_eph = false;
  int view_count = 0;
  capentry_kind_t last_view = CAPENTRY_START;

  if(!cap_series_replay_single(type, start, start_eph, &cap, &eph, &saw_set,
    &seen_eph, &view_count, &last_view))
    return false;

  // Ephemerality steps and chained views do not commute with capability-set
  // view summaries (such as iso^->#read collapsing to val).
  if(saw_set && (last_view != CAPENTRY_START) && (seen_eph || (view_count > 1)))
  {
    cap_member_t members[CAP_MEMBERS_MAX];
    int count = cap_members(start, start_eph, members);
    token_id all_caps[CAP_SPLIT_MAX];
    token_id all_ephs[CAP_SPLIT_MAX];
    int all_count = 0;
    bool valid = true;

    for(int i = 0; i < count; i++)
    {
      token_id s_caps[CAP_SPLIT_MAX];
      token_id s_ephs[CAP_SPLIT_MAX];
      int s_count = 0;

      if(!cap_series_replay_split(type, members[i], s_caps, s_ephs, &s_count))
        return false;

      for(int j = 0; j < s_count; j++)
      {
        if(!cap_pair_add(s_caps[j], s_ephs[j], all_caps, all_ephs, &all_count))
          return false;

        if(is_cap_set(cap))
        {
          token_id bound_eph = cap_tracks_eph(s_caps[j]) ? eph : TK_NONE;

          if(!is_cap_sub_cap_constraint(s_caps[j], s_ephs[j], cap, bound_eph))
            valid = false;
        } else if(last_view == CAPENTRY_VIEW_UPPER) {
          if(!is_cap_sub_cap(s_caps[j], s_ephs[j], cap, eph))
            valid = false;
        } else {
          if(!is_cap_sub_cap(cap, eph, s_caps[j], s_ephs[j]))
            valid = false;
        }
      }
    }

    if(!valid && (all_count > 0) && !cap_bound(all_caps, all_ephs, all_count,
      last_view == CAPENTRY_VIEW_UPPER, &cap, &eph))
      return false;
  }

  *out_cap = cap;

  if(out_eph != NULL)
    *out_eph = eph;

  return true;
}

// Apply `first_entry` and its siblings to the state array `(s_cap, s_eph, *n)`.
// `conv_eph` is the ephemerality applied to non-star conversion results.
static bool cap_series_step_entries(ast_t* first_entry, token_id conv_eph,
  token_id* s_cap, token_id* s_eph, int* n)
{
  bool after_conv = false;

  // Whether the last change is a conversion to #send* or #any*, whose members
  // have their own ephemerality.
  bool own_eph = false;

  for(ast_t* entry = first_entry; entry != NULL; entry = ast_sibling(entry))
  {
    if(cap_entry_is_conversion(entry))
    {
      token_id result = cap_entry_token(entry, CAP_ENTRY_RESULT);
      own_eph = is_cap_star(result);
      cap_member_t results[CAP_MEMBERS_MAX];
      int m = cap_members(result, own_eph ? TK_NONE : conv_eph, results);

      if(m == 0)
        return false;

      for(int i = 0; i < m; i++)
      {
        s_cap[i] = results[i].cap;
        s_eph[i] = results[i].eph;
      }

      *n = m;
      after_conv = true;
      continue;
    }

    if(cap_entry_is_eph(entry))
    {
      pony_assert(!after_conv);
      cap_eph_op_t op = (cap_eph_op_t)cap_entry_field(entry, CAP_ENTRY_OP1);
      token_id n_cap[CAP_SPLIT_MAX];
      token_id n_eph[CAP_SPLIT_MAX];
      int m = 0;

      for(int i = 0; i < *n; i++)
      {
        token_id r_cap = s_cap[i];
        token_id r_eph = cap_apply_eph(r_cap, s_eph[i], op);

        if(!cap_pair_add(r_cap, r_eph, n_cap, n_eph, &m))
          return false;
      }

      for(int i = 0; i < m; i++)
      {
        s_cap[i] = n_cap[i];
        s_eph[i] = n_eph[i];
      }

      *n = m;
      continue;
    }

    cap_member_t k_members[CAP_MEMBERS_MAX];
    int k_count = cap_members(cap_entry_token(entry, CAP_ENTRY_OP1),
      cap_entry_token(entry, CAP_ENTRY_OP2), k_members);
    token_id n_cap[CAP_SPLIT_MAX];
    token_id n_eph[CAP_SPLIT_MAX];
    int m = 0;

    for(int i = 0; i < *n; i++)
    {
      for(int j = 0; j < k_count; j++)
      {
        token_id r_cap = s_cap[i];
        token_id r_eph = (after_conv && !own_eph) ?
          cap_entry_token(entry, CAP_ENTRY_IN_EPH) : s_eph[i];
        bool ok;

        if(cap_entry_kind(entry) == CAPENTRY_VIEW_UPPER)
          ok = cap_view_upper(k_members[j].cap, k_members[j].eph, &r_cap,
            &r_eph);
        else
          ok = cap_view_lower(k_members[j].cap, k_members[j].eph, &r_cap,
            &r_eph);

        if(!ok)
          continue;

        if(!cap_pair_add(r_cap, r_eph, n_cap, n_eph, &m))
          return false;
      }
    }

    if(m == 0)
      return false;

    for(int i = 0; i < m; i++)
    {
      s_cap[i] = n_cap[i];
      s_eph[i] = n_eph[i];
    }

    *n = m;
    after_conv = false;
    own_eph = false;
  }

  return true;
}

bool cap_series_replay_split(ast_t* type, cap_member_t start,
  token_id* caps, token_id* ephs, int* count)
{
  pony_assert(!is_cap_set(start.cap));

  if(start.cap == TK_NONE)
    return false;

  token_id s_cap[CAP_SPLIT_MAX];
  token_id s_eph[CAP_SPLIT_MAX];
  s_cap[0] = start.cap;
  s_eph[0] = start.eph;
  int n = 1;

  if(!cap_series_step_entries(cap_first_change(type), type_eph(type),
    s_cap, s_eph, &n))
    return false;

  for(int i = 0; i < n; i++)
  {
    caps[i] = s_cap[i];
    ephs[i] = s_eph[i];
  }

  *count = n;
  return true;
}

// The capabilities that the starts of two references to the same type
// parameter both allow, written into `out`, which has room for CAP_MEMBERS_MAX.
// Each reference has its own ephemerality, and this doesn't compare those. An
// ephemeral member of #send* or #any* is a capability of its own.
static int cap_series_shared_starts(ast_t* a, ast_t* b, cap_member_t* out)
{
  // A reference that is split into the members of #send* or #any* starts from
  // one of them. An iso^ can be the iso^ member, or the iso one with a later
  // `^`.
  bool a_eph = !is_cap_star(type_start_cap(a)) &&
    (type_start_eph(a) == TK_EPHEMERAL);
  bool b_eph = !is_cap_star(type_start_cap(b)) &&
    (type_start_eph(b) == TK_EPHEMERAL);
  cap_member_t a_caps[CAP_MEMBERS_MAX];
  cap_member_t b_caps[CAP_MEMBERS_MAX];
  int a_count = cap_members(type_start_cap(a), TK_NONE, a_caps);
  int b_count = cap_members(type_start_cap(b), TK_NONE, b_caps);
  int count = 0;

  for(int i = 0; i < a_count; i++)
  {
    for(int j = 0; j < b_count; j++)
    {
      if(a_caps[i].cap != b_caps[j].cap)
        continue;

      if(a_caps[i].eph == b_caps[j].eph)
        out[count++] = a_caps[i];
      else if(a_eph && (b_caps[j].eph == TK_EPHEMERAL))
        out[count++] = b_caps[j];
      else if(b_eph && (a_caps[i].eph == TK_EPHEMERAL))
        out[count++] = a_caps[i];
    }
  }

  return count;
}

bool cap_series_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, bool allow_partial)
{
  token_id start_cap = type_start_cap(type);

  if(start_cap == TK_NONE)
    return false;

  return cap_series_split_from(type, start_cap, type_start_eph(type),
    allow_partial, caps, ephs, count);
}

bool cap_series_can_be_aliased(ast_t* type)
{
  if(type_eph(type) == TK_ALIASED)
    return true;

  if(!cap_series_owns_eph(type))
    return false;

  if(type_start_cap(type) == TK_NONE)
    return true;

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!cap_series_possible_caps(type, caps, ephs, &count, true) || (count == 0))
    return true;

  for(int i = 0; i < count; i++)
  {
    if(ephs[i] == TK_ALIASED)
      return true;
  }

  return false;
}

bool cap_series_has_conversion(ast_t* type)
{
  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_conversion(entry))
      return true;
  }

  return false;
}

bool cap_series_conversion_keeps_eph(ast_t* type)
{
  if(cap_series_starts_with_replacement(type))
    return false;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_conversion(entry) &&
      cap_tracks_eph(cap_entry_token(entry, CAP_ENTRY_RESULT)))
      return true;
  }

  return false;
}

bool cap_series_ends_in_view(ast_t* type)
{
  bool in_view = false;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_view(entry))
      in_view = true;
    else if(cap_entry_is_conversion(entry))
      in_view = false;
  }

  return in_view;
}

bool cap_series_ends_in_chain(ast_t* type)
{
  bool in_chain = false;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_kind(entry) == CAPENTRY_CHAIN)
      in_chain = true;
    else if(cap_entry_is_conversion(entry) || cap_entry_is_view(entry))
      in_chain = false;
  }

  return in_chain;
}

bool cap_series_owns_eph(ast_t* type)
{
  bool owns = is_cap_star(type_start_cap(type));

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
    owns = !cap_entry_is_conversion(entry);

  return owns;
}

bool cap_series_eph_only(ast_t* type)
{
  ast_t* entry = cap_first_change(type);

  if(entry == NULL)
    return false;

  for(; entry != NULL; entry = ast_sibling(entry))
  {
    if(!cap_entry_is_eph(entry))
      return false;
  }

  return true;
}

bool cap_series_only_modifiers(ast_t* type)
{
  return cap_series_empty(type) || cap_series_eph_only(type);
}

bool type_has_eph_modifier(ast_t* type)
{
  return (type_eph(type) != TK_NONE) || cap_series_eph_only(type);
}

bool is_ephemeral_star(ast_t* type)
{
  return (ast_id(type) == TK_TYPEPARAMREF) &&
    is_cap_star(type_start_cap(type)) && (is_cap_star(type_cap(type)) ||
    (cap_series_eph_only(type) && (type_eph(type) == TK_EPHEMERAL)));
}

bool type_is_non_tracking_eph_leaf(ast_t* type)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_NOMINAL)
    return is_bare_nominal(type);

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    token_id c = type_cap(type);
    return !cap_series_empty(type) && !cap_series_owns_eph(type) &&
      !is_cap_set(c) && !cap_tracks_eph(c);
  }

  return false;
}

int cap_series_eph_ops(ast_t* type, cap_eph_op_t out[CAP_EPH_OPS_MAX])
{
  int count = 0;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    pony_assert(cap_entry_is_eph(entry) && (count < CAP_EPH_OPS_MAX));
    out[count++] = (cap_eph_op_t)cap_entry_field(entry, CAP_ENTRY_OP1);
  }

  return count;
}

int cap_series_modifiers(ast_t* type, token_id out[CAP_MODIFIERS_MAX])
{
  cap_eph_op_t ops[CAP_EPH_OPS_MAX];
  int op_count = cap_series_eph_ops(type, ops);
  int count = 0;

  for(int i = 0; i < op_count; i++)
  {
    switch(ops[i])
    {
      case CAP_EPH_ALIAS:
        out[count++] = TK_ALIASED;
        break;

      case CAP_EPH_CONSUME:
        out[count++] = TK_EPHEMERAL;
        break;

      case CAP_EPH_ALIAS_KEEP_EPH:
        out[count++] = TK_ALIASED;
        out[count++] = TK_EPHEMERAL;
        break;

      case CAP_EPH_STRIP:
        out[count++] = TK_EPHEMERAL;
        out[count++] = TK_ALIASED;
        break;

      default:
        return -1;
    }
  }

  return count;
}

bool cap_series_has_view(ast_t* type)
{
  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_view(entry))
      return true;
  }

  return false;
}

// Replay `sub` from `k` and `sub_eph`, and `super` from `k` and `super_eph`.
// When `k` is ephemeral, replay both from that. Compare the results with `cmp`.
// Sets `fail` when it returns false.
static bool cap_series_compare_start(ast_t* sub, ast_t* super, cap_member_t k,
  token_id sub_eph, token_id super_eph, cap_compare_t* cmp,
  cap_series_failure_t* fail)
{
  token_id sc, se, pc, pe;

  if(k.eph != TK_NONE)
  {
    sub_eph = k.eph;
    super_eph = k.eph;
  }

  if(!cap_series_replay(sub, k.cap, sub_eph, &sc, &se) ||
    !cap_series_replay(super, k.cap, super_eph, &pc, &pe))
  {
    fail->k = k;
    fail->sub_cap = type_cap(sub);
    fail->sub_eph = type_eph(sub);
    fail->super_cap = type_cap(super);
    fail->super_eph = type_eph(super);
    return false;
  }

  if(!cmp(sc, se, pc, pe))
  {
    fail->k = k;

    // The record of an `A!` for an iso^ starts with the `^`.
    if((cap_series_eph_only(sub) && (sub_eph == TK_EPHEMERAL)) ||
      (cap_series_eph_only(super) && (super_eph == TK_EPHEMERAL)))
      fail->k.eph = TK_EPHEMERAL;

    fail->sub_cap = sc;
    fail->sub_eph = se;
    fail->super_cap = pc;
    fail->super_eph = pe;
    return false;
  }

  return true;
}

bool cap_series_compare_permitted(ast_t* sub, ast_t* super, cap_compare_t* cmp,
  cap_series_failure_t* fail)
{
  pony_assert(ast_id(sub) == TK_TYPEPARAMREF);
  pony_assert(ast_id(super) == TK_TYPEPARAMREF);

  cap_member_t caps[CAP_MEMBERS_MAX];
  int count = cap_series_shared_starts(sub, super, caps);
  token_id sub_eph = type_start_eph(sub);
  token_id super_eph = type_start_eph(super);
  bool match_eph = is_cap_star(type_start_cap(sub)) ||
    is_cap_star(type_start_cap(super));
  count = typeparam_keep_permitted_caps(sub, caps, count, match_eph);
  count = typeparam_keep_permitted_caps(super, caps, count, match_eph);

  for(int i = 0; i < count; i++)
  {
    cap_member_t k = caps[i];

    if(!cap_series_compare_start(sub, super, k, sub_eph, super_eph, cmp, fail))
      return false;
  }

  return count > 0;
}

bool cap_series_compare(ast_t* sub, ast_t* super, cap_compare_t* cmp,
  cap_series_failure_t* fail)
{
  cap_member_t caps[CAP_MEMBERS_MAX];
  int count = cap_series_shared_starts(sub, super, caps);

  fail->k.cap = TK_NONE;
  fail->k.eph = TK_NONE;

  if(count == 0)
    return false;

  token_id sub_eph = type_start_eph(sub);
  token_id super_eph = type_start_eph(super);

  for(int i = 0; i < count; i++)
  {
    if(!cap_series_compare_start(sub, super, caps[i], sub_eph, super_eph, cmp,
      fail))
      return false;
  }

  return true;
}

bool cap_series_empty(ast_t* type)
{
  return cap_first_change(type) == NULL;
}

// type_set_eph without its assertions, for a capability and an ephemerality
// that were worked out together.
static void type_set_eph_raw(ast_t* type, token_id eph)
{
  ast_setid(ast_sibling(cap_node(type)), eph);
}

// Replay a type's recorded changes from its CAPENTRY_START and update its
// capability node id (and ephemerality for trailing views). Returns true when
// replay succeeded, or false when the start is TK_NONE or replay failed.
static bool cap_recompute(ast_t* type)
{
  ast_t* start = cap_start_entry(type);
  pony_assert((start != NULL) && (ast_sibling(start) != NULL));
  token_id start_cap = cap_entry_token(start, CAP_ENTRY_RESULT);
  token_id start_eph = cap_entry_token(start, CAP_ENTRY_RESULT_EPH);

  // A change that replaces is always the first.
  for(ast_t* entry = ast_sibling(ast_sibling(start)); entry != NULL;
    entry = ast_sibling(entry))
    pony_assert(!kind_replaces_changes(cap_entry_kind(entry)));

  // While the start isn't known, as sanitise leaves it until the passes set
  // it again, the capability isn't known either.
  token_id cap = TK_NONE;
  token_id eph = TK_NONE;
  bool replayed = false;

  if(start_cap != TK_NONE)
  {
    replayed = cap_series_replay(type, start_cap, start_eph, &cap, &eph);

    if(!replayed)
    {
      // A lower view recorded on a capability set can give no result from one
      // of its members, such as #read viewing trn. Keep the last non-eph
      // recorded result.
      ast_t* last_non_eph = NULL;

      for(ast_t* entry = cap_first_change(type); entry != NULL;
        entry = ast_sibling(entry))
      {
        if(!cap_entry_is_eph(entry))
          last_non_eph = entry;
      }

      pony_assert(last_non_eph != NULL);
      cap = cap_entry_token(last_non_eph, CAP_ENTRY_RESULT);
    }
  }

  ast_setid(cap_node(type), cap);

  if(replayed && cap_series_owns_eph(type))
    type_set_eph_raw(type, eph);

  return replayed;
}

static bool is_pending_alias_capset(ast_t* type);

// Make sure a type that is about to get a change has its start entry.
static void cap_ensure_start(ast_t* type)
{
  if(cap_start_entry(type) != NULL)
    return;

  ast_t* node = cap_node(type);
  token_id pending = is_pending_alias_capset(type) ? TK_TRUE : TK_NONE;
  ast_add(node, cap_entry_new(node, CAPENTRY_START, ast_id(node),
    type_eph(type), pending, TK_NONE, TK_NONE));
}

static void cap_eph_apply_triple(token_id* f_eph, token_id* f_none,
  token_id* f_aliased, cap_eph_op_t op)
{
  *f_eph = cap_apply_eph(TK_ISO, *f_eph, op);
  *f_none = cap_apply_eph(TK_ISO, *f_none, op);
  *f_aliased = cap_apply_eph(TK_ISO, *f_aliased, op);
}

// Map any non-identity reachable triple `(f(^), f(_), f(!))` to a canonical
// 1- or 2-entry CAPENTRY_EPH sequence so trailing runs stay bounded.
static size_t cap_eph_canonical_ops(token_id f_eph, token_id f_none,
  token_id f_aliased, cap_eph_op_t out[2])
{
  if((f_eph == TK_NONE) && (f_none == TK_ALIASED) &&
    (f_aliased == TK_ALIASED))
  {
    out[0] = CAP_EPH_ALIAS;
    return 1;
  }

  if((f_eph == TK_EPHEMERAL) && (f_none == TK_ALIASED) &&
    (f_aliased == TK_ALIASED))
  {
    out[0] = CAP_EPH_ALIAS_KEEP_EPH;
    return 1;
  }

  if((f_eph == TK_EPHEMERAL) && (f_none == TK_EPHEMERAL) &&
    (f_aliased == TK_ALIASED))
  {
    out[0] = CAP_EPH_CONSUME;
    return 1;
  }

  if((f_eph == TK_EPHEMERAL) && (f_none == TK_EPHEMERAL) &&
    (f_aliased == TK_NONE))
  {
    out[0] = CAP_EPH_UNALIAS;
    return 1;
  }

  if((f_eph == TK_NONE) && (f_none == TK_NONE) && (f_aliased == TK_ALIASED))
  {
    out[0] = CAP_EPH_STRIP;
    return 1;
  }

  if((f_eph == TK_ALIASED) && (f_none == TK_ALIASED) &&
    (f_aliased == TK_ALIASED))
  {
    out[0] = CAP_EPH_ALIAS;
    out[1] = CAP_EPH_ALIAS;
    return 2;
  }

  if((f_eph == TK_NONE) && (f_none == TK_NONE) && (f_aliased == TK_NONE))
  {
    out[0] = CAP_EPH_UNALIAS;
    out[1] = CAP_EPH_STRIP;
    return 2;
  }

  if((f_eph == TK_EPHEMERAL) && (f_none == TK_EPHEMERAL) &&
    (f_aliased == TK_EPHEMERAL))
  {
    out[0] = CAP_EPH_UNALIAS;
    out[1] = CAP_EPH_CONSUME;
    return 2;
  }

  if((f_eph == TK_EPHEMERAL) && (f_none == TK_NONE) && (f_aliased == TK_NONE))
  {
    out[0] = CAP_EPH_ALIAS;
    out[1] = CAP_EPH_UNALIAS;
    return 2;
  }

  pony_assert(0);
  return 0;
}

// What the CAPENTRY_EPH entries from `run_start` to the end of their parent do
// to each ephemerality state, as `(f(^), f(_), f(!))`.
static void cap_eph_run_triple(ast_t* run_start, token_id* f_eph,
  token_id* f_none, token_id* f_aliased)
{
  *f_eph = TK_EPHEMERAL;
  *f_none = TK_NONE;
  *f_aliased = TK_ALIASED;

  for(ast_t* entry = run_start; entry != NULL; entry = ast_sibling(entry))
  {
    cap_eph_op_t op = (cap_eph_op_t)cap_entry_field(entry, CAP_ENTRY_OP1);
    cap_eph_apply_triple(f_eph, f_none, f_aliased, op);
  }
}

static ast_t* cap_trailing_eph_run(ast_t* type, token_id* f_eph,
  token_id* f_none, token_id* f_aliased)
{
  ast_t* run_start = NULL;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_eph(entry))
    {
      if(run_start == NULL)
        run_start = entry;
    } else {
      run_start = NULL;
    }
  }

  cap_eph_run_triple(run_start, f_eph, f_none, f_aliased);
  return run_start;
}

// Replace the CAPENTRY_EPH run from `run_start` to the end of `holder`, which
// does `(f_eph, f_none, f_aliased)`, with the canonical entries for that run
// followed by `op`. Returns false if `op` changes nothing. No sequence of
// steps that changes something folds back to doing nothing.
static bool cap_eph_run_append(ast_t* holder, ast_t* run_start,
  token_id f_eph, token_id f_none, token_id f_aliased, cap_eph_op_t op,
  ast_t* pos)
{
  token_id n_eph = f_eph;
  token_id n_none = f_none;
  token_id n_aliased = f_aliased;
  cap_eph_apply_triple(&n_eph, &n_none, &n_aliased, op);

  if((n_eph == f_eph) && (n_none == f_none) && (n_aliased == f_aliased))
    return false;

  while(run_start != NULL)
  {
    ast_t* next = ast_sibling(run_start);
    ast_remove(run_start);
    run_start = next;
  }

  cap_eph_op_t canon[2];
  size_t count = cap_eph_canonical_ops(n_eph, n_none, n_aliased, canon);

  for(size_t i = 0; i < count; i++)
  {
    ast_append(holder, cap_entry_new(pos, CAPENTRY_EPH, TK_NONE, TK_NONE,
      (token_id)canon[i], TK_NONE, TK_NONE));
  }

  return true;
}

static void cap_append_eph_raw(ast_t* type, cap_eph_op_t op, ast_t* pos)
{
  token_id f_eph, f_none, f_aliased;
  ast_t* run_start = cap_trailing_eph_run(type, &f_eph, &f_none, &f_aliased);
  cap_eph_run_append(cap_node(type), run_start, f_eph, f_none, f_aliased, op,
    pos);
}

ast_t* arrow_mods(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  for(ast_t* child = ast_childidx(arrow, 2); child != NULL;
    child = ast_sibling(child))
  {
    if(ast_id(child) == TK_VIEWMODS)
      return child;
  }

  return NULL;
}

bool arrow_mods_empty(ast_t* arrow)
{
  return arrow_mods(arrow) == NULL;
}

bool arrow_mods_append(ast_t* arrow, cap_eph_op_t op, ast_t* pos)
{
  ast_t* mods = arrow_mods(arrow);
  token_id f_eph, f_none, f_aliased;
  cap_eph_run_triple((mods != NULL) ? ast_child(mods) : NULL, &f_eph, &f_none,
    &f_aliased);

  if(mods == NULL)
  {
    mods = ast_from(arrow, TK_VIEWMODS);
    ast_pass_record(mods, pass_prev(PASS_ALL));

    ast_add_sibling(ast_childidx(arrow, 1), mods);
  }

  // Every step changes what an empty record does, so a new record always gets
  // an entry.
  bool changed = cap_eph_run_append(mods, ast_child(mods), f_eph, f_none,
    f_aliased, op, pos);
  pony_assert(ast_child(mods) != NULL);
  return changed;
}

token_id arrow_mods_apply(ast_t* arrow, token_id cap, token_id eph)
{
  ast_t* mods = arrow_mods(arrow);

  if(mods == NULL)
    return eph;

  for(ast_t* entry = ast_child(mods); entry != NULL; entry = ast_sibling(entry))
  {
    cap_eph_op_t op = (cap_eph_op_t)cap_entry_field(entry, CAP_ENTRY_OP1);
    eph = cap_apply_eph(cap, eph, op);
  }

  return eph;
}

// iso stands in for every capability that tracks ephemerality: the steps act
// on an ephemerality the same way for iso and trn, and leave every other
// capability without one.
bool arrow_mods_may_leave_ephemeral(ast_t* arrow)
{
  return (arrow_mods_apply(arrow, TK_ISO, TK_EPHEMERAL) == TK_EPHEMERAL) ||
    (arrow_mods_apply(arrow, TK_ISO, TK_NONE) == TK_EPHEMERAL);
}

bool arrow_mods_may_end_aliased(ast_t* arrow)
{
  return (arrow_mods_apply(arrow, TK_ISO, TK_EPHEMERAL) == TK_ALIASED) ||
    (arrow_mods_apply(arrow, TK_ISO, TK_NONE) == TK_ALIASED);
}

void arrow_mods_apply_pair(ast_t* arrow, token_id* cap, token_id* eph)
{
  *eph = arrow_mods_apply(arrow, *cap, *eph);
  cap_aliasing(cap, eph);
}

size_t arrow_mods_ops(ast_t* arrow, cap_eph_op_t out[2])
{
  ast_t* mods = arrow_mods(arrow);
  size_t count = 0;

  if(mods == NULL)
    return 0;

  for(ast_t* entry = ast_child(mods); entry != NULL; entry = ast_sibling(entry))
  {
    pony_assert(count < 2);
    out[count++] = (cap_eph_op_t)cap_entry_field(entry, CAP_ENTRY_OP1);
  }

  return count;
}

const char* type_modifier_text(ast_t* type, size_t index)
{
  cap_eph_op_t ops[CAP_EPH_OPS_MAX];
  size_t count = 0;

  if(ast_id(type) == TK_ARROW)
    count = arrow_mods_ops(type, ops);
  else if((ast_id(type) == TK_TYPEPARAMREF) && cap_series_eph_only(type))
    count = (size_t)cap_series_eph_ops(type, ops);

  for(size_t i = 0; i < count; i++)
  {
    const char* first = NULL;
    const char* second = NULL;

    switch(ops[i])
    {
      case CAP_EPH_ALIAS: first = "!"; break;
      case CAP_EPH_ALIAS_KEEP_EPH: first = "!"; second = "^"; break;
      case CAP_EPH_CONSUME: first = "^"; break;
      case CAP_EPH_UNALIAS: first = "unaliased"; break;
      case CAP_EPH_STRIP: first = "^"; second = "!"; break;
    }

    if(index == 0)
      return first;

    index--;

    if(second != NULL)
    {
      if(index == 0)
        return second;

      index--;
    }
  }

  return NULL;
}

bool arrow_mods_equal(ast_t* a, ast_t* b)
{
  cap_eph_op_t a_ops[2];
  cap_eph_op_t b_ops[2];
  size_t a_count = arrow_mods_ops(a, a_ops);
  size_t b_count = arrow_mods_ops(b, b_ops);

  if(a_count != b_count)
    return false;

  for(size_t i = 0; i < a_count; i++)
  {
    if(a_ops[i] != b_ops[i])
      return false;
  }

  return true;
}

void arrow_mods_fingerprint(ast_t* arrow, void (*append)(uint32_t))
{
  cap_eph_op_t ops[2];
  size_t count = arrow_mods_ops(arrow, ops);
  append((uint32_t)count);

  for(size_t i = 0; i < count; i++)
    append((uint32_t)ops[i]);
}

bool cap_series_eph_is_noop(ast_t* type, cap_eph_op_t op)
{
  if(!cap_series_owns_eph(type))
    return true;

  token_id f_eph, f_none, f_aliased;
  cap_trailing_eph_run(type, &f_eph, &f_none, &f_aliased);

  token_id n_eph = f_eph;
  token_id n_none = f_none;
  token_id n_aliased = f_aliased;
  cap_eph_apply_triple(&n_eph, &n_none, &n_aliased, op);

  return (n_eph == f_eph) && (n_none == f_none) && (n_aliased == f_aliased);
}

bool cap_series_can_track_eph(ast_t* type)
{
  if(!cap_series_owns_eph(type))
    return false;

  if(type_start_cap(type) == TK_NONE)
    return true;

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!cap_series_possible_caps(type, caps, ephs, &count, false) ||
    (count == 0))
    return true;

  for(int i = 0; i < count; i++)
  {
    if(cap_tracks_eph(caps[i]))
      return true;
  }

  return false;
}

bool cap_series_needs_eph_op(ast_t* type, cap_eph_op_t op)
{
  if(!cap_series_owns_eph(type))
    return false;

  // Each operation makes #send* and #any* another capability.
  token_id old_eph = type_eph(type);
  bool summary_changes = is_cap_star(type_cap(type)) ||
    (cap_apply_eph(type_cap(type), old_eph, op) != old_eph);

  if(type_start_cap(type) == TK_NONE)
    return summary_changes || !cap_series_eph_is_noop(type, op);

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!cap_series_possible_caps(type, caps, ephs, &count, false) ||
    (count == 0))
    return summary_changes || !cap_series_eph_is_noop(type, op);

  bool any_tracking = false;
  bool any_changes = false;

  for(int i = 0; i < count; i++)
  {
    if(cap_tracks_eph(caps[i]))
      any_tracking = true;

    if(cap_apply_eph(caps[i], ephs[i], op) != ephs[i])
      any_changes = true;
  }

  if(!any_tracking)
    return false;

  if(summary_changes)
    return true;

  if(cap_series_eph_is_noop(type, op))
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
    return true;

  return any_changes;
}

// Adds the ephemerality operation `op` at the end of `dst`, for
// cap_series_append. After a conversion, `*eph` has it and there's no entry.
static void append_eph_step(ast_t* dst, cap_eph_op_t op, ast_t* pos,
  bool after_conversion, token_id* eph)
{
  if(!after_conversion)
    cap_append_eph_raw(dst, op, pos);

  // For #send* and #any*, only the entries say what the ephemerality is.
  if(!is_cap_star(type_cap(dst)))
    *eph = cap_apply_eph(type_cap(dst), *eph, op);
}

// Removes the recorded changes of `type` and its ephemerality before a change
// of kind `kind` that replaces them. The start capability stays, and so does
// whether it's a pending set. The type_is_instance mark stays too, unless a
// written capability replaces it.
static void cap_replace_changes(ast_t* type, capentry_kind_t kind)
{
  bool pending = type_starts_with_pending_capset(type);
  bool instance = (kind != CAPENTRY_ALIAS) && type_is_instance(type);
  type_clear_changes(type);
  type_set_eph_raw(type, TK_NONE);

  if(pending)
    ast_setflag(cap_node(type), AST_FLAG_WRITTEN_CAP);

  if(instance)
    ast_setflag(cap_node(type), AST_FLAG_CAP_INSTANCE);
}

bool cap_series_append(ast_t* dst, ast_t* src)
{
  ast_t* change = cap_first_change(src);

  if(change == NULL)
    return true;

  if(cap_series_starts_with_replacement(src))
    cap_replace_changes(dst, cap_entry_kind(change));

  bool after_conversion = !cap_series_empty(dst) && !cap_series_owns_eph(dst);
  token_id dst_eph = type_eph(dst);

  // The ephemerality before the first view or conversion of `src`.
  token_id eph = dst_eph;

  cap_ensure_start(dst);
  ast_t* d = cap_node(dst);
  token_id src_start_eph = type_start_eph(src);
  ast_t* pos = cap_start_entry(src);

  if(pos == NULL)
    pos = change;

  if(!cap_entry_is_conversion(change))
  {
    if(src_start_eph != TK_NONE)
      append_eph_step(dst, cap_eph_op(src_start_eph), pos, after_conversion,
        &eph);

    while((change != NULL) && cap_entry_is_eph(change))
    {
      append_eph_step(dst,
        (cap_eph_op_t)cap_entry_field(change, CAP_ENTRY_OP1), change,
        after_conversion, &eph);
      change = ast_sibling(change);
    }

    // After a conversion, the entry of the view has the ephemerality before it.
    if(after_conversion && (change != NULL) && cap_entry_is_view(change))
    {
      ast_append(d, cap_entry_new(change, cap_entry_kind(change),
        cap_entry_token(change, CAP_ENTRY_RESULT),
        cap_entry_token(change, CAP_ENTRY_RESULT_EPH),
        cap_entry_token(change, CAP_ENTRY_OP1),
        cap_entry_token(change, CAP_ENTRY_OP2),
        eph));
      change = ast_sibling(change);
    }
  }

  for(; change != NULL; change = ast_sibling(change))
    ast_append(d, ast_dup(change));

  bool replayed = cap_recompute(dst);

  // A conversion keeps the ephemerality before it. #send* and #any* can't have
  // one, so leave it out for a conversion to one of those.
  if((eph != dst_eph) && !cap_series_owns_eph(dst) &&
    !is_cap_star(type_cap(dst)))
    type_set_eph(dst, eph);

  return replayed;
}

int cap_entry_snprint(char* buf, size_t size, ast_t* entry)
{
  capentry_kind_t k = cap_entry_kind(entry);
  const char* kind = cap_entry_kind_names[k];

  if(k == CAPENTRY_EPH)
  {
    cap_eph_op_t op = (cap_eph_op_t)cap_entry_field(entry, CAP_ENTRY_OP1);
    pony_assert(op <= CAP_EPH_STRIP);
    return snprintf(buf, size, "(capentry %s %s)", kind, cap_eph_op_names[op]);
  }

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

  if(k == CAPENTRY_START)
  {
    return snprintf(buf, size, "(capentry %s%s ->%s%s)", kind,
      (op1 == TK_TRUE) ? ":pending" : "",
      cap_print(result),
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

static bool cap_pending_start_equal(ast_t* a, ast_t* b)
{
  bool a_pending = type_starts_with_pending_capset(a);
  bool b_pending = type_starts_with_pending_capset(b);

  if(a_pending != b_pending)
    return false;

  if(a_pending && (type_start_cap(a) != type_start_cap(b)))
    return false;

  return true;
}

bool cap_series_equal(ast_t* a, ast_t* b)
{
  if(!cap_pending_start_equal(a, b))
    return false;

  ast_t* ea = cap_first_change(a);
  ast_t* eb = cap_first_change(b);

  if((ea == NULL) && (eb == NULL))
    return true;

  if((ea == NULL) || (eb == NULL))
    return false;

  if(type_start_eph(a) != type_start_eph(b))
    return false;

  while((ea != NULL) && (eb != NULL))
  {
    if(!cap_entry_same(ea, eb))
      return false;

    ea = ast_sibling(ea);
    eb = ast_sibling(eb);
  }

  return (ea == NULL) && (eb == NULL);
}

void cap_series_eph_triple(ast_t* type, ast_t** out_next, token_id* f_eph,
  token_id* f_none, token_id* f_aliased)
{
  *f_eph = TK_EPHEMERAL;
  *f_none = TK_NONE;
  *f_aliased = TK_ALIASED;

  ast_t* entry = cap_first_change(type);

  if((entry == NULL) || !cap_entry_is_conversion(entry))
  {
    token_id eph = type_start_eph(type);

    if(eph != TK_NONE)
      cap_eph_apply_triple(f_eph, f_none, f_aliased, cap_eph_op(eph));

    while((entry != NULL) && cap_entry_is_eph(entry))
    {
      cap_eph_op_t op = (cap_eph_op_t)cap_entry_field(entry, CAP_ENTRY_OP1);
      cap_eph_apply_triple(f_eph, f_none, f_aliased, op);
      entry = ast_sibling(entry);
    }
  }

  if(out_next != NULL)
    *out_next = entry;
}

static bool cap_entry_same_op(ast_t* a, ast_t* b, bool after_conv)
{
  capentry_kind_t ka = cap_entry_kind(a);
  capentry_kind_t kb = cap_entry_kind(b);

  if(ka != kb)
    return false;

  if(cap_entry_is_conversion(a))
    return cap_entry_token(a, CAP_ENTRY_RESULT) ==
      cap_entry_token(b, CAP_ENTRY_RESULT);

  if(cap_entry_is_eph(a))
    return cap_entry_field(a, CAP_ENTRY_OP1) ==
      cap_entry_field(b, CAP_ENTRY_OP1);

  if((cap_entry_token(a, CAP_ENTRY_OP1) !=
      cap_entry_token(b, CAP_ENTRY_OP1)) ||
    (cap_entry_token(a, CAP_ENTRY_OP2) !=
      cap_entry_token(b, CAP_ENTRY_OP2)))
    return false;

  if(after_conv &&
    (cap_entry_token(a, CAP_ENTRY_IN_EPH) !=
      cap_entry_token(b, CAP_ENTRY_IN_EPH)))
    return false;

  return true;
}

bool cap_changes_equal(ast_t* a, ast_t* b)
{
  if(!cap_pending_start_equal(a, b))
    return false;

  ast_t* ea = cap_first_change(a);
  ast_t* eb = cap_first_change(b);

  bool a_conv_first = (ea != NULL) && cap_entry_is_conversion(ea);
  bool b_conv_first = (eb != NULL) && cap_entry_is_conversion(eb);

  if(a_conv_first != b_conv_first)
    return false;

  if(!a_conv_first)
  {
    token_id a_eph, a_none, a_aliased;
    token_id b_eph, b_none, b_aliased;
    cap_series_eph_triple(a, &ea, &a_eph, &a_none, &a_aliased);
    cap_series_eph_triple(b, &eb, &b_eph, &b_none, &b_aliased);

    if((a_eph != b_eph) || (a_none != b_none) || (a_aliased != b_aliased))
      return false;

    if((ea == NULL) && (eb == NULL))
      return true;
  }

  if((ea == NULL) || (eb == NULL))
    return false;

  if(cap_series_owns_eph(a) != cap_series_owns_eph(b))
    return false;

  if(!cap_series_owns_eph(a) && (type_eph(a) != type_eph(b)))
    return false;

  bool after_conv = false;

  while((ea != NULL) && (eb != NULL))
  {
    if(!cap_entry_same_op(ea, eb, after_conv))
      return false;

    after_conv = cap_entry_is_conversion(ea);
    ea = ast_sibling(ea);
    eb = ast_sibling(eb);
  }

  return (ea == NULL) && (eb == NULL);
}

bool cap_param_replay_split(ast_t* type, cap_member_t start, token_id* caps,
  token_id* ephs, int* count)
{
  pony_assert(ast_id(type) == TK_TYPEPARAMREF);
  pony_assert(!is_cap_set(start.cap));

  if(type_starts_with_pending_capset(type))
  {
    cap_member_t members[CAP_MEMBERS_MAX];
    int m_count = 0;

    if(!cap_typeparam_possible_caps(type, members, &m_count))
      return false;

    *count = 0;

    for(int i = 0; i < m_count; i++)
    {
      if(!cap_pair_add(members[i].cap, members[i].eph, caps, ephs, count))
        return false;
    }

    return *count > 0;
  }

  if(start.cap == TK_NONE)
    return false;

  ast_t* entry = NULL;
  token_id f_eph, f_none, f_aliased;
  cap_series_eph_triple(type, &entry, &f_eph, &f_none, &f_aliased);

  token_id pre_conv_eph = TK_NONE;

  if(cap_tracks_eph(start.cap) && !cap_series_starts_with_replacement(type))
  {
    if(start.eph == TK_EPHEMERAL)
      pre_conv_eph = f_eph;
    else if(start.eph == TK_ALIASED)
      pre_conv_eph = f_aliased;
    else
      pre_conv_eph = f_none;
  }

  token_id s_cap[CAP_SPLIT_MAX];
  token_id s_eph[CAP_SPLIT_MAX];
  s_cap[0] = start.cap;
  s_eph[0] = pre_conv_eph;
  int n = 1;

  if(!cap_series_step_entries(entry, pre_conv_eph, s_cap, s_eph, &n))
    return false;

  // Keep in sync with reify_typeparamref_typearg in src/libponyc/type/reify.c:
  // when a non-empty series does not own ephemerality, apply type_eph after
  // replaying the series; otherwise inherited-signature comparison disagrees
  // with concrete reification.
  bool apply_tail = !cap_series_empty(type) && !cap_series_owns_eph(type) &&
    (type_eph(type) != TK_NONE);
  cap_eph_op_t tail_op = apply_tail ? cap_eph_op(type_eph(type)) :
    CAP_EPH_ALIAS;

  *count = 0;

  for(int i = 0; i < n; i++)
  {
    token_id r_cap = s_cap[i];
    token_id r_eph = apply_tail ?
      cap_apply_eph(r_cap, s_eph[i], tail_op) : s_eph[i];

    if(!cap_tracks_eph(r_cap))
      r_eph = TK_NONE;

    if(!cap_pair_add(r_cap, r_eph, caps, ephs, count))
      return false;
  }

  return *count > 0;
}

static bool cap_pairs_same(const token_id* a_caps, const token_id* a_ephs,
  int a_count, const token_id* b_caps, const token_id* b_ephs, int b_count)
{
  if(a_count != b_count)
    return false;

  for(int i = 0; i < a_count; i++)
  {
    bool found = false;

    for(int j = 0; j < b_count; j++)
    {
      if((a_caps[i] == b_caps[j]) && (a_ephs[i] == b_ephs[j]))
      {
        found = true;
        break;
      }
    }

    if(!found)
      return false;
  }

  return true;
}

bool cap_param_equal(ast_t* a, ast_t* b)
{
  pony_assert(ast_id(a) == TK_TYPEPARAMREF);
  pony_assert(ast_id(b) == TK_TYPEPARAMREF);

  if(cap_changes_equal(a, b))
    return true;

  ast_t* def_a = (ast_t*)ast_data(a);
  ast_t* def_b = (ast_t*)ast_data(b);

  if((def_a == NULL) || (def_b == NULL))
    return false;

  bool declared_only = cap_series_has_conversion(a) ||
    cap_series_has_conversion(b);
  capset_t set_a = typeparam_canon_or_permitted_capset(def_a, declared_only);
  capset_t set_b = (def_b == def_a) ? set_a :
    typeparam_canon_or_permitted_capset(def_b, declared_only);
  capset_t set = ((set_a == CAPSET_NONE) || (set_b == CAPSET_NONE)) ?
    CAPSET_ANY_STAR : (set_a | set_b);

  cap_member_t caps[CAP_PERMITTED_MEMBERS_MAX];
  int count = capset_permitted_members(set, caps);

  for(int i = 0; i < count; i++)
  {
    token_id raw_a_caps[CAP_SPLIT_MAX], raw_a_ephs[CAP_SPLIT_MAX];
    token_id raw_b_caps[CAP_SPLIT_MAX], raw_b_ephs[CAP_SPLIT_MAX];
    int raw_a_count = 0, raw_b_count = 0;

    if(!cap_param_replay_split(a, caps[i], raw_a_caps, raw_a_ephs,
        &raw_a_count) ||
      !cap_param_replay_split(b, caps[i], raw_b_caps, raw_b_ephs,
        &raw_b_count))
      return false;

    token_id a_caps[CAP_SPLIT_MAX], a_ephs[CAP_SPLIT_MAX];
    token_id b_caps[CAP_SPLIT_MAX], b_ephs[CAP_SPLIT_MAX];
    int a_count = 0, b_count = 0;

    for(int j = 0; j < raw_a_count; j++)
    {
      token_id c = raw_a_caps[j];
      token_id e = raw_a_ephs[j];
      cap_aliasing(&c, &e);
      if(!cap_pair_add(c, e, a_caps, a_ephs, &a_count))
        return false;
    }

    for(int j = 0; j < raw_b_count; j++)
    {
      token_id c = raw_b_caps[j];
      token_id e = raw_b_ephs[j];
      cap_aliasing(&c, &e);
      if(!cap_pair_add(c, e, b_caps, b_ephs, &b_count))
        return false;
    }

    if(!cap_pairs_same(a_caps, a_ephs, a_count, b_caps, b_ephs, b_count))
      return false;
  }

  return true;
}

token_id type_cap(ast_t* type)
{
  return ast_id(cap_node(type));
}

token_id type_eph(ast_t* type)
{
  return ast_id(ast_sibling(cap_node(type)));
}

// Whether `type` is #send* or #any* itself, and not a type parameter or a
// viewed type. A `!` or a `^` gives it another capability set. For a type
// parameter, the result also depends on what the type argument is.
static bool is_star_set(ast_t* type)
{
  return (ast_id(type) != TK_TYPEPARAMREF) && is_cap_star(type_cap(type)) &&
    !cap_series_has_view(type);
}

// Gives `type`, for which is_star_set is true, the set without iso^ and trn^,
// with the ephemerality `eph`.
static void star_set_replace(ast_t* type, token_id eph)
{
  type_replace_cap(type, cap_star_plain(type_cap(type)));
  type_set_eph_raw(type, eph);
}

void type_replace_cap_eph(ast_t* type, token_id cap, token_id eph)
{
  pony_assert(cap_series_empty(type));
  type_set_eph_raw(type, TK_NONE);
  type_set_start_cap(type, cap);
  type_set_eph(type, eph);
}

void type_set_pending_capset(ast_t* type, token_id cap, token_id eph)
{
  pony_assert(ast_id(type) == TK_TYPEPARAMREF);
  pony_assert(is_cap_set(cap));
  type_clear_changes(type);
  type_replace_cap_eph(type, cap, TK_NONE);
  ast_setflag(ast_childidx(type, 1), AST_FLAG_WRITTEN_CAP);
  type_set_eph(type, eph);
}

ast_t* type_eph_node(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return ast_childidx(type, 4);

    case TK_TYPEALIASREF:
      return ast_childidx(type, 3);

    case TK_TYPEPARAMREF:
      return ast_childidx(type, 2);

    default: {}
  }

  pony_assert(0);
  return NULL;
}

void type_set_eph(ast_t* type, token_id eph)
{
  if((eph != TK_NONE) && is_star_set(type))
  {
    star_set_replace(type, (eph == TK_ALIASED) ? TK_NONE : eph);
    return;
  }

  if((eph != TK_NONE) && is_cap_star(type_start_cap(type)) &&
    cap_series_empty(type))
  {
    type_apply_eph(type, cap_eph_op(eph), type);
    return;
  }

  // The recorded changes say what the ephemerality is. After a conversion to
  // another capability, the start doesn't matter.
  pony_assert(!cap_series_eph_only(type) || (eph == type_eph(type)));
  pony_assert((eph == TK_NONE) || !is_cap_star(type_cap(type)));
  pony_assert((eph == TK_NONE) || cap_series_has_conversion(type) ||
    !is_cap_star(type_start_cap(type)));
  type_set_eph_raw(type, eph);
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
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      return true;

    default: {}
  }

  return false;
}

bool is_bare_def(ast_t* def)
{
  if(def == NULL)
    return false;

  ast_t* annotation = ast_annotation(def);

  if((annotation == NULL) || (ast_id(annotation) != TK_ANNOTATION))
    return false;

  for(ast_t* elem = ast_child(annotation); elem != NULL;
    elem = ast_sibling(elem))
  {
    const char* name = ast_name(elem);

    if((name != NULL) && (strcmp(name, "ponyint_bare") == 0))
      return true;
  }

  return false;
}

bool is_bare_nominal(ast_t* type)
{
  return (type != NULL) && (ast_id(type) == TK_NOMINAL) &&
    is_bare_def((ast_t*)ast_data(type));
}

bool cap_compatible_with_bare(token_id cap)
{
  return (cap == TK_VAL) || (cap == TK_BOX) || (cap == TK_TAG) ||
    is_cap_set(cap);
}

static bool is_pending_alias_capset(ast_t* type)
{
  return (type != NULL) && (ast_id(type) == TK_TYPEPARAMREF) &&
    ast_checkflag(ast_childidx(type, 1), AST_FLAG_WRITTEN_CAP) &&
    cap_series_empty(type) && is_cap_set(type_start_cap(type));
}

bool type_starts_with_pending_capset(ast_t* type)
{
  if((type == NULL) || (ast_id(type) != TK_TYPEPARAMREF))
    return false;

  ast_t* start = cap_start_entry(type);

  if(start != NULL)
  {
    return (cap_entry_token(start, CAP_ENTRY_OP1) == TK_TRUE) &&
      is_cap_set(cap_entry_token(start, CAP_ENTRY_RESULT));
  }

  return is_pending_alias_capset(type);
}

bool cap_typeparam_pending_start(ast_t* type, token_id* out_cap,
  token_id* out_eph)
{
  pony_assert(type_starts_with_pending_capset(type));
  token_id cap = type_start_cap(type);

  if(cap == TK_NONE)
    return false;

  bool has_series = !cap_series_empty(type);
  bool eph_only = cap_series_eph_only(type);
  token_id eph = has_series ? TK_NONE : type_eph(type);

  if(eph_only || (type_start_eph(type) == TK_EPHEMERAL))
    eph = type_start_eph(type);

  cap_aliasing(&cap, &eph);
  *out_cap = cap;
  *out_eph = eph;
  return true;
}

bool cap_typeparam_is_capset_constraint(ast_t* type)
{
  if(!type_starts_with_pending_capset(type))
    return false;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_view(entry) &&
      is_cap_set(cap_entry_token(entry, CAP_ENTRY_OP1)))
      return false;
  }

  return cap_series_empty(type) || cap_series_eph_only(type) ||
    is_cap_set(type_cap(type));
}

void type_narrow_start_cap(ast_t* type, token_id cap)
{
  if(type_starts_with_pending_capset(type) && !is_cap_set(cap))
  {
    token_id eph = type_eph(type);
    type_convert(type, CAPENTRY_ALIAS, cap, cap, TK_NONE, TK_NONE, type);

    if(eph != TK_NONE)
      type_set_eph(type, eph);
  } else {
    type_set_start_cap(type, cap);
  }
}

capset_t cap_typeparam_possible_capset(ast_t* type)
{
  pony_assert((type != NULL) && (ast_id(type) == TK_TYPEPARAMREF));
  capset_t set = CAPSET_NONE;

  if(!type_starts_with_pending_capset(type))
  {
    token_id start_cap = type_start_cap(type);

    if(start_cap == TK_NONE)
      return CAPSET_NONE;

    cap_member_t starts[CAP_MEMBERS_MAX];
    int start_count = capset_members(capset_of(start_cap, TK_NONE), starts);

    for(int i = 0; i < start_count; i++)
    {
      token_id r_caps[CAP_SPLIT_MAX];
      token_id r_ephs[CAP_SPLIT_MAX];
      int r_count = 0;

      if(!cap_param_replay_split(type, starts[i], r_caps, r_ephs, &r_count))
        return CAPSET_NONE;

      for(int j = 0; j < r_count; j++)
        set |= capset_of(r_caps[j], r_ephs[j]);
    }

    return set;
  }

  if(cap_series_empty(type))
  {
    token_id c = type_cap(type);

    if(c == TK_NONE)
      return CAPSET_NONE;

    return capset_of(c, type_eph(type));
  }

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int n = 0;

  if(!cap_series_possible_caps(type, caps, ephs, &n, false))
    return CAPSET_NONE;

  bool apply_tail = !cap_series_owns_eph(type) && (type_eph(type) != TK_NONE);
  cap_eph_op_t tail_op = apply_tail ? cap_eph_op(type_eph(type)) :
    CAP_EPH_ALIAS;

  for(int i = 0; i < n; i++)
  {
    if(caps[i] == TK_NONE)
      continue;

    token_id e = apply_tail ?
      cap_apply_eph(caps[i], ephs[i], tail_op) : ephs[i];
    set |= capset_of(caps[i], e);
  }

  return set;
}

bool cap_typeparam_possible_caps(ast_t* type, cap_member_t* out, int* count)
{
  capset_t set = cap_typeparam_possible_capset(type);
  *count = capset_members(set, out);
  return *count > 0;
}

void cap_resolve_concrete_modifier(token_id* cap, token_id* eph)
{
  pony_assert(!is_cap_set(*cap));
  cap_aliasing(cap, eph);
}

token_id cap_series_last_conversion_result(ast_t* type)
{
  token_id result = TK_NONE;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_conversion(entry))
      result = cap_entry_token(entry, CAP_ENTRY_RESULT);
  }

  return result;
}

bool cap_series_last_conversion_resolved(ast_t* type, token_id* out_cap,
  token_id* out_eph)
{
  ast_t* last_conv = NULL;
  ast_t* first_view_after = NULL;

  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_conversion(entry))
    {
      last_conv = entry;
      first_view_after = NULL;
    } else if((last_conv != NULL) && (first_view_after == NULL) &&
      cap_entry_is_view(entry)) {
      first_view_after = entry;
    }
  }

  if(last_conv == NULL)
    return false;

  token_id c_cap = cap_entry_token(last_conv, CAP_ENTRY_RESULT);

  if((c_cap == TK_NONE) || is_cap_set(c_cap))
    return false;

  token_id c_eph = (first_view_after != NULL) ?
    cap_entry_token(first_view_after, CAP_ENTRY_IN_EPH) : type_eph(type);
  cap_resolve_concrete_modifier(&c_cap, &c_eph);

  if(out_cap != NULL)
    *out_cap = c_cap;

  if(out_eph != NULL)
    *out_eph = c_eph;

  return true;
}

token_id cap_series_incompatible_bare_cap(ast_t* type)
{
  for(ast_t* entry = cap_first_change(type); entry != NULL;
    entry = ast_sibling(entry))
  {
    if(cap_entry_is_conversion(entry))
    {
      token_id result = cap_entry_token(entry, CAP_ENTRY_RESULT);

      if(!cap_compatible_with_bare(result))
        return result;
    }
  }

  return TK_NONE;
}

bool cap_series_written_result(ast_t* type, token_id* out_cap,
  token_id* out_eph)
{
  if(!cap_series_is_written(type) || cap_series_ends_in_view(type))
    return false;

  token_id result = cap_series_last_conversion_result(type);

  if(result == TK_NONE)
    return false;

  if(out_cap != NULL)
    *out_cap = result;

  if(out_eph != NULL)
    *out_eph = type_eph(type);

  return true;
}

bool type_normalize_bare_cap(ast_t* type, token_id cap)
{
  if(!is_bare_nominal(type) || !cap_compatible_with_bare(cap))
    return false;

  token_id bad = cap_series_incompatible_bare_cap(type);
  token_id cur = (bad != TK_NONE) ? bad : type_cap(type);

  if((cur == TK_NONE) || cap_compatible_with_bare(cur))
  {
    type_replace_cap(type, TK_VAL);
    type_set_eph_raw(type, TK_NONE);
  }

  // Otherwise preserve the existing incompatible capability on the bare
  // nominal so outer conversions do not erase it before validation.
  return true;
}

void type_set_canonical_eph(ast_t* type, int alias_count, bool consume_eph,
  bool c0_is_eph, ast_t* pos)
{
  pony_assert(ast_id(type) == TK_TYPEPARAMREF);
  type_clear_changes(type);
  type_set_eph_raw(type, TK_NONE);

  if(consume_eph)
  {
    pony_assert(alias_count == 0);
    type_set_eph(type, TK_EPHEMERAL);
  } else if(alias_count > 0) {
    if(!c0_is_eph)
    {
      pony_assert(alias_count == 1);
      type_set_eph(type, TK_ALIASED);
    } else {
      pony_assert(is_cap_star(type_start_cap(type)));
      cap_ensure_start(type);

      for(int i = 0; i < alias_count; i++)
        cap_append_eph_raw(type, CAP_EPH_ALIAS, (pos != NULL) ? pos : type);

      cap_recompute(type);
    }
  }
}

void type_convert(ast_t* type, capentry_kind_t kind, token_id result,
  token_id op1, token_id op2, token_id in_eph, ast_t* pos)
{
  pony_assert(pos != NULL);
  pony_assert(ast_id(type) != TK_TYPEALIASREF);
  pony_assert((kind != CAPENTRY_VIEW_UPPER) && (kind != CAPENTRY_VIEW_LOWER) &&
    (kind != CAPENTRY_EPH) && (kind != CAPENTRY_START));

  // These can give the result for a whole type, but don't replace the `^`
  // before it. That's safe only if the result can't have one.
  pony_assert((ast_id(type) != TK_TYPEPARAMREF) || !cap_tracks_eph(result) ||
    ((kind != CAPENTRY_CHAIN) && (kind != CAPENTRY_RECOVER_OUTER) &&
    (kind != CAPENTRY_LOOKUP_RECEIVER)));

  if(type_normalize_bare_cap(type, result))
    return;

  if(kind_replaces_changes(kind))
  {
    cap_replace_changes(type, kind);
    in_eph = TK_NONE;
  }

  // A change to the capability a type already has changes nothing when there
  // is no trailing view and either the type is concrete or the result is a
  // capability set. With a trailing view, still record the conversion so it
  // terminates the view run before the caller updates ephemerality. The set on
  // a type parameter of an alias can come from its constraint. The type
  // argument can have another capability, so the change is still needed.
  bool of_alias = (ast_id(type) == TK_TYPEPARAMREF) &&
    is_alias_typeparam((ast_t*)ast_data(type));

  if(!cap_series_ends_in_view(type) && !of_alias &&
    ((ast_id(type) == TK_NOMINAL) || is_cap_set(result)) &&
    (result == type_cap(type)))
    return;

  cap_ensure_start(type);
  ast_append(cap_node(type), cap_entry_new(pos, kind, result, TK_NONE, op1,
    op2, in_eph));
  cap_recompute(type);
}

bool type_apply_eph(ast_t* type, cap_eph_op_t op, ast_t* pos)
{
  pony_assert(pos != NULL);
  pony_assert(ast_id(type) != TK_TYPEALIASREF);

  if(!cap_series_owns_eph(type))
    return false;

  if(is_star_set(type))
  {
    bool aliased = (op == CAP_EPH_ALIAS) || (op == CAP_EPH_STRIP);
    star_set_replace(type, aliased ? TK_NONE : TK_EPHEMERAL);
    return true;
  }

  cap_ensure_start(type);
  cap_append_eph_raw(type, op, pos);

  if(cap_recompute(type))
    return true;

  // Until a type parameter's constraint gives its capability, there's only the
  // record.
  if(type_start_cap(type) != TK_NONE)
    type_set_eph(type, cap_apply_eph(type_cap(type), type_eph(type), op));

  return false;
}

void type_change_eph(ast_t* type, cap_eph_op_t op, ast_t* pos)
{
  if(type_must_record_eph(type))
    type_record_eph(type, op, pos);
  else if(cap_series_owns_eph(type))
    type_apply_eph(type, op, pos);
  else
    type_set_eph(type, cap_apply_eph(type_cap(type), type_eph(type), op));
}

bool type_must_record_eph(ast_t* type)
{
  return (ast_id(type) == TK_TYPEPARAMREF) &&
    (type_start_cap(type) == TK_NONE) && cap_series_only_modifiers(type);
}

void type_record_eph(ast_t* type, cap_eph_op_t op, ast_t* pos)
{
  pony_assert(ast_id(type) == TK_TYPEPARAMREF);
  pony_assert(type_start_cap(type) == TK_NONE);
  pony_assert(cap_series_only_modifiers(type));

  // If there are recorded changes, they already include every earlier `!` and
  // `^`.
  token_id eph = cap_series_empty(type) ? type_eph(type) : TK_NONE;
  type_set_eph_raw(type, TK_NONE);
  cap_ensure_start(type);

  if(eph != TK_NONE)
    cap_append_eph_raw(type, cap_eph_op(eph), pos);

  cap_append_eph_raw(type, op, pos);

  // cap_series_equal is false for a recorded `!` or `^` and the same one
  // written, so leave a single one as written.
  cap_eph_op_t ops[CAP_EPH_OPS_MAX];

  if((cap_series_eph_ops(type, ops) == 1) &&
    ((ops[0] == CAP_EPH_ALIAS) || (ops[0] == CAP_EPH_CONSUME)))
  {
    type_clear_changes(type);
    type_set_eph_raw(type,
      (ops[0] == CAP_EPH_ALIAS) ? TK_ALIASED : TK_EPHEMERAL);
  }
}

cap_eph_op_t cap_eph_op(token_id eph)
{
  pony_assert((eph == TK_ALIASED) || (eph == TK_EPHEMERAL));
  return (eph == TK_ALIASED) ? CAP_EPH_ALIAS : CAP_EPH_CONSUME;
}

void type_view(ast_t* type, capentry_kind_t kind, token_id result,
  token_id result_eph, token_id k, token_id k_eph, token_id in_eph,
  ast_t* pos)
{
  pony_assert(pos != NULL);
  pony_assert(ast_id(type) != TK_TYPEALIASREF);
  pony_assert((kind == CAPENTRY_VIEW_UPPER) || (kind == CAPENTRY_VIEW_LOWER));

  // On a concrete type without a trailing view or capability set, a single-cap
  // view that changes neither capability nor ephemerality is the identity.
  if((ast_id(type) == TK_NOMINAL) && !cap_series_ends_in_view(type) &&
    !is_cap_set(type_cap(type)) && !is_cap_set(k) &&
    (result == type_cap(type)) && (result_eph == in_eph))
  {
    type_set_eph(type, result_eph);
    return;
  }

  cap_ensure_start(type);
  ast_append(cap_node(type), cap_entry_new(pos, kind, result, result_eph, k,
    k_eph, in_eph));

  if(!cap_recompute(type))
    type_set_eph(type, result_eph);
}

token_id type_start_cap(ast_t* type)
{
  ast_t* start = cap_start_entry(type);

  if(start != NULL)
    return cap_entry_token(start, CAP_ENTRY_RESULT);

  return ast_id(cap_node(type));
}

token_id type_start_eph(ast_t* type)
{
  ast_t* start = cap_start_entry(type);

  if(start != NULL)
    return cap_entry_token(start, CAP_ENTRY_RESULT_EPH);

  return type_eph(type);
}

// Whether a type argument for the type parameter that `typeparamref` refers to
// can be an iso^ or a trn^. Also returns true if the constraint outside of
// every condition has no capability.
static bool type_arg_can_be_ephemeral(ast_t* typeparamref)
{
  token_id cap = typeparam_declared_cap(typeparamref);
  return (cap == TK_NONE) || is_cap_star(cap);
}

void type_set_instance(ast_t* type, token_id cap, token_id eph)
{
  pony_assert(ast_id(type) == TK_TYPEPARAMREF);
  type_clear_changes(type);
  type_set_eph(type, TK_NONE);
  type_set_start_cap(type, cap);
  type_set_eph(type, eph);

  if(eph == TK_EPHEMERAL)
    ast_setflag(cap_node(type), AST_FLAG_CAP_INSTANCE);
}

bool type_is_instance(ast_t* type)
{
  return (ast_id(type) == TK_TYPEPARAMREF) &&
    (ast_checkflag(cap_node(type), AST_FLAG_CAP_INSTANCE) != 0);
}

void type_mark_instances(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        type_mark_instances(child);
      break;

    case TK_TYPEPARAMREF:
      if(cap_series_empty(type) && (type_eph(type) == TK_EPHEMERAL))
        ast_setflag(cap_node(type), AST_FLAG_CAP_INSTANCE);
      break;

    default: {}
  }
}

bool type_alias_instance(ast_t* type)
{
  if(!type_is_instance(type) || !cap_series_empty(type) ||
    (type_eph(type) != TK_EPHEMERAL))
    return false;

  cap_ensure_start(type);
  cap_append_eph_raw(type, CAP_EPH_ALIAS, type);
  cap_recompute(type);
  return true;
}

void type_set_start_cap(ast_t* type, token_id cap)
{
  pony_assert(cap_series_empty(type) || (ast_id(type) == TK_TYPEPARAMREF) ||
    (type_start_cap(type) == TK_NONE));

  // type_record_eph records more than one `!` or `^` while the capability isn't
  // known. If no type argument can be ephemeral, a single one, or none, does
  // the same as all of them. `cap` doesn't show that for the subject of an
  // iftype condition: it's the capability of the narrowing, and the condition
  // is checked for every type argument of the declared type parameter.
  if((cap != TK_NONE) && !is_cap_star(cap) &&
    (type_start_cap(type) == TK_NONE) && cap_series_eph_only(type) &&
    !type_arg_can_be_ephemeral(type))
  {
    token_id on_eph;
    token_id on_none;
    token_id on_aliased;
    cap_series_eph_triple(type, NULL, &on_eph, &on_none, &on_aliased);
    type_clear_changes(type);
    type_set_eph_raw(type, on_none);
  }

  ast_t* node = cap_node(type);
  ast_t* start = cap_start_entry(type);

  if(start == NULL)
  {
    token_id eph = type_eph(type);

    if(is_cap_star(cap))
      type_set_eph_raw(type, TK_NONE);

    ast_setid(node, cap);

    if(is_cap_star(cap))
      type_set_eph(type, eph);

    return;
  }

  // A recorded entry is never modified, so the start entry is replaced,
  // preserving its recorded starting ephemerality. A set that holds iso^ has no
  // ephemerality of its own, so with a `!` or a `^` it's the set without iso^.
  token_id start_eph = cap_entry_token(start, CAP_ENTRY_RESULT_EPH);

  if(is_cap_star(cap) && (start_eph != TK_NONE))
    cap_aliasing(&cap, &start_eph);

  token_id pending = is_cap_set(cap) ?
    cap_entry_token(start, CAP_ENTRY_OP1) : TK_NONE;
  ast_t* r_start = cap_entry_new(node, CAPENTRY_START, cap, start_eph, pending,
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

  if(ast_id(type) == TK_TYPEPARAMREF)
    ast_clearflag(node, AST_FLAG_WRITTEN_CAP | AST_FLAG_CAP_INSTANCE);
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

  if(count > 0)
    append((uint32_t)type_start_eph(type));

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

token_id cap_box_this(token_id cap, token_id eph, bool kept)
{
  cap_aliasing(&cap, &eph);

  switch(cap)
  {
    case TK_TRN:
      return (!kept && (eph == TK_EPHEMERAL)) ? TK_REF : TK_BOX;

    case TK_ISO:
    case TK_REF:
      return TK_REF;

    case TK_VAL:
      return TK_VAL;

    case TK_BOX:
    case TK_TAG:
      return TK_BOX;

    default:
      return TK_NONE;
  }
}

uint8_t cap_box_this_mask(token_id cap, token_id eph, bool kept)
{
  switch(cap_box_this(cap, eph, kept))
  {
    case TK_REF: return CAP_DISPATCH_MASK_REF;
    case TK_VAL: return CAP_DISPATCH_MASK_VAL;
    case TK_BOX: return CAP_DISPATCH_MASK_BOX;
    default: return CAP_DISPATCH_MASK_NONE;
  }
}

static bool cap_isect_meet(token_id* c1, token_id* e1, token_id c2, token_id e2)
{
  cap_aliasing(c1, e1);
  cap_aliasing(&c2, &e2);

  if(is_cap_sub_cap(c2, e2, *c1, *e1))
  {
    *c1 = c2;
    *e1 = e2;
    return true;
  }

  return is_cap_sub_cap(*c1, *e1, c2, e2);
}

static uint8_t concrete_pair_bit(token_id c, token_id e)
{
  cap_aliasing(&c, &e);

  switch(c)
  {
    case TK_ISO: return (e == TK_EPHEMERAL) ? (1u << 0) : (1u << 1);
    case TK_TRN: return (e == TK_EPHEMERAL) ? (1u << 2) : (1u << 3);
    case TK_REF: return (1u << 4);
    case TK_VAL: return (1u << 5);
    case TK_BOX: return (1u << 6);
    case TK_TAG: return (1u << 7);
    default: return 0;
  }
}

static void concrete_bit_to_pair(int bit, token_id* c, token_id* e)
{
  static const token_id caps[8] = {
    TK_ISO, TK_ISO, TK_TRN, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG
  };
  static const token_id ephs[8] = {
    TK_EPHEMERAL, TK_NONE, TK_EPHEMERAL, TK_NONE,
    TK_NONE, TK_NONE, TK_NONE, TK_NONE
  };
  *c = caps[bit];
  *e = ephs[bit];
}

static bool extract_concrete_single_cap(ast_t* type, token_id* cap,
  token_id* eph)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      *cap = ast_id(type);
      *eph = ((*cap == TK_ISO) || (*cap == TK_TRN)) ?
        ast_bare_cap_eph(type) : TK_NONE;
      cap_aliasing(cap, eph);
      return true;

    case TK_NOMINAL:
    {
      if(is_bare_nominal(type))
      {
        *cap = TK_VAL;
        *eph = TK_NONE;
        return true;
      }

      if(cap_series_ends_in_view(type))
        return false;

      token_id c = type_cap(type);
      token_id e = type_eph(type);
      cap_aliasing(&c, &e);

      if(is_cap_set(c) || (c == TK_NONE))
        return false;

      *cap = c;
      *eph = e;
      return true;
    }

    default:
      return false;
  }
}

static bool cap_type_can_be_union_rec(ast_t* type, cap_tp_union_fn tp_fn,
  cap_step_fn step_fn, void* ctx, alias_memo_t** seen)
{
  if(type == NULL)
    return false;

  if((step_fn != NULL) && !step_fn(ctx))
    return true;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return true;

    case TK_TYPEPARAMREF:
      return (tp_fn != NULL) ? tp_fn(type, ctx) : true;

    case TK_ARROW:
      return cap_type_can_be_union_rec(ast_child(type), tp_fn, step_fn, ctx,
          seen) ||
        cap_type_can_be_union_rec(ast_childidx(type, 1), tp_fn, step_fn, ctx,
          seen);

    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(cap_type_can_be_union_rec(c, tp_fn, step_fn, ctx, seen))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
    {
      const void* ignored = NULL;

      if((*seen != NULL) && alias_memo_get(*seen, type, &ignored))
        return false;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return true;

      bool res = cap_type_can_be_union_rec(unfolded, tp_fn, step_fn, ctx,
        seen);
      ast_free_unattached(unfolded);
      return res;
    }

    default:
      return false;
  }
}

static bool cap_type_can_be_union(ast_t* type, cap_tp_union_fn tp_fn,
  cap_step_fn step_fn, void* ctx)
{
  alias_memo_t* seen = NULL;
  bool res = cap_type_can_be_union_rec(type, tp_fn, step_fn, ctx, &seen);
  alias_memo_free(seen);
  return res;
}

// A set of pairs, one concrete_pair_bit for each. As a combination, it holds
// the pairs that a receiver has together at one instantiation. There is more
// than one if the receiver is a union, or an intersection or arrow with a union
// in it.
typedef uint8_t cap_pairs_t;

#define CAP_PAIR_COUNT 8

// What pair i of one type and pair j of another give together, or 0 if they
// give nothing.
typedef cap_pairs_t cap_pair_table_t[CAP_PAIR_COUNT][CAP_PAIR_COUNT];

struct cap_dispatch_frame_t
{
  ast_t* ref;
  bool hit_cycle;
  struct cap_dispatch_frame_t* prev;
};

struct cap_dispatch_result_t
{
  cap_dispatch_status_t status;
  cap_combos_t combos;
  struct cap_dispatch_result_t* next;
};

static bool cap_dispatch_frame_active(cap_dispatch_frame_t* active,
  ast_t* ref)
{
  for(cap_dispatch_frame_t* a = active; a != NULL; a = a->prev)
  {
    if(type_same_tree(a->ref, ref))
    {
      for(cap_dispatch_frame_t* c = active; c != NULL; c = c->prev)
      {
        c->hit_cycle = true;

        if(c == a)
          break;
      }

      return true;
    }
  }

  return false;
}

void cap_dispatch_memo_free(cap_dispatch_memo_t* memo)
{
  alias_memo_free(memo->aliases);
  memo->aliases = NULL;

  while(memo->results != NULL)
  {
    cap_dispatch_result_t* next = memo->results->next;
    POOL_FREE(cap_dispatch_result_t, memo->results);
    memo->results = next;
  }
}

static void combos_add(cap_combos_t* set, cap_pairs_t pairs)
{
  if(pairs != 0)
    set->bits[pairs >> 6] |= (uint64_t)1 << (pairs & 63);
}

static void combos_add_subsets(cap_combos_t* set, cap_pairs_t pairs)
{
  for(unsigned int sub = pairs; sub != 0; sub = (sub - 1) & pairs)
    combos_add(set, (cap_pairs_t)sub);
}

static bool combos_empty(const cap_combos_t* set)
{
  return (set->bits[0] | set->bits[1] | set->bits[2] | set->bits[3]) == 0;
}

// The first combination in `set` after `prev`, or 0 if there are no more. Start
// with 0, which is never in a set.
static cap_pairs_t combos_next(const cap_combos_t* set, cap_pairs_t prev)
{
  for(int i = prev + 1; i < 256; i++)
  {
    uint64_t rest = set->bits[i >> 6] >> (i & 63);

    if(rest == 0)
      i |= 63;
    else if((rest & 1) != 0)
      return (cap_pairs_t)i;
  }

  return 0;
}

static cap_pairs_t combos_all_pairs(const cap_combos_t* set)
{
  cap_pairs_t all = 0;

  for(cap_pairs_t p = combos_next(set, 0); p != 0; p = combos_next(set, p))
    all |= p;

  return all;
}

// Adds each combination that several of those in `set` give together.
static void combos_add_joins(cap_combos_t* set)
{
  cap_pairs_t all = combos_all_pairs(set);

  for(unsigned int join = all; join != 0; join = (join - 1) & all)
  {
    cap_pairs_t found = 0;

    for(cap_pairs_t p = combos_next(set, 0); p != 0; p = combos_next(set, p))
    {
      if((p & ~join) == 0)
        found |= p;
    }

    combos_add(set, found);
  }
}

void cap_combos_merge(cap_combos_t* set, const cap_combos_t* other)
{
  for(int i = 0; i < 4; i++)
    set->bits[i] |= other->bits[i];
}

// What the members of a union give together if they are one type with different
// capabilities. A subtype adds nothing to a union, and an iso^ or trn^ is a
// subtype of a val.
static cap_pairs_t pairs_of_one_type(cap_pairs_t pairs)
{
  if((pairs & concrete_pair_bit(TK_VAL, TK_NONE)) != 0)
    pairs &= (cap_pairs_t)~(concrete_pair_bit(TK_ISO, TK_EPHEMERAL) |
      concrete_pair_bit(TK_TRN, TK_EPHEMERAL));

  return pairs;
}

// Sets `out` to what each combination of `a` and each one of `b` give together,
// by `table`. With `one_type`, the pairs of `a` give one type with different
// capabilities when they are combined with the same pair of `b`.
static void combos_product(const cap_combos_t* a, const cap_combos_t* b,
  const cap_pair_table_t table, bool one_type, cap_combos_t* out)
{
  memset(out, 0, sizeof(cap_combos_t));

  for(cap_pairs_t x = combos_next(a, 0); x != 0; x = combos_next(a, x))
  {
    cap_pairs_t row[CAP_PAIR_COUNT] = {0};

    for(int i = 0; i < CAP_PAIR_COUNT; i++)
    {
      if((x & (1u << i)) == 0)
        continue;

      for(int j = 0; j < CAP_PAIR_COUNT; j++)
        row[j] |= table[i][j];
    }

    for(cap_pairs_t y = combos_next(b, 0); y != 0; y = combos_next(b, y))
    {
      cap_pairs_t pairs = 0;

      for(int j = 0; j < CAP_PAIR_COUNT; j++)
      {
        if((y & (1u << j)) != 0)
          pairs |= one_type ? pairs_of_one_type(row[j]) : row[j];
      }

      combos_add(out, pairs);
    }
  }
}

static uint8_t combos_this_mask(const cap_combos_t* set, bool kept)
{
  uint8_t mask = CAP_DISPATCH_MASK_NONE;

  for(cap_pairs_t p = combos_next(set, 0); p != 0; p = combos_next(set, p))
  {
    uint8_t joined = CAP_DISPATCH_MASK_NONE;

    for(int i = 0; i < CAP_PAIR_COUNT; i++)
    {
      if((p & (1u << i)) == 0)
        continue;

      token_id c, e;
      concrete_bit_to_pair(i, &c, &e);
      joined |= cap_box_this_mask(c, e, kept);
    }

    mask |= (cap_dispatch_mask_single(joined) != TK_NONE) ?
      joined : CAP_DISPATCH_MASK_BOX;
  }

  return mask;
}

static cap_dispatch_status_t dispatch_status_max(cap_dispatch_status_t a,
  cap_dispatch_status_t b)
{
  return (a > b) ? a : b;
}

static bool dispatch_step(const cap_dispatch_ops_t* ops)
{
  return (ops->step_ok == NULL) || ops->step_ok(ops->ctx);
}

static cap_dispatch_status_t dispatch_leaf(ast_t* node,
  const cap_dispatch_ops_t* ops, cap_combos_t* out)
{
  if(ops->leaf_caps == NULL)
    return CAP_DISPATCH_UNKNOWN;

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  cap_dispatch_status_t status = ops->leaf_caps(node, caps, ephs, &count,
    ops->ctx);
  pony_assert((status != CAP_DISPATCH_CYCLE) &&
    (status != CAP_DISPATCH_EMPTY));

  if(status != CAP_DISPATCH_OK)
    return status;

  cap_pairs_t all = 0;

  for(int i = 0; i < count; i++)
  {
    cap_pairs_t pair = concrete_pair_bit(caps[i], ephs[i]);

    if(pair == 0)
      return CAP_DISPATCH_UNKNOWN;

    combos_add(out, pair);
    all |= pair;
  }

  // The members of a union can have any of the pairs together.
  if(((all & (all - 1)) != 0) && cap_type_can_be_union(node,
    ops->tp_can_be_union, ops->step_ok, ops->ctx))
    combos_add_subsets(out, all);

  return CAP_DISPATCH_OK;
}

static cap_dispatch_status_t dispatch_recv_mask(ast_t* recv, bool kept,
  const cap_dispatch_ops_t* ops, cap_dispatch_frame_t* active,
  uint8_t* out_mask)
{
  *out_mask = CAP_DISPATCH_MASK_NONE;
  cap_combos_t combos;
  cap_dispatch_status_t status = cap_dispatch_combos(recv,
    CAP_DISPATCH_POS_TOP, ops, active, &combos);

  if(status != CAP_DISPATCH_OK)
    return status;

  if((ops->can_be_tuple != NULL) && ops->can_be_tuple(recv, ops->ctx))
    return CAP_DISPATCH_UNKNOWN;

  *out_mask = combos_this_mask(&combos, kept);
  return CAP_DISPATCH_OK;
}

// Whether the set for `type` can lack combinations, because `leaf_caps` doesn't
// list every pair and the members of a union in `type` can differ.
static bool may_lack_combos(ast_t* type, const cap_dispatch_ops_t* ops)
{
  return (ops->leaf_caps != NULL) && !ops->leaf_lists_all &&
    cap_type_can_be_union(type, ops->tp_can_be_union, ops->step_ok, ops->ctx);
}

static cap_dispatch_status_t dispatch_union(ast_t* type,
  cap_dispatch_pos_t pos, const cap_dispatch_ops_t* ops,
  cap_dispatch_frame_t* active, cap_combos_t* out)
{
  if((pos != CAP_DISPATCH_POS_PART) && (ops->try_union_split != NULL))
  {
    cap_dispatch_status_t status = CAP_DISPATCH_UNKNOWN;

    if(ops->try_union_split(type, pos, active, &status, out, ops->ctx))
      return status;
  }

  cap_dispatch_status_t worst = CAP_DISPATCH_CYCLE;
  bool has_member = false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    cap_combos_t member;
    cap_dispatch_status_t status = cap_dispatch_combos(child, pos, ops, active,
      &member);

    if(status == CAP_DISPATCH_UNDEFINED)
      return status;

    if(status != CAP_DISPATCH_OK)
      worst = dispatch_status_max(worst, status);

    if((status != CAP_DISPATCH_OK) || (worst > CAP_DISPATCH_EMPTY))
      continue;

    if(!has_member)
    {
      *out = member;
      has_member = true;
      continue;
    }

    cap_combos_t both;
    memset(&both, 0, sizeof(cap_combos_t));

    for(cap_pairs_t x = combos_next(out, 0); x != 0; x = combos_next(out, x))
    {
      for(cap_pairs_t y = combos_next(&member, 0); y != 0;
        y = combos_next(&member, y))
        combos_add(&both, x | y);
    }

    *out = both;
  }

  if(!has_member || (worst > CAP_DISPATCH_EMPTY))
    return worst;

  return CAP_DISPATCH_OK;
}

static void combos_meet_table(const cap_combos_t* a, const cap_combos_t* b,
  cap_pair_table_t table)
{
  cap_pairs_t a_pairs = combos_all_pairs(a);
  cap_pairs_t b_pairs = combos_all_pairs(b);
  memset(table, 0, sizeof(cap_pair_table_t));

  for(int i = 0; i < CAP_PAIR_COUNT; i++)
  {
    for(int j = 0; j < CAP_PAIR_COUNT; j++)
    {
      if(((a_pairs & (1u << i)) == 0) || ((b_pairs & (1u << j)) == 0))
        continue;

      token_id c1, e1, c2, e2;
      concrete_bit_to_pair(i, &c1, &e1);
      concrete_bit_to_pair(j, &c2, &e2);

      if(cap_isect_meet(&c1, &e1, c2, e2))
        table[i][j] = concrete_pair_bit(c1, e1);
    }
  }
}

static cap_dispatch_status_t dispatch_isect(ast_t* type,
  const cap_dispatch_ops_t* ops, cap_dispatch_frame_t* active,
  cap_combos_t* out)
{
  cap_dispatch_status_t worst = CAP_DISPATCH_CYCLE;
  bool has_member = false;
  bool empty_member = false;
  bool members_exist = true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    cap_combos_t member;
    cap_dispatch_status_t status = cap_dispatch_combos(child,
      CAP_DISPATCH_POS_PART, ops, active, &member);

    if(status == CAP_DISPATCH_UNDEFINED)
      return status;

    if(status == CAP_DISPATCH_EMPTY)
    {
      empty_member = true;
      continue;
    }

    if(status != CAP_DISPATCH_OK)
    {
      worst = dispatch_status_max(worst, status);
      continue;
    }

    if(empty_member || (worst != CAP_DISPATCH_CYCLE))
      continue;

    members_exist = members_exist && !combos_empty(&member);

    if(!has_member)
    {
      *out = member;
      has_member = true;
      continue;
    }

    cap_pair_table_t meet;
    combos_meet_table(out, &member, meet);
    cap_combos_t both;
    combos_product(out, &member, meet, false, &both);
    *out = both;
  }

  if(empty_member)
    return CAP_DISPATCH_EMPTY;

  // If the capabilities of a member aren't known, an empty meet of the others
  // doesn't make the intersection empty. The meet of ref and val is empty, but
  // the one of ref, iso^ and val isn't.
  if(!has_member || (worst != CAP_DISPATCH_CYCLE))
    return worst;

  if(members_exist && combos_empty(out))
    return CAP_DISPATCH_EMPTY;

  if(may_lack_combos(type, ops))
    combos_add_subsets(out, combos_all_pairs(out));

  return CAP_DISPATCH_OK;
}

// Whether the type at the right end of the arrows in `type` is written as a
// union or an alias. Then the members of the arrow's result can differ in
// capability.
static bool arrow_end_may_be_union(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
    type = ast_childidx(type, 1);

  return (ast_id(type) == TK_UNIONTYPE) || (ast_id(type) == TK_TYPEALIASREF);
}

// Whether the right side of `arrow` is, through any aliases, a union or another
// arrow. Also true if the aliases can't be unfolded to an end. Evaluating the
// right side then gives the status for that.
static bool arrow_right_has_parts(ast_t* arrow, const cap_dispatch_ops_t* ops)
{
  alias_memo_t* seen = NULL;
  ast_t* owned = NULL;
  ast_t* right = ast_childidx(arrow, 1);
  bool has_parts = true;

  while(true)
  {
    if(ast_id(right) != TK_TYPEALIASREF)
    {
      has_parts = (ast_id(right) == TK_UNIONTYPE) ||
        (ast_id(right) == TK_ARROW);
      break;
    }

    const void* ignored = NULL;

    if(!dispatch_step(ops) || alias_memo_get(seen, right, &ignored))
      break;

    alias_memo_add(&seen, right, NULL);
    ast_t* unfolded = typealias_unfold_nested(right);

    if(unfolded == NULL)
      break;

    ast_free_unattached(owned);
    owned = unfolded;
    right = unfolded;
  }

  alias_memo_free(seen);
  ast_free_unattached(owned);
  return has_parts;
}

// Whether to evaluate `arrow` from its two sides. Otherwise it is evaluated as
// a whole, so that a type parameter or `this` that is on both sides has the
// same capability on each.
static bool arrow_has_two_parts(ast_t* arrow, cap_dispatch_pos_t pos,
  const cap_dispatch_ops_t* ops)
{
  if(ops->leaf_caps == NULL)
    return true;

  if((pos == CAP_DISPATCH_POS_PART) || !arrow_end_may_be_union(arrow))
    return false;

  return (pos == CAP_DISPATCH_POS_RIGHT) || arrow_right_has_parts(arrow, ops);
}

static cap_dispatch_status_t dispatch_arrow(ast_t* type,
  cap_dispatch_pos_t pos, const cap_dispatch_ops_t* ops,
  cap_dispatch_frame_t* active, cap_combos_t* out)
{
  // An arrow with a view context is only evaluated as a whole. On the right
  // side of an arrow that is evaluated from its two sides, its result is
  // unknown.
  if(ast_arrow_view_ctx(type) != NULL)
    return (pos == CAP_DISPATCH_POS_RIGHT) ? CAP_DISPATCH_UNKNOWN :
      dispatch_leaf(type, ops, out);

  if(!arrow_has_two_parts(type, pos, ops))
    return dispatch_leaf(type, ops, out);

  AST_GET_CHILDREN(type, left, right);
  cap_combos_t l_set;
  cap_combos_t r_set;
  cap_dispatch_status_t l_status = cap_dispatch_combos(left,
    CAP_DISPATCH_POS_PART, ops, active, &l_set);

  if(l_status == CAP_DISPATCH_UNDEFINED)
    return l_status;

  cap_dispatch_status_t r_status = cap_dispatch_combos(right,
    (pos == CAP_DISPATCH_POS_PART) ? pos : CAP_DISPATCH_POS_RIGHT, ops, active,
    &r_set);
  const cap_pairs_t tag = concrete_pair_bit(TK_TAG, TK_NONE);

  if((l_status == CAP_DISPATCH_OK) && !combos_empty(&l_set))
  {
    bool any_tag = false;
    bool all_tag = true;
    cap_combos_t readable;
    memset(&readable, 0, sizeof(cap_combos_t));

    for(cap_pairs_t p = combos_next(&l_set, 0); p != 0;
      p = combos_next(&l_set, p))
    {
      if((p & tag) != 0)
        any_tag = true;
      else
        all_tag = false;

      combos_add(&readable, (cap_pairs_t)(p & ~tag));
    }

    if(ops->skip_unreadable)
    {
      l_set = readable;

      if(combos_empty(&l_set))
        l_status = CAP_DISPATCH_UNREADABLE;
    } else if(any_tag) {
      l_status = all_tag ? CAP_DISPATCH_UNREADABLE : CAP_DISPATCH_UNKNOWN;
    }
  }

  cap_dispatch_status_t status = dispatch_status_max(l_status, r_status);

  if(status != CAP_DISPATCH_OK)
    return status;

  cap_pairs_t l_pairs = combos_all_pairs(&l_set);
  cap_pairs_t r_pairs = combos_all_pairs(&r_set);
  cap_pair_table_t view;
  memset(view, 0, sizeof(view));

  for(int i = 0; i < CAP_PAIR_COUNT; i++)
  {
    if((l_pairs & (1u << i)) == 0)
      continue;

    for(int j = 0; j < CAP_PAIR_COUNT; j++)
    {
      if((r_pairs & (1u << j)) == 0)
        continue;

      token_id lc, le, rc, re;
      concrete_bit_to_pair(i, &lc, &le);
      concrete_bit_to_pair(j, &rc, &re);

      if(!cap_view_upper(lc, le, &rc, &re))
        return CAP_DISPATCH_UNKNOWN;

      if(!arrow_mods_empty(type))
        arrow_mods_apply_pair(type, &rc, &re);

      view[i][j] = concrete_pair_bit(rc, re);

      if(view[i][j] == 0)
        return CAP_DISPATCH_UNKNOWN;
    }
  }

  bool may_lack = may_lack_combos(left, ops);

  if(may_lack)
    combos_add_subsets(&l_set, l_pairs);

  combos_product(&l_set, &r_set, view, true, out);

  if(may_lack)
    combos_add_joins(out);

  return CAP_DISPATCH_OK;
}

static cap_dispatch_status_t dispatch_alias(ast_t* type,
  cap_dispatch_pos_t pos, const cap_dispatch_ops_t* ops,
  cap_dispatch_frame_t* active, cap_combos_t* out)
{
  if(cap_dispatch_frame_active(active, type))
    return CAP_DISPATCH_CYCLE;

  cap_dispatch_memo_t* memo = (ops->memo_slot != NULL) ?
    ops->memo_slot(pos, ops->ctx) : NULL;
  const void* cached = NULL;

  if((memo != NULL) && alias_memo_get(memo->aliases, type, &cached))
  {
    const cap_dispatch_result_t* result = (const cap_dispatch_result_t*)cached;
    *out = result->combos;
    return result->status;
  }

  ast_t* unfolded = typealias_unfold_nested(type);

  if(unfolded == NULL)
    return CAP_DISPATCH_UNKNOWN;

  cap_dispatch_frame_t frame = { type, false, active };
  size_t epoch_before = (ops->cycle_epoch != NULL) ?
    ops->cycle_epoch(ops->ctx) : 0;
  cap_dispatch_status_t status = cap_dispatch_combos(unfolded, pos, ops,
    &frame, out);
  ast_free_unattached(unfolded);
  size_t epoch_after = (ops->cycle_epoch != NULL) ?
    ops->cycle_epoch(ops->ctx) : 0;

  if((memo != NULL) && !frame.hit_cycle && (status != CAP_DISPATCH_CYCLE) &&
    (epoch_before != CAP_CYCLE_EPOCH_NO_MEMO) &&
    (epoch_after == epoch_before))
  {
    cap_dispatch_result_t* result = POOL_ALLOC(cap_dispatch_result_t);
    result->status = status;
    result->combos = *out;
    result->next = memo->results;
    memo->results = result;
    alias_memo_add(&memo->aliases, type, result);
  }

  return status;
}

cap_dispatch_status_t cap_dispatch_combos(ast_t* type, cap_dispatch_pos_t pos,
  const cap_dispatch_ops_t* ops, cap_dispatch_frame_t* active,
  cap_combos_t* out)
{
  memset(out, 0, sizeof(cap_combos_t));

  if((type == NULL) || !dispatch_step(ops))
    return CAP_DISPATCH_UNKNOWN;

  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return CAP_DISPATCH_UNDEFINED;

    case TK_UNIONTYPE:
      return dispatch_union(type, pos, ops, active, out);

    case TK_ISECTTYPE:
      return dispatch_isect(type, ops, active, out);

    case TK_ARROW:
      return dispatch_arrow(type, pos, ops, active, out);

    case TK_TYPEALIASREF:
      return dispatch_alias(type, pos, ops, active, out);

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      uint8_t mask = CAP_DISPATCH_MASK_NONE;
      cap_dispatch_status_t status = dispatch_recv_mask(ast_child(type),
        ast_dispatch_this_kept(type), ops, active, &mask);

      if((mask & CAP_DISPATCH_MASK_REF) != 0)
        combos_add(out, concrete_pair_bit(TK_REF, TK_NONE));

      if((mask & CAP_DISPATCH_MASK_VAL) != 0)
        combos_add(out, concrete_pair_bit(TK_VAL, TK_NONE));

      if((mask & CAP_DISPATCH_MASK_BOX) != 0)
        combos_add(out, concrete_pair_bit(TK_BOX, TK_NONE));

      return status;
    }

    default:
    {
      token_id cap, eph;

      if(!extract_concrete_single_cap(type, &cap, &eph))
        return dispatch_leaf(type, ops, out);

      cap_pairs_t pair = concrete_pair_bit(cap, eph);
      combos_add(out, pair);
      return (pair != 0) ? CAP_DISPATCH_OK : CAP_DISPATCH_UNKNOWN;
    }
  }
}

cap_dispatch_status_t cap_dispatch_mask_eval(ast_t* recv, bool kept,
  const cap_dispatch_ops_t* ops, uint8_t* out_mask)
{
  return dispatch_recv_mask(recv, kept, ops, NULL, out_mask);
}

static cap_dispatch_memo_t* concrete_memo_slot(cap_dispatch_pos_t pos,
  void* ctx)
{
  return &((cap_dispatch_memo_t*)ctx)[pos];
}

// Evaluates `type` without type arguments or the capability of `this`. A type
// parameter or `this` in it is CAP_DISPATCH_UNKNOWN.
static cap_dispatch_status_t dispatch_concrete(ast_t* type, cap_combos_t* out)
{
  cap_dispatch_memo_t memo[CAP_DISPATCH_POS_COUNT];
  memset(memo, 0, sizeof(memo));
  cap_dispatch_ops_t ops;
  memset(&ops, 0, sizeof(ops));
  ops.memo_slot = concrete_memo_slot;
  ops.ctx = memo;
  cap_dispatch_status_t status = cap_dispatch_combos(type,
    CAP_DISPATCH_POS_TOP, &ops, NULL, out);

  for(int i = 0; i < CAP_DISPATCH_POS_COUNT; i++)
    cap_dispatch_memo_free(&memo[i]);

  return status;
}

dispatch_this_t cap_dispatch_this(ast_t* type, bool kept)
{
  cap_combos_t combos;

  switch(dispatch_concrete(type, &combos))
  {
    case CAP_DISPATCH_OK:
      switch(cap_dispatch_mask_single(combos_this_mask(&combos, kept)))
      {
        case TK_REF: return DISPATCH_THIS_REF;
        case TK_VAL: return DISPATCH_THIS_VAL;
        case TK_BOX: return DISPATCH_THIS_BOX;
        default: return DISPATCH_THIS_OPEN;
      }

    case CAP_DISPATCH_UNKNOWN:
    case CAP_DISPATCH_UNREADABLE:
      return DISPATCH_THIS_OPEN;

    case CAP_DISPATCH_CYCLE:
    case CAP_DISPATCH_EMPTY:
    case CAP_DISPATCH_UNDEFINED:
      return DISPATCH_THIS_UNDEFINED;
  }

  return DISPATCH_THIS_OPEN;
}

bool cap_dispatch_is_all_tag(ast_t* type)
{
  cap_combos_t combos;
  return (dispatch_concrete(type, &combos) == CAP_DISPATCH_OK) &&
    (combos_all_pairs(&combos) == concrete_pair_bit(TK_TAG, TK_NONE));
}

static token_id cap_dispatch_eph(ast_t* type, token_id* eph, bool* is_tuple);

// Combines the capability of `this` for each member of `type`, a union or a
// member of one, into `cap`. TK_NONE there means no member so far has a known
// one. Sets `open` if a member has an unknown one. A union in an alias shares
// both with the union around it, because a ref in one and a val in the other
// make a box.
static void union_this_cap(ast_t* type, token_id* cap, bool* open)
{
  if(*cap == TK_BOX)
    return;

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(type);
      (child != NULL) && (*cap != TK_BOX);
      child = ast_sibling(child))
      union_this_cap(child, cap, open);

    return;
  }

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded != NULL)
    {
      union_this_cap(unfolded, cap, open);
      ast_free_unattached(unfolded);
    }
    else
    {
      *open = true;
    }

    return;
  }

  token_id member_eph = TK_NONE;
  token_id member_cap = cap_dispatch_eph(type, &member_eph, NULL);
  token_id this_cap = cap_box_this(member_cap, member_eph, false);

  if(this_cap == TK_NONE)
    *open = true;
  else if((*cap == TK_NONE) || (*cap == this_cap))
    *cap = this_cap;
  else
    *cap = TK_BOX;
}

static token_id cap_dispatch_eph(ast_t* type, token_id* eph, bool* is_tuple)
{
  *eph = TK_NONE;

  if(is_tuple != NULL)
    *is_tuple = false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      token_id cap = TK_NONE;
      bool open = false;
      union_this_cap(type, &cap, &open);

      // Once cap is box, open members don't change the result.
      return (open && (cap != TK_BOX)) ? TK_NONE : cap;
    }

    case TK_ISECTTYPE:
    {
      // Use the most specific capability. Because all capabilities will be
      // locally compatible, there is a subtype relationship. A tuple member
      // has no methods, so the method is dispatched on the other members. If a
      // member is an arrow, they all are.
      token_id cap = TK_NONE;
      token_id best_eph = TK_NONE;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(ast_id(child) == TK_TUPLETYPE)
          continue;

        token_id child_eph = TK_NONE;
        bool child_tuple = false;
        token_id child_cap = cap_dispatch_eph(child, &child_eph, &child_tuple);

        if(child_tuple || (child_cap == TK_NONE))
          continue;

        if((cap == TK_NONE) ||
          is_cap_sub_cap(child_cap, child_eph, cap, best_eph))
        {
          cap = child_cap;
          best_eph = child_eph;
        }
      }

      *eph = best_eph;
      return cap;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id tcap = type_cap(type);
      token_id teph = type_eph(type);
      cap_aliasing(&tcap, &teph);
      *eph = teph;
      return tcap;
    }

    case TK_ARROW:
      return TK_NONE;

    case TK_ISO:
    case TK_TRN:
    {
      token_id c = ast_id(type);
      token_id e = ast_bare_cap_eph(type);
      cap_aliasing(&c, &e);
      *eph = e;
      return c;
    }

    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return ast_id(type);

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      dispatch_this_t d = cap_dispatch_this(ast_child(type),
        ast_dispatch_this_kept(type));

      switch(d)
      {
        case DISPATCH_THIS_REF: return TK_REF;
        case DISPATCH_THIS_VAL: return TK_VAL;
        case DISPATCH_THIS_BOX: return TK_BOX;
        default: return TK_NONE;
      }
    }

    case TK_TUPLETYPE:
      // A tuple has no methods.
      if(is_tuple != NULL)
        *is_tuple = true;

      return TK_NONE;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return TK_NONE;

      token_id result = cap_dispatch_eph(unfolded, eph, is_tuple);
      ast_free_unattached(unfolded);
      return result;
    }

    default: {}
  }

  pony_assert(0);
  return TK_NONE;
}

token_id cap_dispatch(ast_t* type)
{
  token_id eph = TK_NONE;
  return cap_dispatch_eph(type, &eph, NULL);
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

// What `*right`, #send* or #any*, looks like through `left`: each of its
// members seen through each member of `left`.
static bool cap_view_star(token_id left_cap, token_id left_eph,
  token_id* right_cap, token_id* right_eph, bool upper)
{
  cap_member_t lefts[CAP_MEMBERS_MAX];
  cap_member_t rights[CAP_MEMBERS_MAX];
  int left_count = cap_members(left_cap, left_eph, lefts);
  int right_count = cap_members(*right_cap, *right_eph, rights);
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  for(int i = 0; i < left_count; i++)
  {
    for(int j = 0; j < right_count; j++)
    {
      token_id cap = rights[j].cap;
      token_id eph = rights[j].eph;
      bool ok = upper ?
        cap_view_upper(lefts[i].cap, lefts[i].eph, &cap, &eph) :
        cap_view_lower(lefts[i].cap, lefts[i].eph, &cap, &eph);

      if(!ok || !cap_pair_add(cap, eph, caps, ephs, &count))
        return false;
    }
  }

  return cap_combine(caps, ephs, count, upper, right_cap, right_eph);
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
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      return false;

    default: {}
  }

  if(is_cap_star(*right_cap))
    return cap_view_star(left_cap, left_eph, right_cap, right_eph, true);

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
        case TK_CAP_SEND:
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          break;

        case TK_TRN:
        case TK_REF:
          *right_cap = TK_ISO;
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

token_id cap_view_twice(token_id outer, token_id inner)
{
  // A view through ref changes nothing that another view doesn't.
  if((outer == TK_REF) || (outer == inner))
    return inner;

  if(inner == TK_REF)
    return outer;

  // A view through val gives a val or a tag, and box doesn't change those. The
  // other way around, an iso is a tag through both, and a val through val.
  return (outer == TK_BOX) ? TK_VAL : TK_NONE;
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
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      return false;

    default: {}
  }

  if(is_cap_star(*right_cap))
    return cap_view_star(left_cap, left_eph, right_cap, right_eph, false);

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
        case TK_CAP_SEND:
          if(left_eph == TK_EPHEMERAL)
            *right_eph = TK_EPHEMERAL;
          break;

        case TK_TRN:
        case TK_REF:
          *right_cap = TK_ISO;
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
  // An iso^ or a trn^ can go wherever an iso or a trn can.
  if(is_cap_star(cap))
    cap = cap_star_plain(cap);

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
    case TK_CAP_SEND_STAR:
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
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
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

ast_t* type_unisolated(ast_t* type, token_id cap, token_id eph, ast_t* pos)
{
  // CAPENTRY_UNISOLATED doesn't replace the `^` before it. That's safe only
  // because an iso or trn without a `^` becomes a ref.
  pony_assert((ast_id(type) != TK_TYPEPARAMREF) || !cap_tracks_eph(cap) ||
    (eph == TK_EPHEMERAL));

  ast_t* r_type = ast_dup(type);
  type_convert(r_type, CAPENTRY_UNISOLATED, cap, TK_NONE, TK_NONE,
    type_eph(type), pos);
  type_set_eph(r_type, eph);
  return r_type;
}

static ast_t* modified_cap_single(ast_t* type, cap_mutation* mutation,
  ast_t* pos)
{
  token_id cap_token = type_cap(type);
  token_id eph_token = type_eph(type);

  if (mutation(&cap_token, &eph_token))
    return type_unisolated(type, cap_token, eph_token, pos);

  return type;
}

// modified_cap for an arrow, or for a type parameter with a capability set.
static ast_t* modified_cap_each(ast_t* type, cap_mutation* mutation,
  ast_t* pos, pass_opt_t* opt)
{
  bool changed = false;
  ast_t* r_type = viewpoint_arrow_join_target(type, true, mutation,
    CAPENTRY_UNISOLATED, pos, &changed, opt);

  if(r_type == NULL)
    return type;

  if(!changed)
  {
    ast_free_unattached(r_type);
    return type;
  }

  return r_type;
}

/**
 * Returns a type whose outermost capabilities `mutation` changed, recording
 * each change as unisolated. An arrow becomes its target. That target, or a
 * type parameter with a capability set, gets the least upper bound of every
 * capability it can have after the change, including those that `mutation` left
 * alone. The arrow or the type parameter stays as it is when no capability
 * changes, or when its capabilities can't be listed.
 */
static ast_t* modified_cap(ast_t* type, cap_mutation* mutation,
  ast_t* pos, pass_opt_t* opt)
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
        ast_append(r_type, modified_cap(child, mutation, pos, opt));
        child = ast_sibling(child);
      }

      return r_type;
    }

    case TK_NOMINAL:
      return modified_cap_single(type, mutation, pos);

    case TK_TYPEPARAMREF:
      if(!is_cap_set(type_cap(type)))
        return modified_cap_single(type, mutation, pos);

      return modified_cap_each(type, mutation, pos, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = modified_cap(unfolded, mutation, pos, opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
      // The sides can't be changed on their own: box->iso and iso->box are
      // both tag, but box->ref and ref->box are both box.
      return modified_cap_each(type, mutation, pos, opt);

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
  // Ephemeral caps have no isolation guarantees to maintain, and aliased caps
  // (iso! = tag, trn! = box) are no longer isolated.
  if((*eph == TK_EPHEMERAL) || (*eph == TK_ALIASED))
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

ast_t* unisolated(ast_t* type, ast_t* pos, pass_opt_t* opt)
{
  return modified_cap(type, unisolated_mod, pos, opt);
}

capset_status_t capset_status_decided()
{
  capset_status_t status = {false, CAPSET_NONE, CAPSET_NONE};
  return status;
}

capset_status_t capset_status_undecided()
{
  capset_status_t status = {true, CAPSET_ANY_STAR, CAPSET_ANY_STAR};
  return status;
}

bool capset_status_is_decided(capset_status_t status)
{
  return !status.sat_undecided && (status.maybe_only == CAPSET_NONE) &&
    (status.open == CAPSET_NONE);
}

capset_t capset_reaching(token_id cap)
{
  switch(cap)
  {
    case TK_ISO: return CAPSET_ISO | CAPSET_ISO_EPH;
    case TK_TRN: return CAPSET_TRN | CAPSET_TRN_EPH;
    case TK_REF: return CAPSET_REF;
    case TK_VAL: return CAPSET_VAL;
    case TK_BOX: return CAPSET_BOX | CAPSET_TRN | CAPSET_TRN_EPH;
    case TK_TAG: return CAPSET_TAG | CAPSET_ISO | CAPSET_ISO_EPH;
    default: {}
  }

  pony_assert(0);
  return CAPSET_NONE;
}
