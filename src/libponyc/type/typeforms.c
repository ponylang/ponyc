#include "typeforms.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "subtype.h"
#include "type_assume.h"
#include "typealias.h"
#include "../ast/printbuf.h"
#include "../ast/stringtab.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdlib.h>
#include <string.h>

// The deepest nesting of aliases that find_varying unfolds, and of aliases,
// unions, intersections and tuples that any_form_by_parts follows.
#define FORMS_MAX_DEPTH 32

// An alias reference that is being unfolded.
typedef struct forms_link_t
{
  ast_t* ref;

  // Whether the reference is in a type argument.
  bool inside;

  // Whether the alias holds the same reference again.
  bool recursive;

  struct forms_link_t* parent;
} forms_link_t;

// Whether this type, as a type argument, can have a `^` or not.
static bool varies(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return cap_descriptor_ignores_eph(type_cap(type), type_eph(type));

    case TK_TYPEPARAMREF:
      return type_eph(type) == TK_EPHEMERAL;

    default: {}
  }

  return false;
}

// Whether `type` holds a type that varies, at any depth. This reads the bodies
// of aliases as they are written, each alias once for each distinct reference
// to it.
static bool holds_varying(ast_t* type, alias_memo_t** seen)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      if(varies(type) || (cap_series_ends_in_view(type) &&
        cap_series_needs_eph_op(type, CAP_EPH_STRIP)))
        return true;
      break;

    default: {}
  }

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    token_id cap = type_cap(type);

    if((cap == TK_ISO) || (cap == TK_TRN))
      return true;

    if(*seen == NULL)
      *seen = alias_memo_create();

    const void* known;

    if(!alias_memo_get(*seen, type, &known))
    {
      alias_memo_put(*seen, type, NULL);
      ast_t* body = typealias_body((ast_t*)ast_data(type));

      if((body != NULL) && holds_varying(body, seen))
        return true;
    }
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(holds_varying(child, seen))
      return true;
  }

  return false;
}

// Whether `type` may have more than one form as a type argument, or as the body
// of an alias that can be one.
static bool type_arg_has_forms(ast_t* type)
{
  alias_memo_t* seen = NULL;
  bool r = holds_varying(type, &seen);

  if(seen != NULL)
    alias_memo_free(seen);

  return r;
}

bool has_type_forms(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return type_arg_has_forms(ast_childidx(type, 2));

    case TK_ARROW:
      return has_type_forms(ast_childidx(type, 1));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_type_forms(child))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
      return type_arg_has_forms(type);

    default: {}
  }

  return false;
}

// Finds the types that vary in `type`, which has a parent, and replaces the
// aliases that hold one with their bodies. `inside` is whether `type` is in a
// type argument.
static void find_varying(type_forms_t* f, ast_t* type, bool inside,
  forms_link_t* links, size_t depth);

static void find_in_children(type_forms_t* f, ast_t* parent, bool inside,
  forms_link_t* links, size_t depth)
{
  ast_t* child = ast_child(parent);

  while((child != NULL) && !f->incomplete)
  {
    ast_t* next = ast_sibling(child);
    find_varying(f, child, inside, links, depth);
    child = next;
  }
}

