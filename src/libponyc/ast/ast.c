#include "ast.h"
#include "frame.h"
#include "id.h"
#include "symtab.h"
#include "token.h"
#include "stringtab.h"
#include "printbuf.h"
#include "../expr/control.h"
#include "../expr/literal.h"
#include "../type/cap.h"
#include "../type/subtype.h"
#include "../type/typeparam.h"
#include "../pass/pass.h"
#include "../pkg/program.h"
#include "../pkg/package.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <string.h>


/* Every AST node has a parent field, which points to the parent node when
 * there is one. However, sometimes we want a node to have no actual parent,
 * but still know the scope that the node is in. To allow this we use the
 * orphan flag. The field and flag meanings are as follows:
 *
 * Parent field  Orphan flag  Meaning
 * NULL          X            Node has no parent or scope
 * Non-NULL      true         Node has a scope, but no parent
 * Non-NULL      false        Node has a parent (which is also the scope)
 *
 * The parent field and orphan flag should always be considered as a unit. It
 * is STRONGLY recommended to only access them through the provided functions:
 *   hasparent()
 *   set_scope_and_parent()
 *   set_scope_no_parent()
 *   make_orphan_leave_scope()
 *   ast_parent()
 *   ast_set_scope()
 */

/* Every AST node has an annotation_type field, which points to the annotation
 * node when there is one. If there is a type node attached, it is in the
 * annotation_type field of the annotation, when there is one. If there is
 * no annotation, the type will be stored in the annotation_type field.
 *
 * These situations can be distinguished because an annotation must always be a
 * TK_ANNOTATION, and the type may never be a TK_ANNOTATION.
 *
 * It is STRONGLY recommended to only access them through provided functions:
 *   ast_type()
 *   settype()
 *   ast_annotation()
 *   setannotation()
 */

// The private bits of the flags values
enum
{
  AST_ORPHAN = 0x20,
  AST_INHERIT_FLAGS = (AST_FLAG_CAN_ERROR | AST_FLAG_CAN_SEND |
    AST_FLAG_MIGHT_SEND | AST_FLAG_RECURSE_1 | AST_FLAG_RECURSE_2),
  AST_HAS_MUTATION_EXCLUSIONS = 0x40000000,
  AST_ALL_FLAGS = 0xFFFFFFFFu
};


pony_static_assert((int)PASS_ALL <= (int)AST_FLAG_PASS_MASK, "Wrong pass mask");
pony_static_assert(AST_ORPHAN == (AST_FLAG_PASS_MASK + 1), "Wrong AST_ORPHAN");


struct ast_t
{
  token_t* t;
  symtab_t* symtab;
  void* data;
  ast_t* parent;
  ast_t* child;
  ast_t* sibling;
  ast_t* annotation_type;
  uint32_t flags;
#ifndef PONY_NDEBUG
  bool frozen;
#endif
};

static bool ast_cmp(ast_t* a, ast_t* b)
{
  return a == b;
}

DEFINE_LIST(astlist, astlist_t, ast_t, ast_cmp, NULL);

static const char in[] = "  ";
static const size_t in_len = 2;

enum print_special
{
  NOT_SPECIAL,
  SPECIAL_TYPE,
  SPECIAL_ANNOTATION
};

static const char special_char[] = {'(', ')', '[', ']', '\\', '\\'};

static void print(FILE* fp, ast_t* ast, size_t indent, enum print_special kind,
  size_t width);


static void print_token(FILE* fp, token_t* token)
{
  switch(token_get_id(token))
  {
    case TK_STRING:
    {
      char* escaped = token_print_escaped(token);
      fprintf(fp, "\"%s\"", escaped);
      token_free_escaped(escaped);
      break;
    }

    case TK_ID:
      fprintf(fp, "(id %s)", token_print(token));
      break;

    default:
      fprintf(fp, "%s", token_print(token));
      break;
  }
}

static size_t length(ast_t* ast, size_t indent, enum print_special kind)
{
  if(ast_id(ast) == TK_CAPENTRY)
    return (indent * in_len) + (size_t)cap_entry_snprint(NULL, 0, ast);

  size_t len = (indent * in_len) + strlen(token_print(ast->t));
  ast_t* child = ast->child;

  if((kind != NOT_SPECIAL) || (child != NULL) || (ast_type(ast) != NULL) ||
    (ast_annotation(ast) != NULL))
    len += 2;

  switch(token_get_id(ast->t))
  {
    case TK_STRING: len += 6; break;
    case TK_ID: len += 5; break;
    default: {}
  }

  if(ast->symtab != NULL)
    len += 6;

  while(child != NULL)
  {
    len += 1 + length(child, 0, NOT_SPECIAL);
    child = child->sibling;
  }

  if(ast_type(ast) != NULL)
    len += 1 + length(ast_type(ast), 0, SPECIAL_TYPE);

  if(ast_annotation(ast) != NULL)
    len += 1 + length(ast_annotation(ast), 0, SPECIAL_ANNOTATION);

  return len;
}

static void print_compact(FILE* fp, ast_t* ast, size_t indent,
  enum print_special kind)
{
  for(size_t i = 0; i < indent; i++)
    fprintf(fp, in);

  if(ast_id(ast) == TK_CAPENTRY)
  {
    cap_entry_fprint(fp, ast);
    return;
  }

  ast_t* child = ast->child;
  bool parens = (kind != NOT_SPECIAL) || (child != NULL) ||
    (ast_type(ast) != NULL) || (ast_annotation(ast) != NULL);

  if(parens)
    fputc(special_char[kind * 2], fp);

  print_token(fp, ast->t);

  if(ast->symtab != NULL)
    fprintf(fp, ":scope");

  if(ast_annotation(ast) != NULL)
  {
    fprintf(fp, " ");
    print_compact(fp, ast_annotation(ast), 0, SPECIAL_ANNOTATION);
  }

  while(child != NULL)
  {
    fprintf(fp, " ");
    print_compact(fp, child, 0, NOT_SPECIAL);
    child = child->sibling;
  }

  if(ast_type(ast) != NULL)
  {
    fprintf(fp, " ");
    print_compact(fp, ast_type(ast), 0, SPECIAL_TYPE);
  }

  if(parens)
    fputc(special_char[(kind * 2) + 1], fp);
}

static void print_extended(FILE* fp, ast_t* ast, size_t indent,
  enum print_special kind, size_t width)
{
  for(size_t i = 0; i < indent; i++)
    fprintf(fp, in);

  if(ast_id(ast) == TK_CAPENTRY)
  {
    cap_entry_fprint(fp, ast);
    return;
  }

  ast_t* child = ast->child;
  bool parens = (kind != NOT_SPECIAL) || (child != NULL) ||
    (ast_type(ast) != NULL) || (ast_annotation(ast) != NULL);

  if(parens)
    fputc(special_char[kind * 2], fp);

  print_token(fp, ast->t);

  if(ast->symtab != NULL)
    fprintf(fp, ":scope");

  fprintf(fp, "\n");

  if(ast_annotation(ast) != NULL)
    print(fp, ast_annotation(ast), indent + 1, SPECIAL_ANNOTATION, width);

  while(child != NULL)
  {
    print(fp, child, indent + 1, NOT_SPECIAL, width);
    child = child->sibling;
  }

  if(ast_type(ast) != NULL)
    print(fp, ast_type(ast), indent + 1, SPECIAL_TYPE, width);

  if(parens)
  {
    for(size_t i = 0; i < indent; i++)
      fprintf(fp, in);

    fputc(special_char[(kind * 2) + 1], fp);
  }
}

static void print_verbose(FILE* fp, ast_t* ast, size_t indent,
  enum print_special kind)
{
  for(size_t i = 0; i < indent; i++)
    fprintf(fp, in);

  ast_t* child = ast->child;
  bool parens = (kind != NOT_SPECIAL) || (child != NULL) ||
    (ast_type(ast) != NULL) || (ast_annotation(ast) != NULL);

  if(parens)
    fputc(special_char[kind * 2], fp);

  print_token(fp, ast->t);
  fprintf(fp, ":%p,%0x", ast, ast->flags);

  if(ast->data != NULL)
    fprintf(fp, ":data=%p", ast->data);

  if(ast->symtab != NULL)
  {
    fprintf(fp, ":scope {\n");

    size_t i = HASHMAP_BEGIN;
    symbol_t* sym;

    while((sym = symtab_next(ast->symtab, &i)) != NULL)
    {
      fprintf(fp, "  %s (%d): %p", sym->name, sym->status, sym->def);

      if(sym->nocase_def != NULL)
        fprintf(fp, " [nocase=%p]", sym->nocase_def);

      fprintf(fp, "\n");
    }

    fprintf(fp, "}");
  }

  fprintf(fp, "\n");

  if(ast_annotation(ast) != NULL)
    print_verbose(fp, ast_annotation(ast), indent + 1, SPECIAL_ANNOTATION);

  while(child != NULL)
  {
    print_verbose(fp, child, indent + 1, NOT_SPECIAL);
    child = child->sibling;
  }

  if(ast_type(ast) != NULL)
    print_verbose(fp, ast_type(ast), indent + 1, SPECIAL_TYPE);

  if(parens)
  {
    for(size_t i = 0; i < indent; i++)
      fprintf(fp, in);

    fprintf(fp, "%c\n", special_char[(kind * 2) + 1]);
  }
}

static void print(FILE* fp, ast_t* ast, size_t indent, enum print_special kind,
  size_t width)
{
  size_t len = length(ast, indent, kind);

  if(len < width)
    print_compact(fp, ast, indent, kind);
  else
    print_extended(fp, ast, indent, kind, width);

  fprintf(fp, "\n");
}

// Report whether the given node has a valid parent
static bool hasparent(ast_t* ast)
{
  return !ast_checkflag(ast, AST_ORPHAN) && (ast->parent != NULL);
}

// Set both the parent and scope for the given node
static void set_scope_and_parent(ast_t* ast, ast_t* parent)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  ast->parent = parent;
  ast_clearflag(ast, AST_ORPHAN);
}

