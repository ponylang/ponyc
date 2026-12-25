#include "typeforms.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "subtype.h"
#include "type_assume.h"
#include "typealias.h"
#include "ponyassert.h"
#include <string.h>

// The deepest nesting of aliases that find_varying unfolds.
#define FORMS_MAX_DEPTH 32

// An alias reference that is being unfolded.
typedef struct forms_link_t
{
  ast_t* ref;
  const struct forms_link_t* parent;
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
  const forms_link_t* links, size_t depth);

static void find_in_children(type_forms_t* f, ast_t* parent, bool inside,
  const forms_link_t* links, size_t depth)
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
  const forms_link_t* links, size_t depth)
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

      for(const forms_link_t* l = links; l != NULL; l = l->parent)
      {
        if(type_assume_same(l->ref, type, true))
        {
          f->incomplete = true;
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
      forms_link_t link = {ast_dup(type), links};
      ast_replace(&type, unfolded);
      find_varying(f, type, inside, &link, depth + 1);

      if(!f->incomplete && (f->count == count))
        alias_memo_add(&f->fixed[inside], link.ref, NULL);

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

// Whether the first type of the pair is a subtype of the second in some form.
// Sets *stopped to true if the result is false but a check stopped or the forms
// can't all be listed, and otherwise to false.
static bool any_form_holds(type_forms_t* forms, bool* stopped, pass_opt_t* opt)
{
  if(forms->incomplete)
  {
    // The types as they are written can still decide.
    bool ignored;
    *stopped = !is_subtype_ignore_cap_noting_guard(ast_child(forms->pair),
      ast_childidx(forms->pair, 1), &ignored, opt);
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

    if(is_subtype_ignore_cap_noting_guard(a, b, &this_stopped, opt))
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
    bool arg_ok = any_form_holds(&forms, &arg_stopped, opt);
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

bool is_subtype_ignore_cap_any_form(ast_t* sub, ast_t* super, bool* stopped,
  pass_opt_t* opt)
{
  if((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL) &&
    (ast_data(sub) == ast_data(super)) &&
    (ast_id((ast_t*)ast_data(sub)) != TK_INTERFACE))
    return any_form_same_def(sub, super, stopped, opt);

  type_forms_t forms;
  type_forms_init(&forms, sub, super);
  bool ok = any_form_holds(&forms, stopped, opt);
  type_forms_done(&forms);
  return ok;
}