static void find_varying(type_forms_t* f, ast_t* type, bool inside,
  forms_link_t* links, size_t depth)
{
  const void* ignored;

  if(f->incomplete)
    return;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      // This check can be true for an alias in which nothing varies, such as
      // one whose body has only an `A!`. Without the memo, a chain of such
      // aliases takes time that is exponential in its length.
      if(!type_arg_has_forms(type) || ((f->fixed[inside] != NULL) &&
        alias_memo_get(f->fixed[inside], type, &ignored)))
        return;

      if(depth >= FORMS_MAX_DEPTH)
      {
        f->incomplete = true;
        return;
      }

      // A recursive alias holds the types that vary in it any number of times.
      // If the first round finds none, there are none.
      for(forms_link_t* l = links; l != NULL; l = l->parent)
      {
        if((l->inside == inside) && type_assume_same(l->ref, type, true))
        {
          l->recursive = true;
          return;
        }
      }

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
      {
        f->incomplete = true;
        return;
      }

      size_t count = f->count;
      forms_link_t link = {ast_dup(type), inside, false, links};
      ast_replace(&type, unfolded);
      find_varying(f, type, inside, &link, depth + 1);

      if(f->count == count)
      {
        if(!f->incomplete)
          alias_memo_add(&f->fixed[inside], link.ref, NULL);
      } else if(link.recursive) {
        f->incomplete = true;
      }

      ast_free_unattached(link.ref);
      return;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(inside && cap_series_ends_in_view(type) &&
        cap_series_needs_eph_op(type, CAP_EPH_STRIP))
      {
        f->incomplete = true;
        return;
      }

      if(inside && varies(type))
      {
        if(f->count == TYPE_FORMS_MAX)
        {
          f->incomplete = true;
          return;
        }

        f->varies[f->count++] = type;
      }

      if(ast_id(type) == TK_NOMINAL)
        find_in_children(f, ast_childidx(type, 2), true, links, depth);
      return;

    case TK_ARROW:
      // Only the right side: a `^` on the left side changes the type, as
      // `iso^->box` is `val` and `iso->box` is `tag`.
      find_varying(f, ast_childidx(type, 1), inside, links, depth);
      return;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      find_in_children(f, type, inside, links, depth);
      return;

    default: {}
  }
}

// The most types in one key. Aliases can stand for a type that is exponentially
// larger than their definitions.
#define KEY_MAX_TYPES 1024

typedef struct key_state_t
{
  type_key_t ignores;

  // Whether the type is in the type arguments of a recursive alias. The key has
  // such an alias as a reference, and its body can depend on each `^` and `!`.
  bool exact;

  size_t types;
} key_state_t;

static bool key_append(printbuf_t* buf, ast_t* type, bool top,
  key_state_t* state);

// Appends the keys of the children of `list`.
static bool key_append_list(printbuf_t* buf, ast_t* list, key_state_t* state)
{
  printbuf(buf, "[");

  for(ast_t* child = ast_child(list); child != NULL;
    child = ast_sibling(child))
  {
    if(!key_append(buf, child, false, state))
      return false;

    printbuf(buf, ",");
  }

  printbuf(buf, "]");
  return true;
}

typedef struct key_member_t
{
  printbuf_t* key;
  struct key_member_t* next;
} key_member_t;

// Adds the keys of the members of `type`, a union or an intersection as `id`
// says or a member of one, to a sorted list without repeats.
static bool key_add_members(key_member_t** list, ast_t* type, token_id id,
  key_state_t* state)
{
  if(ast_id(type) == id)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if(!key_add_members(list, child, id, state))
        return false;
    }

    return true;
  }

  if((ast_id(type) == TK_TYPEALIASREF) &&
    !typealias_is_recursive((ast_t*)ast_data(type)))
  {
    ast_t* unfolded = typealias_unfold(type);
    bool ok = (unfolded != NULL) && (state->types++ < KEY_MAX_TYPES) &&
      key_add_members(list, unfolded, id, state);
    ast_free_unattached(unfolded);
    return ok;
  }

  printbuf_t* key = printbuf_new();

  if(!key_append(key, type, false, state))
  {
    printbuf_free(key);
    return false;
  }

  int order = 1;

  while((*list != NULL) &&
    ((order = strcmp((*list)->key->m, key->m)) < 0))
    list = &(*list)->next;

  if((*list != NULL) && (order == 0))
  {
    printbuf_free(key);
    return true;
  }

  key_member_t* member = POOL_ALLOC(key_member_t);
  member->key = key;
  member->next = *list;
  *list = member;
  return true;
}