// Set the scope for the given node, but set it no have no parent
static void set_scope_no_parent(ast_t* ast, ast_t* scope)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  ast->parent = scope;
  ast_setflag(ast, AST_ORPHAN);
}

// Remove the given node's parent without changing its scope (if any)
static void make_orphan_leave_scope(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  ast_setflag(ast, AST_ORPHAN);
}

static void close_subtree(ast_t* orig, ast_t* copy);

static bool subtree_needs_close(ast_t* ast)
{
  if(ast == NULL)
    return false;

  if((ast->symtab != NULL) && (symtab_size(ast->symtab) > 0))
    return true;

  switch(ast_id(ast))
  {
    case TK_LET:
    case TK_VAR:
    case TK_MATCH_CAPTURE:
    case TK_PARAM:
    case TK_FLET:
    case TK_FVAR:
    case TK_EMBED:
    case TK_LAMBDACAPTURE:
    case TK_TYPEPARAM:
    case TK_OBJECT:
    case TK_LAMBDA:
    case TK_BARELAMBDA:
      return true;

    default: {}
  }

  for(ast_t* child = ast->child; child != NULL; child = child->sibling)
  {
    if(subtree_needs_close(child))
      return true;
  }

  if(subtree_needs_close(ast_type(ast)) ||
    subtree_needs_close(ast_annotation(ast)))
    return true;

  return false;
}

static void close_param_default(ast_t* orig_param, ast_t* copy_param)
{
  ast_t* orig_def = ast_childidx(orig_param, 2);

  if((orig_def != NULL) && (ast_id(orig_def) != TK_NONE) &&
    subtree_needs_close(orig_def))
    close_subtree(orig_def, ast_childidx(copy_param, 2));
}

static ast_t* duplicate(ast_t* parent, ast_t* ast, bool close_params);

static ast_t* duplicate_shell(ast_t* parent, ast_t* ast, bool dup_type,
  bool dup_annotation, bool dup_symtab, bool close_params)
{
  pony_assert(ast_id(ast) != TK_PROGRAM && ast_id(ast) != TK_MODULE &&
    ast_id(ast) != TK_FILE);
  pony_assert((ast_id(ast) != TK_TUPLETYPE) || (ast_data(ast) == NULL));

  ast_t* n = ast_token(token_dup(ast->t));
  n->data = ast->data;
  n->flags = ast->flags & AST_ALL_FLAGS;
  // We don't actually want to copy the orphan flag, but the following if
  // always explicitly sets or clears it.

  if(parent == NULL)
    set_scope_no_parent(n, ast->parent);
  else
    set_scope_and_parent(n, parent);

  if(dup_annotation)
    ast_setannotation(n, duplicate(NULL, ast_annotation(ast), close_params));

  if(dup_type)
    ast_settype(n, duplicate(NULL, ast_type(ast), close_params));

  if(dup_symtab && (ast->symtab != NULL))
    n->symtab = symtab_dup(ast->symtab);

  return n;
}

static ast_t* duplicate_node(ast_t* parent, ast_t* ast, bool close_params)
{
  ast_t* n = duplicate_shell(parent, ast, true, true, true, close_params);

  bool close_this_param = close_params && (ast_id(ast) == TK_PARAM);
  n->child = duplicate(n, ast->child, close_this_param ? false : close_params);

  // Close copied default-argument expressions so internal local references
  // stay paired with their declarations in the duplicate regardless of which
  // pass duplicated the enclosing TK_PARAM or TK_FUNTYPE.
  if(close_this_param)
    close_param_default(ast, n);

  return n;
}

// Copies `ast`, and its later siblings too if `parent` isn't NULL. This doesn't
// recurse for each sibling, because an array literal can have enough elements
// to overflow the stack.
static ast_t* duplicate(ast_t* parent, ast_t* ast, bool close_params)
{
  if(ast == NULL)
    return NULL;

  ast_t* first = duplicate_node(parent, ast, close_params);

  if(parent != NULL)
  {
    ast_t* last = first;

    for(ast = ast->sibling; ast != NULL; ast = ast->sibling)
    {
      last->sibling = duplicate_node(parent, ast, close_params);
      last = last->sibling;
    }
  }

  return first;
}

ast_t* ast_new(token_t* t, token_id id)
{
  return ast_token(token_dup_new_id(t, id));
}

ast_t* ast_blank(token_id id)
{
  return ast_token(token_new(id));
}

ast_t* ast_token(token_t* t)
{
  ast_t* ast = POOL_ALLOC(ast_t);
  memset(ast, 0, sizeof(ast_t));
  ast->t = t;

  switch(token_get_id(t))
  {
  case TK_PROGRAM:
    ast->data = program_create();
    break;

  default:
    break;
  }

  return ast;
}

ast_t* ast_from(ast_t* ast, token_id id)
{
  pony_assert(ast != NULL);
  ast_t* new_ast = ast_token(token_dup_new_id(ast->t, id));
  set_scope_no_parent(new_ast, ast->parent);
  return new_ast;
}

ast_t* ast_from_arrow(ast_t* orig, ast_t* left, ast_t* right)
{
  pony_assert(orig != NULL);
  pony_assert(ast_id(orig) == TK_ARROW);

  pony_assert(arrow_mods_empty(orig));

  ast_t* arrow = ast_from(orig, TK_ARROW);
  ast_append(arrow, left);
  ast_append(arrow, right);

  if(ast_checkflag(orig, AST_FLAG_ARROW_BUILT))
    ast_setflag(arrow, AST_FLAG_ARROW_BUILT);

  ast_t* view_ctx = ast_arrow_view_ctx(orig);

  if(view_ctx != NULL)
    ast_arrow_set_view_ctx(arrow, ast_dup(view_ctx));

  return arrow;
}

ast_t* ast_arrow_view_ctx(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  for(ast_t* child = ast_childidx(arrow, 2); child != NULL;
    child = ast_sibling(child))
  {
    if(ast_id(child) == TK_VIEWCTX)
      return child;
  }

  return NULL;
}

bool ast_view_ctx_is_empty(ast_t* view_ctx)
{
  return (ast_id(ast_child(view_ctx)) == TK_NONE) &&
    (ast_childcount(view_ctx) == 1);
}

void ast_arrow_set_view_ctx(ast_t* arrow, ast_t* view_ctx)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  pony_assert(ast_arrow_view_ctx(arrow) == NULL);
  pony_assert(ast_id(view_ctx) == TK_VIEWCTX);
  pony_assert(ast_parent(view_ctx) == NULL);

  // An empty context is the same as none, and equal types have equal trees.
  pony_assert(!ast_view_ctx_is_empty(view_ctx));

  ast_pass_record(view_ctx, pass_prev(PASS_ALL));
  ast_append(arrow, view_ctx);
}

// Left sides that need AST_FLAG_ARROW_BUILT. The parser accepts them, but a
// program can't use a class type, a union, an intersection, a viewpoint or a
// tag as a viewpoint, and it can use only some type parameters. An alias can
// stand for any of these.
static bool left_needs_provenance(ast_t* arrow)
{
  switch(ast_id(ast_child(arrow)))
  {
    case TK_ARROW:
    case TK_NOMINAL:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    case TK_TAG:
      return true;

    default: {}
  }

  return false;
}

void ast_arrow_mark_provenance(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  // ast_setflag asserts on a frozen node, so write only when needed.
  if(left_needs_provenance(arrow) &&
    !ast_checkflag(arrow, AST_FLAG_ARROW_BUILT))
    ast_setflag(arrow, AST_FLAG_ARROW_BUILT);
}

bool ast_arrow_has_unbuilt_left(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  if(!left_needs_provenance(arrow) ||
    ast_checkflag(arrow, AST_FLAG_ARROW_BUILT))
    return false;

  // A program can't write whole-type steps on a viewpoint.
  pony_assert((ast_id(ast_child(arrow)) != TK_ARROW) ||
    arrow_mods_empty(ast_child(arrow)));
  return true;
}

ast_t* ast_from_string(ast_t* ast, const char* name, strtable_t* strtab)
{
  if(name == NULL)
    return ast_from(ast, TK_NONE);

  token_t* t = token_dup_new_id(ast->t, TK_ID);
  token_set_string(t, name, 0, strtab);

  ast_t* new_ast = ast_token(t);
  set_scope_no_parent(new_ast, ast->parent);
  return new_ast;
}

ast_t* ast_from_capentry(ast_t* ast, uint64_t low, uint64_t high)
{
  pony_assert(ast != NULL);
  token_t* t = token_dup_new_id(ast->t, TK_CAPENTRY);

  lexint_t lexint = {low, high};
  token_set_int(t, &lexint);

  ast_t* new_ast = ast_token(t);
  set_scope_no_parent(new_ast, ast->parent);
  return new_ast;
}

ast_t* ast_from_argindex(ast_t* ast, size_t index)
{
  pony_assert(ast != NULL);
  token_t* t = token_dup_new_id(ast->t, TK_ARGINDEX);

  lexint_t lexint = {(uint64_t)index, 0};
  token_set_int(t, &lexint);

  ast_t* new_ast = ast_token(t);
  set_scope_no_parent(new_ast, ast->parent);
  return new_ast;
}

ast_t* ast_from_int(ast_t* ast, uint64_t value)
{
  pony_assert(ast != NULL);
  token_t* t = token_dup_new_id(ast->t, TK_INT);

  lexint_t lexint = {value, 0};
  token_set_int(t, &lexint);

  ast_t* new_ast = ast_token(t);
  set_scope_no_parent(new_ast, ast->parent);
  return new_ast;
}

ast_t* ast_from_float(ast_t* ast, double value)
{
  pony_assert(ast != NULL);
  token_t* t = token_dup_new_id(ast->t, TK_FLOAT);
  token_set_float(t, value);

  ast_t* new_ast = ast_token(t);
  set_scope_no_parent(new_ast, ast->parent);
  return new_ast;
}