// Appends the key of `type`, without its own capability if `top`. Returns false
// if the type can't have a key.
static bool key_append(printbuf_t* buf, ast_t* type, bool top,
  key_state_t* state)
{
  if(state->types++ >= KEY_MAX_TYPES)
    return false;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      printbuf(buf, "%p", ast_data(type));

      if(!key_append_list(buf, ast_childidx(type, 2), state))
        return false;

      if(top)
        return true;

      token_id cap = type_cap(type);
      token_id eph = type_eph(type);
      printbuf(buf, "%s", ast_get_print(ast_childidx(type, 3)));

      if((cap == TK_ISO) || (cap == TK_TRN))
      {
        if((eph == TK_EPHEMERAL) && state->exact)
          printbuf(buf, "^");
        else if((eph == TK_ALIASED) &&
          (state->exact || (state->ignores == KEY_IGNORES_EPH)))
          printbuf(buf, "!");
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      if(!typealias_is_recursive((ast_t*)ast_data(type)))
      {
        ast_t* unfolded = typealias_unfold(type);
        bool ok = (unfolded != NULL) && key_append(buf, unfolded, top, state);
        ast_free_unattached(unfolded);
        return ok;
      }

      bool exact = state->exact;
      state->exact = true;
      printbuf(buf, "*%p", ast_data(type));
      bool ok = key_append_list(buf, ast_childidx(type, 1), state);
      state->exact = exact;
      printbuf(buf, "%s%s", token_id_desc(type_cap(type)),
        token_id_desc(type_eph(type)));
      return ok;
    }

    case TK_TUPLETYPE:
      printbuf(buf, "()");
      return key_append_list(buf, type, state);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      key_member_t* list = NULL;
      bool ok = key_add_members(&list, type, ast_id(type), state);

      // A union or an intersection of one member is that member.
      const char* separator = "";

      if((list != NULL) && (list->next != NULL))
        separator = (ast_id(type) == TK_UNIONTYPE) ? "|" : "&";

      printbuf(buf, "%s", (separator[0] != '\0') ? "(" : "");

      while(list != NULL)
      {
        key_member_t* member = list;
        list = member->next;
        printbuf(buf, "%s%s", member->key->m, separator);
        printbuf_free(member->key);
        POOL_FREE(key_member_t, member);
      }

      printbuf(buf, "%s", (separator[0] != '\0') ? ")" : "");
      return ok;
    }

    default: {}
  }

  return false;
}

const char* type_form_key(ast_t* type, type_key_t ignores, strtable_t* strtab)
{
  key_state_t state = {ignores, false, 0};
  printbuf_t* buf = printbuf_new();
  const char* key = NULL;

  if(key_append(buf, type, true, &state))
    key = stringtab(strtab, buf->m);

  printbuf_free(buf);
  return key;
}

// Whether `a` and `b` have one form in common for certain.
static bool same_form_key(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  const char* key = type_form_key(a, KEY_IGNORES_EPH, opt->strtab);
  return (key != NULL) &&
    (key == type_form_key(b, KEY_IGNORES_EPH, opt->strtab));
}

static void forms_begin(type_forms_t* forms, ast_t* a, ast_t* b)
{
  memset(forms, 0, sizeof(type_forms_t));
  forms->pair = ast_from(a, TK_TUPLETYPE);
  ast_append(forms->pair, ast_dup(a));
  ast_append(forms->pair, ast_dup(b));
}

void type_forms_init(type_forms_t* forms, ast_t* a, ast_t* b)
{
  forms_begin(forms, a, b);
  find_varying(forms, ast_child(forms->pair), false, NULL, 0);
  find_varying(forms, ast_childidx(forms->pair, 1), false, NULL, 0);
}

void type_forms_done(type_forms_t* forms)
{
  ast_free_unattached(forms->pair);
  forms->pair = NULL;

  for(size_t i = 0; i < 2; i++)
  {
    if(forms->fixed[i] != NULL)
      alias_memo_free(forms->fixed[i]);

    forms->fixed[i] = NULL;
  }
}

size_t type_forms_count(type_forms_t* forms)
{
  pony_assert(!forms->incomplete);
  return (size_t)1 << forms->count;
}

void type_forms_get(type_forms_t* forms, size_t index, ast_t** a, ast_t** b)
{
  pony_assert(!forms->incomplete);

  for(size_t i = 0; i < forms->count; i++)
  {
    ast_t* type = forms->varies[i];
    bool eph = ((index >> i) & 1) != 0;

    // For a type parameter with #send* or #any*, the `^` is a recorded change.
    if(cap_series_eph_only(type))
      type_change_eph(type, eph ? CAP_EPH_CONSUME : CAP_EPH_STRIP, type);
    else
      type_set_eph(type, eph ? TK_EPHEMERAL : TK_NONE);
  }

  *a = ast_child(forms->pair);
  *b = ast_childidx(forms->pair, 1);
}

typedef bool (*form_check_fn)(ast_t* a, ast_t* b, bool* stopped,
  pass_opt_t* opt);

// Whether `check` holds for the two types of the pair in some form. Sets
// *stopped to true if the result is false but a check stopped or the forms
// can't all be listed, and otherwise to false.
static bool any_form_holds(type_forms_t* forms, form_check_fn check,
  bool* stopped, pass_opt_t* opt)
{
  if(forms->incomplete)
  {
    // The types as they are written can still decide.
    bool ignored;
    *stopped = !check(ast_child(forms->pair), ast_childidx(forms->pair, 1),
      &ignored, opt);
    return !*stopped;
  }

  *stopped = false;
  size_t count = type_forms_count(forms);

  for(size_t i = 0; i < count; i++)
  {
    ast_t* a;
    ast_t* b;
    bool this_stopped = false;
    type_forms_get(forms, i, &a, &b);

    if(check(a, b, &this_stopped, opt))
    {
      *stopped = false;
      return true;
    }

    *stopped = *stopped || this_stopped;
  }

  return false;
}

// is_subtype_ignore_cap_any_form for two types with one definition that isn't
// an interface. Such types are subtypes only if their type arguments are equal,
// so each type argument can be checked by itself, in a copy of `sub` that has
// only that type argument of `super`. So TYPE_FORMS_MAX limits each type
// argument, not the whole pair. One type argument that certainly differs
// decides, whatever the checks of the others give, so their order doesn't
// matter. Two types with one interface can also be subtypes because their
// methods fit.
static bool any_form_same_def(ast_t* sub, ast_t* super, bool* stopped,
  pass_opt_t* opt)
{
  bool ok = true;
  *stopped = false;

  // This needs no list of the forms, so TYPE_FORMS_MAX doesn't limit it.
  if(same_form_key(sub, super, opt))
    return true;

  size_t count = ast_childcount(ast_childidx(sub, 2));
  pony_assert(count == ast_childcount(ast_childidx(super, 2)));

  for(size_t i = 0; i < count; i++)
  {
    type_forms_t forms;
    forms_begin(&forms, sub, sub);

    ast_t* sub_args = ast_childidx(ast_child(forms.pair), 2);
    ast_t* super_args = ast_childidx(ast_childidx(forms.pair, 1), 2);
    ast_t* super_arg = ast_childidx(super_args, i);
    ast_replace(&super_arg, ast_dup(ast_childidx(ast_childidx(super, 2), i)));

    find_varying(&forms, ast_childidx(sub_args, i), true, NULL, 0);
    find_varying(&forms, super_arg, true, NULL, 0);

    bool arg_stopped;
    bool arg_ok = any_form_holds(&forms, is_subtype_ignore_cap_noting_guard,
      &arg_stopped, opt);
    type_forms_done(&forms);

    if(!arg_ok)
    {
      ok = false;
      *stopped = arg_stopped;

      if(!arg_stopped)
        break;
    }
  }

  return ok;
}