token_id ast_bare_cap_eph(ast_t* ast)
{
  pony_assert(ast != NULL);
  token_id id = ast_id(ast);
  pony_assert(
    (id == TK_ISO) || (id == TK_TRN) || (id == TK_REF) ||
    (id == TK_VAL) || (id == TK_BOX) || (id == TK_TAG));

  ast_t* child = ast_child(ast);

  if(child == NULL)
    return TK_NONE;

  pony_assert((id == TK_ISO) || (id == TK_TRN));
  pony_assert(ast_id(child) == TK_EPHEMERAL);
  pony_assert(ast_sibling(child) == NULL);
  return TK_EPHEMERAL;
}

ast_t* ast_from_bare_cap(ast_t* pos, token_id cap, token_id eph)
{
  pony_assert(pos != NULL);
  pony_assert(
    (cap == TK_ISO) || (cap == TK_TRN) || (cap == TK_REF) ||
    (cap == TK_VAL) || (cap == TK_BOX) || (cap == TK_TAG));
  pony_assert((eph == TK_NONE) || (eph == TK_EPHEMERAL));

  ast_t* node = ast_from(pos, cap);

  if(eph == TK_EPHEMERAL)
  {
    pony_assert((cap == TK_ISO) || (cap == TK_TRN));
    ast_append(node, ast_from(pos, TK_EPHEMERAL));
  }

  return node;
}

ast_t* ast_dup(ast_t* ast)
{
  return duplicate(NULL, ast, true);
}

typedef struct node_pair_t
{
  ast_t* from;
  ast_t* to;
} node_pair_t;

static size_t node_pair_hash(node_pair_t* p)
{
  return ponyint_hash_ptr(p->from);
}

static bool node_pair_cmp(node_pair_t* a, node_pair_t* b)
{
  return a->from == b->from;
}

static void node_pair_free(node_pair_t* p)
{
  POOL_FREE(node_pair_t, p);
}

DECLARE_HASHMAP(node_map, node_map_t, node_pair_t);
DEFINE_HASHMAP(node_map, node_map_t, node_pair_t, node_pair_hash,
  node_pair_cmp, node_pair_free);

static void map_tree(node_map_t* map, ast_t* from, ast_t* to);
static void remap_tree(node_map_t* map, ast_t* ast);

// Record every node of the sibling lists starting at `from` and `to`.
static void map_list(node_map_t* map, ast_t* from, ast_t* to)
{
  for(; from != NULL; from = from->sibling, to = to->sibling)
  {
    pony_assert(to != NULL);
    map_tree(map, from, to);
  }
}

// Record `from` and every node below it, including the nodes of its type and
// annotation, against the node at the same place in `to`. A type or an
// annotation is a single node: duplicate() copies it without its siblings.
static void map_tree(node_map_t* map, ast_t* from, ast_t* to)
{
  node_pair_t* p = POOL_ALLOC(node_pair_t);
  p->from = from;
  p->to = to;
  node_map_put(map, p);

  map_list(map, from->child, to->child);

  if(ast_type(from) != NULL)
    map_tree(map, ast_type(from), ast_type(to));

  if(ast_annotation(from) != NULL)
    map_tree(map, ast_annotation(from), ast_annotation(to));
}

static ast_t* mapped_node(node_map_t* map, ast_t* node)
{
  node_pair_t key;
  key.from = node;
  size_t index = HASHMAP_UNKNOWN;
  node_pair_t* p = node_map_get(map, &key, &index);
  return (p == NULL) ? NULL : p->to;
}

// Point every data pointer and symbol table entry of `ast` and the nodes below
// it that refers to a node of the original at the corresponding node of the
// copy. The data of a TK_SEQ stays: it can be the method that a default
// argument was copied from. When that method is the one being copied, the copy
// can be temporary (attach_body in pass/traits.c frees it), so the data has to
// stay the original.
static void remap_tree(node_map_t* map, ast_t* ast)
{
  if((ast->data != NULL) && (ast_id(ast) != TK_SEQ))
  {
    ast_t* to = mapped_node(map, (ast_t*)ast->data);
    if(to != NULL)
      ast->data = to;
  }

  if(ast->symtab != NULL)
  {
    size_t i = HASHMAP_BEGIN;
    symbol_t* sym;

    while((sym = symtab_next(ast->symtab, &i)) != NULL)
    {
      if(sym->def != NULL)
      {
        ast_t* to = mapped_node(map, sym->def);
        if(to != NULL)
          sym->def = to;
      }

      if(sym->nocase_def != NULL)
      {
        ast_t* to = mapped_node(map, sym->nocase_def);
        if(to != NULL)
          sym->nocase_def = to;
      }
    }
  }

  for(ast_t* child = ast->child; child != NULL; child = child->sibling)
    remap_tree(map, child);

  if(ast_type(ast) != NULL)
    remap_tree(map, ast_type(ast));

  if(ast_annotation(ast) != NULL)
    remap_tree(map, ast_annotation(ast));
}

static void close_subtree_without(ast_t* orig, ast_t* copy, ast_t* skip_child)
{
  node_map_t map;
  node_map_init(&map, 64);

  if(skip_child == NULL)
  {
    map_tree(&map, orig, copy);
  } else {
    node_pair_t* root_pair = POOL_ALLOC(node_pair_t);
    root_pair->from = orig;
    root_pair->to = copy;
    node_map_put(&map, root_pair);

    for(ast_t* fc = orig->child, *tc = copy->child; fc != NULL;
      fc = fc->sibling, tc = tc->sibling)
    {
      pony_assert(tc != NULL);

      if(fc != skip_child)
        map_tree(&map, fc, tc);
    }

    if(ast_type(orig) != NULL)
      map_tree(&map, ast_type(orig), ast_type(copy));

    if(ast_annotation(orig) != NULL)
      map_tree(&map, ast_annotation(orig), ast_annotation(copy));
  }

  remap_tree(&map, copy);
  node_map_destroy(&map);
}

static void close_subtree(ast_t* orig, ast_t* copy)
{
  close_subtree_without(orig, copy, NULL);
}

ast_t* ast_dup_closed(ast_t* ast)
{
  ast_t* copy = duplicate(NULL, ast, false);
  close_subtree(ast, copy);
  return copy;
}

ast_t* ast_dup_closed_without_child(ast_t* ast, size_t skip_index)
{
  if(ast == NULL)
    return NULL;

  ast_t* n = duplicate_shell(NULL, ast, true, true, true, false);
  ast_t* skipped_src = NULL;
  ast_t* dst_last = NULL;
  size_t idx = 0;

  for(ast_t* src_child = ast->child; src_child != NULL;
    src_child = ast_sibling(src_child), idx++)
  {
    ast_t* dst_child;

    if(idx == skip_index)
    {
      skipped_src = src_child;
      dst_child = ast_from(src_child, TK_NONE);
    } else {
      dst_child = duplicate(NULL, src_child, false);
    }

    set_scope_and_parent(dst_child, n);

    if(dst_last == NULL)
      n->child = dst_child;
    else
      dst_last->sibling = dst_child;

    dst_last = dst_child;
  }

  pony_assert(skipped_src != NULL);

  if((n->symtab != NULL) && (skipped_src != NULL) &&
    (ast_id(skipped_src) != TK_NONE))
    symtab_remove_within(n->symtab, skipped_src);

  close_subtree_without(ast, n, skipped_src);
  return n;
}

ast_t* ast_dup_partial(ast_t* ast, bool* dup_child, bool dup_type,
  bool dup_annotation, bool dup_symtab)
{
  if(ast == NULL)
    return NULL;

  pony_assert(ast_id(ast) != TK_PROGRAM && ast_id(ast) != TK_MODULE &&
    ast_id(ast) != TK_FILE);

  ast_t* n = ast_token(token_dup(ast->t));
  n->data = ast->data;
  n->flags = ast->flags & AST_ALL_FLAGS;
  set_scope_no_parent(n, ast->parent);

  if(dup_annotation)
    ast_setannotation(n, duplicate(NULL, ast_annotation(ast), true));

  if(dup_type)
    ast_settype(n, duplicate(NULL, ast_type(ast), true));

  if(dup_symtab && (ast->symtab != NULL))
    n->symtab = symtab_dup(ast->symtab);

  ast_t* src_child = ast->child;

  if(src_child != NULL)
  {
    ast_t* dst_child;

    if(dup_child[0])
      dst_child = duplicate(NULL, src_child, true);
    else
      dst_child = ast_blank(TK_NONE);

    n->child = dst_child;
    set_scope_and_parent(dst_child, n);

    src_child = ast_sibling(src_child);
    size_t idx = 1;

    for(; src_child != NULL; (src_child = ast_sibling(src_child)), idx++)
    {
      ast_t* dst_sibling;

      if(dup_child[idx])
        dst_sibling = duplicate(NULL, src_child,
          !((ast_id(ast) == TK_PARAM) && (idx == 2)));
      else
        dst_sibling = ast_blank(TK_NONE);

      dst_child->sibling = dst_sibling;
      dst_child = dst_sibling;
      set_scope_and_parent(dst_sibling, n);
    }

    if((ast_id(ast) == TK_PARAM) && (idx > 2) && dup_child[2])
      close_param_default(ast, n);
  }

  return n;
}

void ast_scope(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  ast->symtab = symtab_new();
}

void ast_unscope(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  if(ast->symtab != NULL)
  {
    symtab_free(ast->symtab);
    ast->symtab = NULL;
  }
}

bool ast_has_scope(ast_t* ast)
{
  pony_assert(ast != NULL);
  return ast->symtab != NULL;
}

void ast_set_scope(ast_t* ast, ast_t* scope)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  pony_assert(!hasparent(ast));
  set_scope_no_parent(ast, scope);
}

void ast_set_unlisted_parent(ast_t* ast, ast_t* parent)
{
  pony_assert(ast != NULL);
  pony_assert(ast_parent(ast) == NULL);
  pony_assert(parent != NULL);
  set_scope_and_parent(ast, parent);
}

symtab_t* ast_get_symtab(ast_t* ast)
{
  pony_assert(ast != NULL);
  // Allowing direct access to the symtab includes write access, so we forbid
  // any direct access if the AST is immutable.
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  return ast->symtab;
}