static bool any_form(ast_t* sub, ast_t* super, size_t depth, bool* stopped,
  pass_opt_t* opt);

// any_form for each member of `parts` with `other`, which is the supertype if
// `is_sub`, and otherwise the subtype. The result is whether all members hold,
// or with `any`, whether one does. Two members can hold in different forms of
// `other`. That's enough, because each value has the type of one member.
static bool any_form_members(ast_t* parts, ast_t* other, bool is_sub, bool any,
  size_t depth, bool* stopped, pass_opt_t* opt)
{
  bool any_stopped = false;

  for(ast_t* part = ast_child(parts); part != NULL; part = ast_sibling(part))
  {
    bool this_stopped;
    bool ok = is_sub ? any_form(part, other, depth, &this_stopped, opt) :
      any_form(other, part, depth, &this_stopped, opt);

    if(ok ? any : (!any && !this_stopped))
    {
      *stopped = false;
      return ok;
    }

    any_stopped = any_stopped || this_stopped;
  }

  *stopped = any_stopped;
  return !any && !any_stopped;
}

// any_form for two nominal types whose forms can't all be listed together, and
// that any_form_same_def doesn't take. Only a type that `sub` lists after `is`
// can make it a subtype of a trait, so that type's arguments decide. A type can
// also be a subtype of an interface by its methods, so an interface as `super`
// stays undecided.
static bool any_form_provided(ast_t* sub, ast_t* super, bool* stopped,
  pass_opt_t* opt)
{
  token_id sub_kind = ast_id((ast_t*)ast_data(sub));
  token_id super_kind = ast_id((ast_t*)ast_data(super));

  // The methods can make any type but a struct a subtype of an interface.
  *stopped = (super_kind == TK_INTERFACE) && (sub_kind != TK_STRUCT);

  if((super_kind != TK_TRAIT) || (sub_kind == TK_STRUCT) ||
    (sub_kind == TK_INTERFACE))
    return false;

  ast_t* provided = ast_from(sub, TK_ISECTTYPE);
  subtype_append_provided(sub, provided, opt);
  bool ok = false;

  for(ast_t* p = ast_child(provided); (p != NULL) && !ok; p = ast_sibling(p))
  {
    if(ast_data(p) != ast_data(super))
      continue;

    // Then `sub` as it is written fits a form of `super`.
    if(same_form_key(p, super, opt))
    {
      ast_free_unattached(provided);
      *stopped = false;
      return true;
    }

    bool this_stopped;
    ok = any_form_same_def(p, super, &this_stopped, opt);
    *stopped = *stopped || this_stopped;
  }

  ast_free_unattached(provided);

  if(ok)
  {
    // Each type argument of the provided type can need another form of `sub`.
    *stopped = has_type_forms(sub);
    ok = !*stopped;
  }

  return ok;
}