ast_t* ast_setid(ast_t* ast, token_id id)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  token_set_id(ast->t, id);
  return ast;
}

void ast_setpos(ast_t* ast, source_t* source, size_t line, size_t pos)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  token_set_pos(ast->t, source, line, pos);
}

token_id ast_id(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_get_id(ast->t);
}

size_t ast_line(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_line_number(ast->t);
}

size_t ast_pos(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_line_position(ast->t);
}

source_t* ast_source(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_source(ast->t);
}

// The index in the source of the first character of the line that is `lines`
// lines after the one that starts at the index `start`.
static size_t source_skip_lines(source_t* source, size_t start, size_t lines)
{
  for(size_t i = 0; i < lines; i++)
  {
    const char* end = (const char*)memchr(source->m + start, '\n',
      source->len - start);

    if(end == NULL)
      return source->len;

    start = (size_t)(end - source->m) + 1;
  }

  return start;
}

size_t ast_len(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_length(ast->t);
}

size_t ast_len_on_line(ast_t* ast)
{
  size_t len = ast_len(ast);
  source_t* source = ast_source(ast);

  // Only a string can have a line break in it.
  if((ast_id(ast) != TK_STRING) || (source == NULL))
    return len;

  size_t start = source_skip_lines(source, 0, ast_line(ast) - 1) +
    ast_pos(ast) - 1;

  if((start > source->len) || (len > (source->len - start)))
    return len;

  const char* end = (const char*)memchr(source->m + start, '\n', len);
  return (end == NULL) ? len : (size_t)(end - (source->m + start));
}

void* ast_data(ast_t* ast)
{
  if(ast == NULL)
    return NULL;

  return ast->data;
}

ast_t* ast_setdata(ast_t* ast, void* data)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  ast->data = data;
  return ast;
}

bool ast_canerror(ast_t* ast)
{
  pony_assert(ast != NULL);
  return ast_checkflag(ast, AST_FLAG_CAN_ERROR) != 0;
}

void ast_seterror(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  ast_setflag(ast, AST_FLAG_CAN_ERROR);
}

bool ast_cansend(ast_t* ast)
{
  pony_assert(ast != NULL);
  return ast_checkflag(ast, AST_FLAG_CAN_SEND) != 0;
}

void ast_setsend(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  ast_setflag(ast, AST_FLAG_CAN_SEND);
}

bool ast_mightsend(ast_t* ast)
{
  pony_assert(ast != NULL);
  return ast_checkflag(ast, AST_FLAG_MIGHT_SEND) != 0;
}

void ast_setmightsend(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  ast_setflag(ast, AST_FLAG_MIGHT_SEND);
}

void ast_clearmightsend(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  ast_clearflag(ast, AST_FLAG_MIGHT_SEND);
}

void ast_inheritflags_from(ast_t* ast, ast_t* child)
{
  ast_setflag(ast, child->flags & AST_INHERIT_FLAGS);
}

void ast_inheritflags(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  for(ast_t* child = ast->child; child != NULL; child = ast_sibling(child))
    ast_inheritflags_from(ast, child);
}

void ast_record_omissions(ast_t* ast, ast_t* cap, ast_t* result)
{
  pony_assert((ast_id(ast) == TK_FUN) || (ast_id(ast) == TK_NOMINAL));
  token_set_omissions(ast->t, ast_id(cap) == TK_NONE,
    (result != NULL) && (ast_id(result) == TK_NONE));
}

bool ast_omitted_cap(ast_t* ast)
{
  return token_omitted_cap(ast->t);
}

bool ast_omitted_result(ast_t* ast)
{
  return token_omitted_result(ast->t);
}

int ast_checkflag(ast_t* ast, uint32_t flag)
{
  pony_assert(ast != NULL);
  pony_assert((flag & AST_ALL_FLAGS) == flag);

  return ast->flags & flag;
}

void ast_setflag(ast_t* ast, uint32_t flag)
{
  pony_assert(ast != NULL);
  pony_assert((flag & AST_ALL_FLAGS) == flag);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  ast->flags |= flag;
}

void ast_setflag_tree(ast_t* ast, uint32_t flag)
{
  ast_setflag(ast, flag);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    ast_setflag_tree(child, flag);
}

void ast_clearflag(ast_t* ast, uint32_t flag)
{
  pony_assert(ast != NULL);
  pony_assert((flag & AST_ALL_FLAGS) == flag);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  ast->flags &= ~flag;
}

void ast_resetpass(ast_t* ast, uint32_t flag)
{
  pony_assert((flag & AST_FLAG_PASS_MASK) == flag);

  if(ast == NULL)
    return;

#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  if(ast_checkflag(ast, AST_FLAG_PRESERVE))
    return;

  token_id id = ast_id(ast);

  // Recorded capability changes, view contexts and argument-order metadata are
  // not source and no pass processes them.
  if((id == TK_CAPENTRY) || (id == TK_VIEWMODS) || (id == TK_VIEWCTX) ||
    (id == TK_ARGORDER) || (id == TK_ARGINDEX))
    return;

  ast_clearflag(ast, AST_FLAG_PASS_MASK);
  ast_setflag(ast, flag);
  ast_resetpass(ast_type(ast), flag);

  for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
    ast_resetpass(p, flag);
}

const char* ast_get_print_to(ast_t* ast, char* buffer)
{
  pony_assert(ast != NULL);
  return token_print_to(ast->t, buffer);
}

const char* ast_get_print(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_print(ast->t);
}

const char* ast_name(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_string(ast->t);
}


static bool is_enclosing_this_name(ast_t* id)
{
  // Nothing that the program declares can have either name.
  const char* name = ast_nice_name(id);
  return (strcmp(name, "this") == 0) || (strcmp(name, "outer this") == 0);
}

bool ast_is_enclosing_this(ast_t* ast)
{
  return (ast_id(ast) == TK_TYPEPARAMREF) &&
    is_enclosing_this_name(ast_child(ast));
}

bool ast_is_enclosing_this_param(ast_t* ast)
{
  return (ast_id(ast) == TK_TYPEPARAM) &&
    is_enclosing_this_name(ast_child(ast));
}

void ast_set_enclosing_cap(ast_t* param, ast_t* cap)
{
  ast_t* from = (cap != NULL) ? cap : param;
  ast_setpos(ast_childidx(param, 2), ast_source(from), ast_line(from),
    ast_pos(from));
}

ast_t* ast_enclosing_cap(ast_t* param)
{
  ast_t* cap = ast_childidx(param, 2);

  if((ast_id(cap) != TK_NONE) || ((ast_source(cap) == ast_source(param)) &&
    (ast_line(cap) == ast_line(param)) && (ast_pos(cap) == ast_pos(param))))
    return NULL;

  return cap;
}

const char* ast_nice_name(ast_t* ast)
{
  pony_assert(ast != NULL);
  pony_assert(ast_id(ast) == TK_ID);

  if(ast->data != NULL)
    return (const char*)ast->data;

  return ast_name(ast);
}

// Set the name of a TK_ID that diagnostics and tools show.
void ast_set_nice_name(ast_t* ast, const char* nice, strtable_t* strtab)
{
  pony_assert(ast != NULL);
  pony_assert(ast_id(ast) == TK_ID);
  ast_setdata(ast, (void*)stringtab(strtab, nice));
}


size_t ast_name_len(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_string_len(ast->t);
}

void ast_set_name(ast_t* ast, const char* name, strtable_t* strtab)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  token_set_string(ast->t, name, 0, strtab);
}

void ast_set_name_len(ast_t* ast, const char* name, size_t len,
  strtable_t* strtab)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  token_set_string(ast->t, name, len, strtab);
}

// The number of bytes in the source from the start of `first` to the end of
// `last`, or the length of `first` if `last` isn't after it in the same source.
static size_t source_length_to(token_t* first, token_t* last)
{
  source_t* source = token_source(first);
  size_t first_line = token_line_number(first);
  size_t last_line = token_line_number(last);

  if((source == NULL) || (source != token_source(last)) ||
    (last_line < first_line))
    return token_length(first);

  size_t start = token_line_position(first);
  size_t end = token_line_position(last) + token_length(last);

  if(last_line > first_line)
  {
    size_t line = source_skip_lines(source, 0, first_line - 1);
    end += source_skip_lines(source, line, last_line - first_line) - line;
  }

  return (end > start) ? (end - start) : token_length(first);
}

void ast_set_name_concat(ast_t* ast, ast_t* left, ast_t* right,
  strtable_t* strtab)
{
  size_t left_len = ast_name_len(left);
  size_t right_len = ast_name_len(right);
  size_t len = left_len + right_len;

  char* buf = (char*)ponyint_pool_alloc_size(len + 1);
  memcpy(buf, ast_name(left), left_len);
  memcpy(buf + left_len, ast_name(right), right_len);
  buf[len] = '\0';

  ast_set_name_len(ast, buf, len, strtab);
  ponyint_pool_free_size(len + 1, buf);
  token_set_length(ast->t, source_length_to(ast->t, right->t));
}

double ast_float(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_float(ast->t);
}

lexint_t* ast_int(ast_t* ast)
{
  pony_assert(ast != NULL);
  return token_int(ast->t);
}

ast_t* ast_type(ast_t* ast)
{
  pony_assert(ast != NULL);

  // An annotation may never have a type.
  if(ast_id(ast) == TK_ANNOTATION)
    return NULL;

  // If the annotation_type is an annotation, the type node (if any) is in the
  // annotation_type field of the annotation node.
  ast_t* type = ast->annotation_type;
  if((type != NULL) && (ast_id(type) == TK_ANNOTATION))
    type = type->annotation_type;

  return type;
}

static void settype(ast_t* ast, ast_t* type, bool allow_free)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  // An annotation may never have a type.
  if(ast_id(ast) == TK_ANNOTATION)
    pony_assert(type == NULL);

  // A type can never be a TK_ANNOTATION.
  if(type != NULL)
    pony_assert(ast_id(type) != TK_ANNOTATION);

  ast_t* prev_type = ast_type(ast);
  if(prev_type == type)
    return;

  if(type != NULL)
  {
    if(hasparent(type))
      type = duplicate_node(ast, type, true);

    set_scope_and_parent(type, ast);
  }

  if((ast->annotation_type != NULL) &&
    (ast_id(ast->annotation_type) == TK_ANNOTATION))
    ast->annotation_type->annotation_type = type;
  else
    ast->annotation_type = type;

  if(allow_free)
    ast_free(prev_type);
}

void ast_settype(ast_t* ast, ast_t* type)
{
  settype(ast, type, true);
}

ast_t* ast_annotation(ast_t* ast)
{
  pony_assert(ast != NULL);

  // An annotation may never be annotated.
  if(ast_id(ast) == TK_ANNOTATION)
    return NULL;

  // If annotation_type is an annotation, we return it.
  ast_t* annotation = ast->annotation_type;
  if((annotation != NULL) && (ast_id(annotation) == TK_ANNOTATION))
    return annotation;

  return NULL;
}

void setannotation(ast_t* ast, ast_t* annotation, bool allow_free)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  // An annotation may never be annotated.
  if(ast_id(ast) == TK_ANNOTATION)
    pony_assert(annotation == NULL);

  // An annotation must always be a TK_ANNOTATION (or NULL).
  if(annotation != NULL)
    pony_assert(ast_id(annotation) == TK_ANNOTATION);

  ast_t* prev_annotation = ast_annotation(ast);
  if(prev_annotation == annotation)
    return;

  if(annotation != NULL)
  {
    pony_assert(annotation->annotation_type == NULL);

    if(hasparent(annotation))
      annotation = duplicate_node(ast, annotation, true);

    if(prev_annotation != NULL)
    {
      annotation->annotation_type = prev_annotation->annotation_type;
      prev_annotation->annotation_type = NULL;
    } else {
      annotation->annotation_type = ast->annotation_type;
    }

    ast->annotation_type = annotation;

    set_scope_and_parent(annotation, ast);
  } else {
    pony_assert(prev_annotation != NULL);

    ast->annotation_type = prev_annotation->annotation_type;
    prev_annotation->annotation_type = NULL;
  }

  if(allow_free)
    ast_free(prev_annotation);
}

void ast_setannotation(ast_t* ast, ast_t* annotation)
{
  setannotation(ast, annotation, true);
}

ast_t* ast_consumeannotation(ast_t* ast)
{
  ast_t* prev_annotation = ast_annotation(ast);

  setannotation(ast, NULL, false);

  if(prev_annotation != NULL)
    make_orphan_leave_scope(prev_annotation);

  return prev_annotation;
}

void ast_add_internal_annotation(ast_t* ast, const char* name,
  strtable_t* strtab)
{
  pony_assert(ast != NULL);

  ast_t* annotation = ast_annotation(ast);

  if(annotation == NULL)
  {
    annotation = ast_blank(TK_ANNOTATION);
    ast_setannotation(ast, annotation);
  }

  ast_t* id = ast_from_string(annotation, name, strtab);
  ast_append(annotation, id);

  // The syntax pass rejects internal annotations in source, so record that
  // pass as already run on these nodes.
  ast_pass_record(annotation, PASS_SYNTAX);
  ast_pass_record(id, PASS_SYNTAX);
}

bool ast_has_annotation(ast_t* ast, const char* name, strtable_t* strtab)
{
  pony_assert(ast != NULL);

  ast_t* annotation = ast_annotation(ast);

  if((annotation != NULL) && (ast_id(annotation) == TK_ANNOTATION))
  {
    const char* strtab_name = stringtab_find(strtab, name, strlen(name));

    if(strtab_name == NULL)
      return false;

    ast_t* elem = ast_child(annotation);
    while(elem != NULL)
    {
      if(ast_name(elem) == strtab_name)
        return true;
      elem = ast_sibling(elem);
    }
  }

  return false;
}

uint16_t ast_mutation_exclusions(ast_t* ast)
{
  uint16_t exclusions = 0;
  for(; ast != NULL; ast = ast_parent(ast))
  {
    if(ast_checkflag(ast, AST_HAS_MUTATION_EXCLUSIONS))
      exclusions |= token_mutation_exclusions(ast->t);
  }

  return exclusions;
}

void ast_exclude_mutations(ast_t* ast, uint16_t categories)
{
  if(categories == 0)
    return;

  // A copied token can carry a mask from its original node. The AST flag
  // determines whether the mask applies to this node.
  if(ast_checkflag(ast, AST_HAS_MUTATION_EXCLUSIONS))
    categories |= token_mutation_exclusions(ast->t);

  ast_setflag(ast, AST_HAS_MUTATION_EXCLUSIONS);
  token_set_mutation_exclusions(ast->t, categories);
}

bool ast_annotation_value(ast_t* ast, const char* name, strtable_t* strtab,
  lexint_t** value)
{
  pony_assert(ast != NULL);
  pony_assert(value != NULL);

  ast_t* annotation = ast_annotation(ast);

  if((annotation != NULL) && (ast_id(annotation) == TK_ANNOTATION))
  {
    const char* strtab_name = stringtab(strtab, name);
    ast_t* elem = ast_child(annotation);
    while(elem != NULL)
    {
      if(ast_name(elem) == strtab_name)
      {
        ast_t* arg = ast_child(elem);
        if((arg != NULL) && (ast_id(arg) == TK_INT))
          *value = ast_int(arg);
        else
          *value = NULL;
        return true;
      }
      elem = ast_sibling(elem);
    }
  }

  *value = NULL;
  return false;
}

void ast_erase(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  ast_t* child = ast->child;

  while(child != NULL)
  {
    ast_t* next = child->sibling;
    ast_free(child);
    child = next;
  }

  ast->child = NULL;
  token_set_id(ast->t, TK_NONE);
}

ast_t* ast_nearest(ast_t* ast, token_id id)
{
  while((ast != NULL) && (token_get_id(ast->t) != id))
    ast = ast->parent;

  return ast;
}

ast_t* ast_parent(ast_t* ast)
{
  if(ast_checkflag(ast, AST_ORPHAN))
    return NULL;

  return ast->parent;
}

ast_t* ast_scope_parent(ast_t* ast)
{
  return ast->parent;
}

ast_t* ast_child(ast_t* ast)
{
  pony_assert(ast != NULL);
  return ast->child;
}

ast_t* ast_childidx(ast_t* ast, size_t idx)
{
  pony_assert(ast != NULL);
  ast_t* child = ast->child;

  while((child != NULL) && (idx > 0))
  {
    child = child->sibling;
    idx--;
  }

  return child;
}

ast_t* ast_childlast(ast_t* ast)
{
  ast_t* child = ast->child;

  if(child == NULL)
    return NULL;

  while(child->sibling != NULL)
    child = child->sibling;

  return child;
}

size_t ast_childcount(ast_t* ast)
{
  ast_t* child = ast->child;
  size_t count = 0;

  while(child != NULL)
  {
    count++;
    child = child->sibling;
  }

  return count;

}

size_t ast_nodecount(ast_t* ast)
{
  size_t count = 1;

  for(ast_t* child = ast->child; child != NULL; child = child->sibling)
    count += ast_nodecount(child);

  return count;
}

size_t ast_nodecount_bounded(ast_t* ast, size_t limit)
{
  if(ast == NULL)
    return 0;

  size_t count = 1;

  for(ast_t* child = ast->child; child != NULL; child = child->sibling)
  {
    if(count > limit)
      return count;

    count += ast_nodecount_bounded(child, limit - count);
  }

  return count;
}

ast_t* ast_sibling(ast_t* ast)
{
  return ast->sibling;
}

ast_t* ast_previous(ast_t* ast)
{
  pony_assert(ast != NULL);
  pony_assert(hasparent(ast));

  ast_t* last = NULL;
  ast_t* cur = ast->parent->child;

  while(cur != ast)
  {
    last = cur;
    cur = cur->sibling;
  }

  return last;
}

size_t ast_index(ast_t* ast)
{
  pony_assert(ast != NULL);
  pony_assert(hasparent(ast));

  ast_t* child = ast->parent->child;
  size_t idx = 0;

  while(child != ast)
  {
    child = child->sibling;
    idx++;
  }

  return idx;
}

bool ast_is_type_field_init(ast_t* ast)
{
  return (ast_id(ast) == TK_SEQ) &&
    ast_checkflag(ast, AST_FLAG_TYPE_FIELD_INIT);
}

// Whether a constructor's scope maps a name to `def` without declaring it. A
// guard narrows a type parameter of the type, and the narrowing also holds for
// the field initialisers.
static bool is_narrowed_by_constructor(ast_t* def)
{
  if(ast_id(def) != TK_TYPEPARAM)
    return false;

  ast_t* root = typeparam_root(def);
  return ast_id(ast_parent(ast_parent(root))) != TK_NEW;
}

// Search the scopes from `ast` outwards for `name`, also with another case if
// `strtab` isn't NULL. A field initialiser that was copied into a constructor
// isn't nested in it, so the names that the constructor declares are skipped.
// A name that the compiler made up does count: when an actor literal's
// initialiser consumes an outer variable, the variable is passed as a parameter
// with such a name.
//
// The program's own scope is searched only when `ast` is the program, because
// the names in it are package paths.
static ast_t* lookup_name(ast_t* ast, const char* name, strtable_t* strtab)
{
  bool in_init = false;

  do
  {
    token_id id = token_get_id(ast->t);

    if(ast->symtab != NULL)
    {
      ast_t* value = (strtab == NULL) ?
        symtab_find(ast->symtab, name, NULL) :
        symtab_find_case(ast->symtab, name, NULL, strtab);

      if((value != NULL) && (!in_init || is_name_internal_test(name) ||
        is_narrowed_by_constructor(value)))
        return value;
    }

    if(ast_is_type_field_init(ast))
      in_init = true;
    else if(id == TK_NEW)
      in_init = false;

    ast = ast->parent;
  } while((ast != NULL) && (token_get_id(ast->t) != TK_PROGRAM));

  return NULL;
}