// any_form for two types whose forms can't all be listed together. It follows
// the rules of subtype.c for unions, intersections and tuples, so
// TYPE_FORMS_MAX limits each pair of their members and not the whole pair.
// On entry, *stopped says whether the check of the types as they are written
// stopped. It is set as is_subtype_ignore_cap_any_form does.
static bool any_form_by_parts(ast_t* sub, ast_t* super, size_t depth,
  bool* stopped, pass_opt_t* opt)
{
  bool written_stopped = *stopped;
  *stopped = true;

  if(depth >= FORMS_MAX_DEPTH)
    return false;

  depth++;
  token_id sub_id = ast_id(sub);
  token_id super_id = ast_id(super);

  if((sub_id == TK_TYPEALIASREF) || (super_id == TK_TYPEALIASREF))
  {
    bool unfold_sub = sub_id == TK_TYPEALIASREF;
    ast_t* unfolded = typealias_unfold(unfold_sub ? sub : super);

    if(unfolded == NULL)
      return false;

    bool ok = any_form(unfold_sub ? unfolded : sub,
      unfold_sub ? super : unfolded, depth, stopped, opt);
    ast_free_unattached(unfolded);
    return ok;
  }

  if(sub_id == TK_UNIONTYPE)
    return any_form_members(sub, super, true, false, depth, stopped, opt);

  if(super_id == TK_ISECTTYPE)
    return any_form_members(super, sub, false, false, depth, stopped, opt);

  if(sub_id == TK_ISECTTYPE)
  {
    bool super_stopped = false;

    if((super_id == TK_UNIONTYPE) &&
      any_form_members(super, sub, false, true, depth, &super_stopped, opt))
    {
      *stopped = false;
      return true;
    }

    bool ok = any_form_members(sub, super, true, true, depth, stopped, opt);

    // The members can provide an interface together.
    if(!ok && (super_stopped || ((super_id == TK_NOMINAL) &&
      (ast_id((ast_t*)ast_data(super)) == TK_INTERFACE))))
      *stopped = true;

    return ok;
  }

  if((sub_id != TK_NOMINAL) && (sub_id != TK_TUPLETYPE))
    return false;

  if(super_id == TK_UNIONTYPE)
    return any_form_members(super, sub, false, true, depth, stopped, opt);

  if((super_id != TK_NOMINAL) && (super_id != TK_TUPLETYPE))
    return false;

  if((sub_id == TK_NOMINAL) && (super_id == TK_NOMINAL))
    return any_form_provided(sub, super, stopped, opt);

  // A tuple is a subtype of a nominal type only if that is an empty interface,
  // and a nominal type is never a subtype of a tuple, whatever the forms.
  if(sub_id != super_id)
  {
    *stopped = written_stopped;
    return false;
  }

  *stopped = false;

  if(ast_childcount(sub) != ast_childcount(super))
    return false;

  bool any_stopped = false;
  ast_t* b = ast_child(super);

  for(ast_t* a = ast_child(sub); a != NULL; a = ast_sibling(a))
  {
    if(!any_form(a, b, depth, stopped, opt))
    {
      if(!*stopped)
        return false;

      any_stopped = true;
    }

    b = ast_sibling(b);
  }

  *stopped = any_stopped;
  return !any_stopped;
}

static bool any_form(ast_t* sub, ast_t* super, size_t depth, bool* stopped,
  pass_opt_t* opt)
{
  if((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL) &&
    (ast_data(sub) == ast_data(super)) &&
    (ast_id((ast_t*)ast_data(sub)) != TK_INTERFACE))
    return any_form_same_def(sub, super, stopped, opt);

  type_forms_t forms;
  type_forms_init(&forms, sub, super);
  bool listed = !forms.incomplete;
  bool ok = listed && any_form_holds(&forms,
    is_subtype_ignore_cap_noting_guard, stopped, opt);
  type_forms_done(&forms);

  if(listed)
    return ok;

  // The types as they are written can still decide.
  if(is_subtype_ignore_cap_noting_guard(sub, super, stopped, opt))
  {
    *stopped = false;
    return true;
  }

  return any_form_by_parts(sub, super, depth, stopped, opt);
}

bool is_subtype_ignore_cap_any_form(ast_t* sub, ast_t* super, bool* stopped,
  pass_opt_t* opt)
{
  return any_form(sub, super, 0, stopped, opt);
}

bool is_same_typearg_any_form(ast_t* a, ast_t* b, bool* stopped,
  pass_opt_t* opt)
{
  type_forms_t forms;
  forms_begin(&forms, a, b);
  find_varying(&forms, ast_child(forms.pair), true, NULL, 0);
  find_varying(&forms, ast_childidx(forms.pair, 1), true, NULL, 0);
  bool ok = any_form_holds(&forms, is_eqtype_exact_noting_guard, stopped, opt);
  type_forms_done(&forms);
  return ok;
}