ast_t* ast_get(ast_t* ast, const char* name)
{
  return lookup_name(ast, name, NULL);
}

ast_t* ast_get_own(ast_t* ast, const char* name)
{
  pony_assert(ast != NULL);
  return (ast->symtab != NULL) ? symtab_find(ast->symtab, name, NULL) : NULL;
}

ast_t* ast_get_case(ast_t* ast, const char* name, strtable_t* strtab)
{
  return lookup_name(ast, name, strtab);
}

void ast_mark_copied(ast_t* ast, copy_kind_t copy_kind)
{
  if(ast_copy_kind(ast) == COPY_NONE)
    ast_set_copy_kind(ast, copy_kind);
}

copy_kind_t ast_copy_kind(ast_t* ast)
{
  return token_copy_kind(ast->t);
}

void ast_set_copy_kind(ast_t* ast, copy_kind_t copy_kind)
{
  token_set_copy_kind(ast->t, copy_kind);

  for(ast_t* child = ast->child; child != NULL; child = child->sibling)
    ast_set_copy_kind(child, copy_kind);
}

bool ast_in_type_field_init(ast_t* ast)
{
  for(; ast != NULL; ast = ast->parent)
  {
    switch(token_get_id(ast->t))
    {
      case TK_NEW:
      case TK_BE:
      case TK_FUN:
        return false;

      case TK_SEQ:
        if(ast_checkflag(ast, AST_FLAG_TYPE_FIELD_INIT))
          return true;
        break;

      default: {}
    }
  }

  return false;
}

bool ast_set(ast_t* ast, const char* name, ast_t* value, sym_status_t status,
  bool allow_shadowing, strtable_t* strtab)
{
  pony_assert(ast != NULL);

  while(ast->symtab == NULL)
    ast = ast->parent;

#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif
  ast_t* find;

  if(allow_shadowing)
  {
    // Only check the local scope.
    find = symtab_find_case(ast->symtab, name, NULL, strtab);
  } else {
    // Check the local scope and all parent scopes.
    find = ast_get_case(ast, name, strtab);
  }

  // Pretend we succeeded if the mapping in the symbol table wouldn't change.
  if(find == value)
    return true;

  if(find != NULL)
    return false;

  return symtab_add(ast->symtab, name, value, status, strtab);
}

bool ast_is_within(ast_t* ast, ast_t* outer)
{
  for(; ast != NULL; ast = ast_parent(ast))
  {
    if(ast == outer)
      return true;
  }

  return false;
}

bool ast_under_method_guard(ast_t* method, ast_t* ast)
{
  if(method == NULL)
    return false;

  switch(ast_id(method))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      break;

    default:
      return false;
  }

  if(ast_id(ast_childidx(method, 5)) == TK_NONE)
    return false;

  ast_t* child = ast;
  bool in_default = false;

  for(ast_t* p = ast_parent(ast); p != NULL; child = p, p = ast_parent(p))
  {
    if(p == method)
      return (child == ast_childidx(method, 7)) ||
        ((child == ast_childidx(method, 3)) && in_default);

    if(ast_id(p) == TK_PARAM)
      in_default = (child == ast_childidx(p, 2));
  }

  return false;
}

ast_t* ast_jump_next_cleanup(ast_t* jump, ast_t* from)
{
  pony_assert((ast_id(jump) == TK_BREAK) || (ast_id(jump) == TK_CONTINUE) ||
    (ast_id(jump) == TK_RETURN));

  bool to_loop = ast_id(jump) != TK_RETURN;
  ast_t* last = from;

  for(ast_t* parent = ast_parent(from); parent != NULL;
    parent = ast_parent(parent))
  {
    switch(ast_id(parent))
    {
      case TK_REPEAT:
        if(repeat_in_unreached_cond(parent, last))
          return NULL;
        // fallthrough
      case TK_WHILE:
        // A break or continue in a loop's else clause targets the enclosing
        // loop, so it also runs the clauses between the two loops.
        if(to_loop && (ast_index(last) != 2))
          return NULL;
        break;

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
        return NULL;

      case TK_TRY:
      case TK_TRY_NO_CHECK:
        if(ast_index(last) != 2)
          return parent;
        break;

      case TK_DISPOSING_BLOCK:
        if(ast_index(last) != 1)
          return parent;
        break;

      default: {}
    }

    last = parent;
  }

  return NULL;
}

bool ast_within_scope(ast_t* outer, ast_t* inner, const char* name)
{
  pony_assert(outer != NULL);
  pony_assert(inner != NULL);

  do
  {
    if(inner->symtab != NULL)
    {
      if(symtab_find(inner->symtab, name, NULL) != NULL)
        return true;
    }

    if(inner == outer)
      break;

    inner = inner->parent;
  } while((inner != NULL) && (token_get_id(inner->t) != TK_PROGRAM));

  return false;
}

void ast_clear(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  if(ast->symtab != NULL)
  {
    symtab_free(ast->symtab);
    ast_scope(ast);
  }

  ast_t* child = ast->child;

  while(child != NULL)
  {
    ast_clear(child);
    child = child->sibling;
  }
}

void ast_clear_local(ast_t* ast)
{
  pony_assert(ast != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  if(ast->symtab != NULL)
  {
    symtab_free(ast->symtab);
    ast_scope(ast);
  }
}

ast_t* ast_add(ast_t* parent, ast_t* child)
{
  pony_assert(parent != NULL);
  pony_assert(parent != child);
  pony_assert(parent->child != child);
#ifndef PONY_NDEBUG
  pony_assert(!parent->frozen);
#endif

  if(hasparent(child))
    child = ast_dup(child);
#ifndef PONY_NDEBUG
  else
    pony_assert(!child->frozen);
#endif

  set_scope_and_parent(child, parent);
  child->sibling = parent->child;
  parent->child = child;
  return child;
}

ast_t* ast_add_sibling(ast_t* older_sibling, ast_t* new_sibling)
{
  pony_assert(older_sibling != NULL);
  pony_assert(new_sibling != NULL);
  pony_assert(older_sibling != new_sibling);
  pony_assert(hasparent(older_sibling));
#ifndef PONY_NDEBUG
  pony_assert(!older_sibling->parent->frozen);
#endif

  if(hasparent(new_sibling))
    new_sibling = ast_dup(new_sibling);
#ifndef PONY_NDEBUG
  else
    pony_assert(!new_sibling->frozen);
#endif

  pony_assert(new_sibling->sibling == NULL);

  set_scope_and_parent(new_sibling, older_sibling->parent);
  new_sibling->sibling = older_sibling->sibling;
  older_sibling->sibling = new_sibling;
  return new_sibling;
}

ast_t* ast_pop(ast_t* parent)
{
  pony_assert(parent != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!parent->frozen);
#endif

  ast_t* child = parent->child;

  if(child != NULL)
  {
    parent->child = child->sibling;
    child->sibling = NULL;
    make_orphan_leave_scope(child);
  }

  return child;
}

ast_t* ast_append(ast_t* parent, ast_t* child)
{
  pony_assert(parent != NULL);
  pony_assert(child != NULL);
  pony_assert(parent != child);
#ifndef PONY_NDEBUG
  pony_assert(!parent->frozen);
#endif

  if(hasparent(child))
    child = ast_dup(child);
#ifndef PONY_NDEBUG
  else
  pony_assert(!child->frozen);
#endif

  set_scope_and_parent(child, parent);

  if(parent->child == NULL)
  {
    parent->child = child;
    return child;
  }

  ast_t* ast = parent->child;

  while(ast->sibling != NULL)
    ast = ast->sibling;

  ast->sibling = child;
  return child;
}

ast_t* ast_list_append(ast_t* parent, ast_t** last_pointer, ast_t* new_child)
{
  pony_assert(parent != NULL);
  pony_assert(last_pointer != NULL);
  pony_assert(new_child != NULL);

  if(*last_pointer == NULL)
  {
    // This is the first child for the parent
    pony_assert(parent->child == NULL);
    *last_pointer = ast_add(parent, new_child);
  }
  else
  {
    // This is not the first child, append to list
    pony_assert(parent->child != NULL);
    pony_assert((*last_pointer)->sibling == NULL);
    *last_pointer = ast_add_sibling(*last_pointer, new_child);
  }

  return *last_pointer;
}

void ast_remove(ast_t* ast)
{
  pony_assert(ast != NULL);
  pony_assert(hasparent(ast));
#ifndef PONY_NDEBUG
  pony_assert(!ast->frozen);
#endif

  ast_t* last = ast_previous(ast);

  if(last != NULL)
  {
#ifndef PONY_NDEBUG
    pony_assert(!last->frozen);
#endif
    last->sibling = ast->sibling;
  } else {
#ifndef PONY_NDEBUG
    pony_assert(!ast->parent->frozen);
#endif
    ast->parent->child = ast->sibling;
  }

  ast->parent = NULL;
  ast->sibling = NULL;
  ast_free(ast);
}

ast_t* ast_take(ast_t* ast)
{
  ast_swap(ast, ast_from(ast, TK_NONE));
  return ast;
}

void ast_swap(ast_t* prev, ast_t* next)
{
  pony_assert(prev != NULL);
  pony_assert(prev != next);
#ifndef PONY_NDEBUG
  pony_assert(!prev->frozen);
#endif

  ast_t* parent = ast_parent(prev);
  pony_assert(parent != NULL);
#ifndef PONY_NDEBUG
  pony_assert(!parent->frozen);
#endif

  if(hasparent(next))
    next = ast_dup(next);
#ifndef PONY_NDEBUG
  else
    pony_assert(!next->frozen);
#endif

  if(ast_type(parent) == prev)
  {
    settype(parent, next, false);
  } else {
    ast_t* last = ast_previous(prev);

    if(last != NULL)
      last->sibling = next;
    else
      parent->child = next;

    next->sibling = prev->sibling;
  }

  set_scope_and_parent(next, parent);

  prev->sibling = NULL;
  make_orphan_leave_scope(prev);
}

void ast_replace(ast_t** prev, ast_t* next)
{
#ifndef PONY_NDEBUG
  pony_assert(!(*prev)->frozen);
#endif

  if(*prev == next)
    return;

  if(hasparent(next))
    next = ast_dup(next);

  if(hasparent(*prev))
  {
    ast_swap(*prev, next);
  } else if((*prev)->parent != NULL) {
    // 'next' takes the place of an unattached node, so it takes that node's
    // scope too, as ast_swap gives it for an attached one. A copy keeps the
    // scope of the node it was copied from, which its owner can free.
    set_scope_no_parent(next, (*prev)->parent);
  }

  ast_free(*prev);
  *prev = next;
}

void ast_reorder_children(ast_t* ast, const size_t* new_order,
  ast_t** shuffle_space)
{
  pony_assert(ast != NULL);
  pony_assert(new_order != NULL);
  pony_assert(shuffle_space != NULL);

  size_t count = ast_childcount(ast);

  for(size_t i = 0; i < count; i++)
    shuffle_space[i] = ast_pop(ast);

  for(size_t i = 0; i < count; i++)
  {
    size_t index = new_order[i];
    pony_assert(index < count);
    ast_t* t = shuffle_space[index];
    pony_assert(t != NULL);
    ast_append(ast, t);
    shuffle_space[index] = NULL;
  }
}

void ast_free(ast_t* ast)
{
  if(ast == NULL)
    return;

  pony_assert((ast_id(ast) != TK_TUPLETYPE) || (ast_data(ast) == NULL));

#ifndef PONY_NDEBUG
  ast->frozen = false;
#endif

  ast_t* child = ast->child;
  ast_t* next;

  while(child != NULL)
  {
    next = child->sibling;
    ast_free(child);
    child = next;
  }

  ast_settype(ast, NULL);
  ast_setannotation(ast, NULL);

  switch(token_get_id(ast->t))
  {
    case TK_PROGRAM:
      program_free((program_t*)ast->data);
      break;

    case TK_MODULE:
      module_free((module_t*)ast->data);
      break;

    case TK_FILE:
      source_close((source_t*)ast->data);
      break;

    default:
      break;
  }

  token_free(ast->t);
  symtab_free(ast->symtab);
  POOL_FREE(ast_t, ast);
}

void ast_free_unattached(ast_t* ast)
{
  if((ast != NULL) && !hasparent(ast))
    ast_free(ast);
}

bool ast_is_frozen(ast_t* ast)
{
  pony_assert(ast != NULL);

#ifndef PONY_NDEBUG
  return ast->frozen;
#else
  (void)ast;
  return false;
#endif
}

void ast_freeze(ast_t* ast)
{
  (void)ast;
#ifndef PONY_NDEBUG
  if((ast == NULL) || ast->frozen)
    return;

  ast->frozen = true;
  token_freeze(ast->t);

  for(ast_t* child = ast->child; child != NULL; child = ast_sibling(child))
    ast_freeze(child);

  ast_freeze(ast->annotation_type);
#endif
}

void ast_print(ast_t* ast, size_t width)
{
  ast_fprint(stdout, ast, width);
}

void ast_printverbose(ast_t* ast)
{
  ast_fprintverbose(stdout, ast);
}

void ast_fprint(FILE* fp, ast_t* ast, size_t width)
{
  if(ast == NULL)
    return;

  print(fp, ast, 0, NOT_SPECIAL, width);
}

void ast_fprintverbose(FILE* fp, ast_t* ast)
{
  if(ast == NULL)
    return;

  print_verbose(fp, ast, 0, NOT_SPECIAL);
}

static void print_type(printbuf_t* buffer, ast_t* type, bool print_cap);

static void print_typeexpr(printbuf_t* buffer, ast_t* type, const char* sep,
  bool print_cap)
{
  printbuf(buffer, "(");

  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);
    print_type(buffer, child, print_cap);

    if(next != NULL)
      printbuf(buffer, "%s", sep);

    child = next;
  }

  printbuf(buffer, ")");
}

// Print the type arguments for `def`, which can be NULL, without the one for an
// enclosing `this`. The compiler added that one, and the source doesn't have it.
static void print_typeargs(printbuf_t* buffer, ast_t* def, ast_t* typeargs)
{
  ast_t* typeparam = NULL;

  if((def != NULL) && (ast_id(ast_childidx(def, 1)) == TK_TYPEPARAMS))
    typeparam = ast_child(ast_childidx(def, 1));

  const char* sep = "[";

  for(ast_t* arg = ast_child(typeargs); arg != NULL; arg = ast_sibling(arg))
  {
    if((typeparam == NULL) || !ast_is_enclosing_this_param(typeparam))
    {
      printbuf(buffer, "%s", sep);
      print_type(buffer, arg, true);
      sep = ", ";
    }

    if(typeparam != NULL)
      typeparam = ast_sibling(typeparam);
  }

  if(*sep == ',')
    printbuf(buffer, "]");
}

// The argument in `typeargs` for the type parameter of `def` that has the
// display name `name`, or NULL.
static ast_t* enclosing_this_arg(ast_t* def, ast_t* typeargs, const char* name)
{
  ast_t* typeparam = ast_child(ast_childidx(def, 1));
  ast_t* arg = ast_child(typeargs);

  while((typeparam != NULL) && (arg != NULL))
  {
    if(ast_is_enclosing_this_param(typeparam) &&
      (strcmp(ast_nice_name(ast_child(typeparam)), name) == 0))
      return arg;

    typeparam = ast_sibling(typeparam);
    arg = ast_sibling(arg);
  }

  return NULL;
}

// Print what an enclosing `this` is, with the `->` after it. `arg` is the type
// argument for it, a String seen through that `this`. Returns false without
// printing if `arg` is something else.
static bool print_enclosing_this(printbuf_t* buffer, ast_t* arg)
{
  if(ast_id(arg) == TK_NOMINAL)
  {
    printbuf(buffer, "%s->", cap_print(type_cap(arg)));
    return true;
  }

  if(ast_id(arg) != TK_ARROW)
    return false;

  for(ast_t* view = arg; ast_id(view) == TK_ARROW; view = ast_childidx(view, 1))
  {
    ast_t* part = ast_child(view);
    bool group = ast_id(part) == TK_ARROW;
    printbuf(buffer, group ? "(" : "");
    print_type(buffer, part, true);
    printbuf(buffer, group ? ")->" : "->");
  }

  return true;
}

// Print the name of a type. The name of a lambda type or a literal's type is
// its source text, which can view types through an enclosing `this`. Where the
// receiver is known, print its capability instead of that `this`. Otherwise two
// types could have the same text.
static void print_type_name(printbuf_t* buffer, ast_t* def, ast_t* id,
  ast_t* typeargs)
{
  static const char* const names[] = {"outer this", "this"};
  const char* text = ast_nice_name(id);

  if((def == NULL) || (ast_id(ast_childidx(def, 1)) != TK_TYPEPARAMS))
  {
    printbuf(buffer, "%s", text);
    return;
  }

  const char* start = text;

  while(*text != '\0')
  {
    bool in_word = (text != start) &&
      (isalnum((unsigned char)text[-1]) || (text[-1] == '_'));
    size_t skip = 0;

    for(size_t i = 0; !in_word && (skip == 0) && (i < 2); i++)
    {
      size_t len = strlen(names[i]);

      if((strncmp(text, names[i], len) != 0) ||
        (strncmp(text + len, "->", 2) != 0))
        continue;

      ast_t* arg = enclosing_this_arg(def, typeargs, names[i]);
      skip = len + 2;

      if((arg == NULL) || !print_enclosing_this(buffer, arg))
        printbuf(buffer, "%s->", names[i]);
    }

    if(skip == 0)
    {
      printbuf(buffer, "%c", *text);
      skip = 1;
    }

    text += skip;
  }
}

static void print_typeparams(printbuf_t* buffer, ast_t* typeparams)
{
  const char* sep = "[";

  for(ast_t* p = ast_child(typeparams); p != NULL; p = ast_sibling(p))
  {
    AST_GET_CHILDREN(p, id, constraint, default_type);
    printbuf(buffer, "%s%s", sep, ast_nice_name(id));
    sep = ", ";

    // A type parameter without a constraint gets itself as the constraint in
    // the sugar pass.
    bool written = ast_id(constraint) != TK_NONE;

    if(ast_id(constraint) == TK_NOMINAL)
    {
      AST_GET_CHILDREN(constraint, package, name);
      written = (ast_id(package) != TK_NONE) ||
        (ast_name(name) != ast_name(id));
    } else if(ast_id(constraint) == TK_TYPEPARAMREF) {
      written = ast_name(ast_child(constraint)) != ast_name(id);
    }

    if(written)
    {
      printbuf(buffer, ": ");
      print_type(buffer, constraint, true);
    }

    if(ast_id(default_type) != TK_NONE)
    {
      printbuf(buffer, " = ");
      print_type(buffer, default_type, true);
    }
  }

  printbuf(buffer, "]");
}

// Print the part of a lambda type or of a lambda's type that is in braces.
static void print_lambda_signature(printbuf_t* buffer, bool bare,
  ast_t* apply_cap, ast_t* name, ast_t* typeparams, ast_t* params,
  ast_t* result, ast_t* partial)
{
  bool print_apply_cap = !bare && (ast_id(apply_cap) != TK_NONE);
  printbuf(buffer, bare ? "@{" : "{");

  if(print_apply_cap)
    print_type(buffer, apply_cap, true);

  if((ast_id(name) == TK_ID) && (strcmp(ast_name(name), "apply") != 0))
    printbuf(buffer, "%s%s", print_apply_cap ? " " : "", ast_name(name));

  if(ast_id(typeparams) != TK_NONE)
    print_typeparams(buffer, typeparams);

  printbuf(buffer, "(");

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    print_type(buffer, ast_id(p) == TK_PARAM ? ast_childidx(p, 1) : p, true);

    if(ast_sibling(p) != NULL)
      printbuf(buffer, ", ");
  }

  printbuf(buffer, ")");

  if(ast_id(result) != TK_NONE)
  {
    printbuf(buffer, ": ");
    print_type(buffer, result, true);
  }

  if(ast_id(partial) != TK_NONE)
    printbuf(buffer, " ?");

  printbuf(buffer, "}");
}

static void print_lambdatype(printbuf_t* buffer, ast_t* type, bool print_cap)
{
  AST_GET_CHILDREN(type, apply_cap, name, typeparams, params, result, partial,
    cap, eph);

  print_lambda_signature(buffer, ast_id(type) == TK_BARELAMBDATYPE, apply_cap,
    name, typeparams, params, result, partial);

  if(print_cap)
  {
    if(ast_id(cap) != TK_NONE)
      printbuf(buffer, " %s", token_print(cap->t));

    if(ast_id(eph) != TK_NONE)
      printbuf(buffer, "%s", token_print(eph->t));
  }
}

static void print_type(printbuf_t* buffer, ast_t* type, bool print_cap)
{
  switch(ast_id(type))
  {
    case TK_LAMBDATYPE:
    case TK_BARELAMBDATYPE:
      print_lambdatype(buffer, type, print_cap);
      break;

    case TK_NOMINAL:
    {
      AST_GET_CHILDREN(type, module, id, typeargs);
      ast_t* origpkg = ast_childidx(type, 5);
      token_id cap = type_cap(type);
      token_id eph = type_eph(type);

      if(is_bare_cap_set(type))
      {
        // A narrowed one can have a single capability, which isn't a type.
        printbuf(buffer, "%s%s%s", is_cap_set(cap) ? "" : "any ",
          cap_print(cap), (eph != TK_NONE) ? cap_print(eph) : "");
        break;
      }

      if(origpkg != NULL && ast_id(origpkg) != TK_NONE)
        printbuf(buffer, "%s.", ast_name(origpkg));

      ast_t* def = (ast_t*)ast_data(type);
      if(def != NULL)
        id = ast_child(def);

      print_type_name(buffer, def, id, typeargs);

      if(ast_id(typeargs) != TK_NONE)
        print_typeargs(buffer, def, typeargs);

      if(print_cap)
      {
        if(cap != TK_NONE)
          printbuf(buffer, " %s", cap_print(cap));

        if(eph != TK_NONE)
          printbuf(buffer, "%s", cap_print(eph));
      }

      break;
    }

    case TK_UNIONTYPE:
      print_typeexpr(buffer, type, " | ", print_cap);
      break;

    case TK_ISECTTYPE:
      print_typeexpr(buffer, type, " & ", print_cap);
      break;

    case TK_TUPLETYPE:
      print_typeexpr(buffer, type, ", ", print_cap);
      break;

    case TK_TYPEPARAMREF:
    {
      ast_t* id = ast_child(type);
      token_id cap = type_cap(type);
      token_id eph = type_eph(type);

      if((cap == TK_NONE) && !cap_series_empty(type))
        cap_series_written_result(type, &cap, &eph);

      printbuf(buffer, "%s", ast_nice_name(id));

      // For the user, the parameter that stands for an enclosing `this` is that
      // `this`.
      if(print_cap && !ast_is_enclosing_this(type))
      {
        // With recorded modifiers, print what they apply to, as in A #send* !.
        // For the `!` of an A that is an iso^, that's A iso^ !.
        if(type_modifier_text(type, 0) != NULL)
        {
          printbuf(buffer, " %s%s", cap_print(type_start_cap(type)),
            cap_print(type_start_eph(type)));
        } else {
          if(cap != TK_NONE)
            printbuf(buffer, " %s", cap_print(cap));

          if(eph != TK_NONE)
            printbuf(buffer, " %s", cap_print(eph));
        }

        const char* text;

        for(size_t i = 0; (text = type_modifier_text(type, i)) != NULL; i++)
          printbuf(buffer, " %s", text);
      }

      break;
    }

    case TK_TYPEALIASREF:
    {
      AST_GET_CHILDREN(type, id, typeargs, cap, ephemeral);

      ast_t* def = (ast_t*)ast_data(type);
      if(def != NULL)
        id = ast_child(def);

      printbuf(buffer, "%s", ast_nice_name(id));

      if(ast_id(typeargs) != TK_NONE)
        print_typeargs(buffer, def, typeargs);

      if(print_cap)
      {
        if(ast_id(cap) != TK_NONE)
          printbuf(buffer, " %s", token_print(cap->t));

        if(ast_id(ephemeral) != TK_NONE)
          printbuf(buffer, "%s", token_print(ephemeral->t));
      }

      break;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      // A `!` or `^` on the whole arrow prints outside parentheses around it,
      // one pair for each: ((L->R)!)^. TypeRenderer._arrow in pony-doc and
      // _TypeFormatter._with_modifiers in pony-lsp use the same layout, so that
      // their types read like the ones in compiler errors.
      for(size_t i = 0; type_modifier_text(type, i) != NULL; i++)
        printbuf(buffer, "(");

      if(ast_id(left) == TK_ARROW)
      {
        printbuf(buffer, "(");
        print_type(buffer, left, print_cap);
        printbuf(buffer, ")");
      } else {
        print_type(buffer, left, print_cap);
      }
      printbuf(buffer, "->");
      print_type(buffer, right, print_cap);

      const char* text;

      for(size_t i = 0; (text = type_modifier_text(type, i)) != NULL; i++)
      {
        bool symbol = (*text == '!') || (*text == '^');
        printbuf(buffer, symbol ? ")%s" : ") %s", text);
      }

      break;
    }

    case TK_THISTYPE:
      printbuf(buffer, "this");
      break;

    case TK_DISPATCHTHIS:
      printbuf(buffer, "this(");
      print_type(buffer, ast_child(type), print_cap);
      printbuf(buffer, ")");
      break;

    case TK_DISPATCHTHIS_KEPT:
      printbuf(buffer, "this(.> ");
      print_type(buffer, ast_child(type), print_cap);
      printbuf(buffer, ")");
      break;

    case TK_DONTCARETYPE:
      printbuf(buffer, "_");
      break;

    case TK_BOOL_TRUE:
      printbuf(buffer, "true");
      break;

    case TK_BOOL_FALSE:
      printbuf(buffer, "false");
      break;

    case TK_FUNTYPE:
      printbuf(buffer, "function");
      break;

    case TK_INFERTYPE:
      printbuf(buffer, "to_infer");
      break;

    case TK_ERRORTYPE:
      printbuf(buffer, "<type error>");
      break;

    case TK_NONE:
      break;

    case TK_ISO:
    case TK_TRN:
      printbuf(buffer, "%s", token_print(type->t));
      if(ast_bare_cap_eph(type) == TK_EPHEMERAL)
        printbuf(buffer, "^");
      break;

    default:
      printbuf(buffer, "%s", token_print(type->t));
  }
}

const char* ast_print_lambda(ast_t* lambda, strtable_t* strtab)
{
  AST_GET_CHILDREN(lambda, apply_cap, name, typeparams, params, captures,
    result, partial);

  printbuf_t* buffer = printbuf_new();
  print_lambda_signature(buffer, ast_id(lambda) == TK_BARELAMBDA, apply_cap,
    name, typeparams, params, result, partial);

  const char* s = stringtab(strtab, buffer->m);
  printbuf_free(buffer);

  return s;
}

void ast_print_type_to(printbuf_t* buffer, ast_t* type)
{
  print_type(buffer, type, true);
}

const char* ast_print_type(ast_t* type, strtable_t* strtab)
{
  printbuf_t* buffer = printbuf_new();
  print_type(buffer, type, true);

  const char* s = stringtab(strtab, buffer->m);
  printbuf_free(buffer);

  return s;
}

const char* ast_print_type_no_cap(ast_t* type, strtable_t* strtab)
{
  printbuf_t* buffer = printbuf_new();
  print_type(buffer, type, false);

  const char* s = stringtab(strtab, buffer->m);
  printbuf_free(buffer);

  return s;
}

void ast_error(errors_t* errors, ast_t* ast, const char* fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  errorv_in_copy(errors, token_copy_kind(ast->t), token_source(ast->t),
    token_line_number(ast->t), token_line_position(ast->t), fmt, ap);
  va_end(ap);
}

void ast_error_continue(errors_t* errors, ast_t* ast, const char* fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  errorv_continue_in_copy(errors, token_copy_kind(ast->t), token_source(ast->t),
    token_line_number(ast->t), token_line_position(ast->t), fmt, ap);
  va_end(ap);
}

void ast_error_frame(errorframe_t* frame, ast_t* ast, const char* fmt, ...)
{
  pony_assert(frame != NULL);
  pony_assert(ast != NULL);
  pony_assert(fmt != NULL);

  va_list ap;
  va_start(ap, fmt);
  errorframev_in_copy(frame, token_copy_kind(ast->t), token_source(ast->t),
    token_line_number(ast->t), token_line_position(ast->t), fmt, ap);
  va_end(ap);
}

void ast_get_children(ast_t* parent, size_t child_count,
  ast_t*** out_children)
{
  pony_assert(parent != NULL);
  pony_assert(child_count > 0);
  pony_assert(out_children != NULL);

  ast_t* p = parent->child;

  for(size_t i = 0; i < child_count; i++)
  {
    pony_assert(p != NULL);

    if(out_children[i] != NULL)
      *(out_children[i]) = p;

    p = p->sibling;
  }
}

void ast_extract_children(ast_t* parent, size_t child_count,
  ast_t*** out_children)
{
  pony_assert(parent != NULL);
  pony_assert(child_count > 0);
  pony_assert(out_children != NULL);

  ast_t* p = parent->child;
  ast_t* last_remaining_sibling = NULL;

  for(size_t i = 0; i < child_count; i++)
  {
    pony_assert(p != NULL);
    ast_t* next = p->sibling;

    if(out_children[i] != NULL)
    {
      if(last_remaining_sibling != NULL)
        last_remaining_sibling->sibling = p->sibling;
      else
        parent->child = p->sibling;

      make_orphan_leave_scope(p);
      p->sibling = NULL;
      *(out_children[i]) = p;
    }
    else
    {
      last_remaining_sibling = p;
    }

    p = next;
  }
}
