#include "subtype_cache.h"
#include "../ast/ast.h"
#include "../ast/token.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include "cap.h"
#include "viewpoint.h"
#include <limits.h>
#include <string.h>


// Inline-storage size for an entry's structural fingerprint.
// Fingerprints exceeding this length spill to a pool-allocated heap
// buffer (see entry_free / entry_fp); both inline and heap entries
// compare and free correctly. 32 bytes keeps the entry struct at
// exactly 64 bytes (one cache line on a 64-bit target); larger
// sizes push it to a second line. The fraction of entries that fit
// inline versus spill varies by workload; this is a sizing knob,
// not a correctness boundary.
#define FP_INLINE_SIZE 32

// Initial capacity of the thread-local fingerprint scratch buffer
// used for lookup keys. Grown on demand via realloc; never shrunk
// within a thread's lifetime. The starting size is chosen large
// enough that most lookup queries don't realloc; deeper nests pay
// one or more reallocs as the buffer grows.
#define FP_SCRATCH_INITIAL 128


typedef struct subtype_cache_entry_t
{
  size_t hash;
  size_t fp_len;
  uint8_t fp_inline[FP_INLINE_SIZE];
  uint8_t* fp_heap;       // NULL when fingerprint fits in fp_inline
  bool result;
  bool sound;             // recorded with sound_refutation active
  uint8_t kind;           // subtype_cache_kind_t or KEPT_*, narrowed for size
} subtype_cache_entry_t;


static size_t entry_hash(subtype_cache_entry_t* e)
{
  return e->hash;
}


static const uint8_t* entry_fp(subtype_cache_entry_t* e)
{
  return (e->fp_heap != NULL) ? e->fp_heap : e->fp_inline;
}


static bool entry_cmp(subtype_cache_entry_t* a, subtype_cache_entry_t* b)
{
  if(a->hash != b->hash)
    return false;
  if(a->fp_len != b->fp_len)
    return false;
  return memcmp(entry_fp(a), entry_fp(b), a->fp_len) == 0;
}


static void entry_free(subtype_cache_entry_t* e)
{
  if(e->fp_heap != NULL)
    ponyint_pool_free_size(e->fp_len, e->fp_heap);
  POOL_FREE(subtype_cache_entry_t, e);
}


DECLARE_HASHMAP(subtype_cache_map, subtype_cache_map_t,
  subtype_cache_entry_t);
DEFINE_HASHMAP(subtype_cache_map, subtype_cache_map_t,
  subtype_cache_entry_t, entry_hash, entry_cmp, entry_free);


// One cache + accumulator + scratch buffer per thread. The cache lives
// for the thread's lifetime; subtype_cache_clear destroys and re-creates
// the hashmap with the same initial-capacity parameter (16) used at
// first-touch initialization. The hashmap doubles and rounds up to a
// power of two internally, so the bucket array is sized to keep room
// for that many elements without resizing — see ponyint_hashmap_init.
// The scratch buffer's heap allocation persists across clears: it is
// independent of the hashmap and is reset to length 0 only at the
// start of each fingerprint build, not by clear.
static __pony_thread_local subtype_cache_map_t cache;
static __pony_thread_local bool cache_initialized;

// See subtype_kept_start.
static __pony_thread_local subtype_cache_map_t kept;
static __pony_thread_local bool kept_active;
static __pony_thread_local size_t kept_min_parts;

// One bit for each hash of the two definitions of a kept answer (see
// subtype_kept_has_defs).
#define KEPT_DEFS_BITS 65536
static __pony_thread_local uint64_t kept_defs[KEPT_DEFS_BITS / 64];

static __pony_thread_local int min_match_idx = INT_MAX;
static __pony_thread_local bool subtree_poisoned = false;

// Scratch fingerprint buffer used to build lookup keys without
// allocating a heap entry on every call. Grows monotonically.
static __pony_thread_local uint8_t* fp_scratch;
static __pony_thread_local size_t fp_scratch_cap;
static __pony_thread_local size_t fp_scratch_len;


static void scratch_reset(void)
{
  fp_scratch_len = 0;
}


static void scratch_grow(size_t needed)
{
  size_t new_cap = (fp_scratch_cap == 0) ? FP_SCRATCH_INITIAL : fp_scratch_cap;
  while(new_cap < needed)
    new_cap *= 2;

  fp_scratch = (uint8_t*)ponyint_pool_realloc_size(fp_scratch_cap, new_cap,
    fp_scratch);
  fp_scratch_cap = new_cap;
}


static void scratch_append(const void* src, size_t n)
{
  size_t needed = fp_scratch_len + n;
  if(needed > fp_scratch_cap)
    scratch_grow(needed);
  memcpy(fp_scratch + fp_scratch_len, src, n);
  fp_scratch_len = needed;
}


static void scratch_append_u32(uint32_t v)
{
  scratch_append(&v, sizeof(v));
}


static void scratch_append_ptr(const void* p)
{
  uintptr_t v = (uintptr_t)p;
  scratch_append(&v, sizeof(v));
}


static void scratch_append_u8(uint8_t v)
{
  scratch_append(&v, sizeof(v));
}


// Walk a type AST and append its structural fingerprint to the scratch
// buffer. The fingerprint must distinguish any two ASTs whose subtype
// answer differs.
//
// Why structural and not pointer-keyed. typealias_unfold returns fresh
// ASTs via reify -> ast_dup. Two unfolds of the same alias produce
// structurally-identical ASTs at different pointers, and the unfolded
// AST is freed (ast_free_unattached) before the top-level call exits.
// A pointer-keyed cache would miss every cross-unfold query (exactly
// the case the SCC descent generates) and dangle for any cached
// unfolded operand.
//
// Encoding:
//   - Every node: ast_id as uint32_t.
//   - Type-ref nodes (TK_NOMINAL, TK_TYPEALIASREF, TK_TYPEPARAMREF):
//     additionally append def-pointer + cap id + eph id, and for a
//     TK_TYPEPARAMREF whether type_is_instance is true. Cap and eph
//     are required because is_x_sub_x's answer depends on them — two
//     queries that differ only by cap can have different answers
//     (is_typeparam_sub_typeparam routes through is_sub_cap_and_eph;
//     typealias_unfold applies cap to the unfolded body). The
//     assumption stack compares capabilities the same way (type_assume.c,
//     type_assume_same), so a cycle closes only on an assumption that
//     answers the query; keep the two in step.
//   - Compound nodes (UNION/ISECT/TUPLE): append child count, recurse
//     into each child. The count makes (A, B) and (A, B, C) hash
//     differently without a sentinel byte.
//   - TK_ARROW: append what viewpoint_arrow_marks_fingerprint gives, which
//     includes the view context, then recurse LHS then RHS.
//   - TK_ISO / TK_TRN (bare cap nodes under TK_ARROW): append
//     ast_bare_cap_eph(node) so `iso` and `iso^` (and `trn` and `trn^`) stay
//     distinct.
//   - TK_THISTYPE: append a byte for AST_FLAG_ENCLOSING_THIS so own and
//     enclosing `this` bindings stay distinct.
//   - TK_DISPATCHTHIS / TK_DISPATCHTHIS_KEPT: token id plus recurse into the
//     receiver child.
//   - All other nodes (other cap leaves, TK_DONTCARETYPE, TK_FUNTYPE,
//     TK_INFERTYPE, TK_ERRORTYPE, TK_NONE, etc.): id only. None of
//     these nodes have subtype-relevant children, so the token id alone
//     identifies them.
//   - NULL nodes: a dedicated tag value (FP_NULL) so a missing
//     subtree never hashes the same as TK_NONE or any other token.
//
// Equality. The 64-bit hash gives ~10^-15 collision probability at
// cache sizes in the thousands, but to eliminate even rare false
// positives the cache stores a copy of the fingerprint sequence and
// compares it byte-for-byte before reporting a hit (see entry_cmp).
static void fingerprint_node(ast_t* node)
{
  // Sentinel for NULL — kept distinct from token_id values by using
  // a high bit no real token sets. token_id is an enum compiled as int
  // with values well below 0x80000000.
  static const uint32_t FP_NULL = 0xFFFFFFFFu;

  if(node == NULL)
  {
    scratch_append_u32(FP_NULL);
    return;
  }

  token_id id = ast_id(node);
  scratch_append_u32((uint32_t)id);

  // Constructability of a type parameter in an alias-written lambda type
  // depends on these two flags on the alias's type arguments.
  uint32_t flags =
    (ast_checkflag(node, AST_FLAG_NOT_CONSTRUCTABLE) ? 1u : 0u) |
    ((ast_can_carry_written_as_union(id) &&
      ast_checkflag(node, AST_FLAG_WRITTEN_AS_UNION)) ? 2u : 0u);
  scratch_append_u32(flags);

  switch(id)
  {
    case TK_NOMINAL:
    {
      // Subtype results for a concrete type depend only on its capability after
      // its recorded changes, not on how it got there.
      scratch_append_ptr(ast_data(node));
      scratch_append_u32((uint32_t)type_cap(node));
      scratch_append_u32((uint32_t)type_eph(node));

      // Type arguments live as children of the typeargs sub-node at
      // index 2; that sub-node is TK_TYPEARGS when present and
      // TK_NONE when absent. ast_child of TK_NONE is NULL, yielding
      // count 0 — same as an empty typeargs list, which matches the
      // semantics.
      ast_t* typeargs = ast_childidx(node, 2);
      ast_t* arg = ast_child(typeargs);
      uint32_t count = 0;
      for(ast_t* c = arg; c != NULL; c = ast_sibling(c))
        count++;
      scratch_append_u32(count);

      while(arg != NULL)
      {
        fingerprint_node(arg);
        arg = ast_sibling(arg);
      }
      return;
    }

    case TK_TYPEALIASREF:
    {
      scratch_append_ptr(ast_data(node));
      scratch_append_u32((uint32_t)type_start_cap(node));
      scratch_append_u32((uint32_t)type_eph(node));

      ast_t* typeargs = ast_childidx(node, 1);
      ast_t* arg = ast_child(typeargs);
      uint32_t count = 0;
      for(ast_t* c = arg; c != NULL; c = ast_sibling(c))
        count++;
      scratch_append_u32(count);

      while(arg != NULL)
      {
        scratch_append_u32(
          ast_checkflag(arg, AST_FLAG_DEFAULT_TYPEARG) ? 1u : 0u);
        fingerprint_node(arg);
        arg = ast_sibling(arg);
      }
      return;
    }

    case TK_TYPEPARAMREF:
    {
      // Subtype results for a type parameter depend on where it starts and on
      // each recorded change, because a type argument replaces the start. If
      // type_is_instance is true, a `!` adds a change, and otherwise it
      // doesn't. So the two can have different bounds.
      scratch_append_ptr(ast_data(node));
      scratch_append_u32((uint32_t)type_is_instance(node));
      scratch_append_u32((uint32_t)type_starts_with_pending_capset(node));
      scratch_append_u32((uint32_t)type_start_cap(node));
      scratch_append_u32((uint32_t)type_eph(node));
      cap_series_fingerprint(node, scratch_append_u32);
      return;
    }

    case TK_ISECTTYPE:
    {
      uint32_t flags =
        (ast_checkflag(node, AST_FLAG_MODIFIED_SUBJECT) ? 1u : 0u) |
        (ast_checkflag(node, AST_FLAG_ALIASED_SUBJECT) ? 2u : 0u);
      scratch_append_u32(flags);
      ast_t* child = ast_child(node);
      uint32_t count = 0;
      for(ast_t* c = child; c != NULL; c = ast_sibling(c))
        count++;
      scratch_append_u32(count);

      while(child != NULL)
      {
        fingerprint_node(child);
        child = ast_sibling(child);
      }
      return;
    }

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(node);
      uint32_t count = 0;
      for(ast_t* c = child; c != NULL; c = ast_sibling(c))
        count++;
      scratch_append_u32(count);

      while(child != NULL)
      {
        fingerprint_node(child);
        child = ast_sibling(child);
      }
      return;
    }

    case TK_ARROW:
    {
      viewpoint_arrow_marks_fingerprint(node, scratch_append_u32,
        fingerprint_node);
      ast_t* lhs = ast_child(node);
      ast_t* rhs = ast_sibling(lhs);
      fingerprint_node(lhs);
      fingerprint_node(rhs);
      return;
    }

    case TK_ISO:
    case TK_TRN:
      scratch_append_u32((uint32_t)ast_bare_cap_eph(node));
      return;

    case TK_THISTYPE:
      scratch_append_u8(ast_checkflag(node, AST_FLAG_ENCLOSING_THIS) ? 1 : 0);
      return;

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      fingerprint_node(ast_child(node));
      return;

    default:
      // Leaves with no further structure relevant to the subtype
      // answer: other cap leaves under TK_ARROW, TK_DONTCARETYPE,
      // TK_FUNTYPE, TK_INFERTYPE, TK_ERRORTYPE, the implicit TK_NONE
      // used as a sentinel for missing optional children. The id alone
      // distinguishes them.
      return;
  }
}


// Build the fingerprint for (sub, super, mode) into the scratch
// buffer and return its hash. The caller may then build a temp entry
// pointing at the scratch buffer (for lookup) or copy it into a
// permanent entry (for insert).
static size_t build_fingerprint(ast_t* sub, ast_t* super, uint8_t mode)
{
  scratch_reset();
  fingerprint_node(sub);
  fingerprint_node(super);
  scratch_append_u8(mode);
  return ponyint_hash_block(fp_scratch, fp_scratch_len);
}


// Populate a stack-local entry from the current scratch buffer for use
// as a lookup key. The entry's fp storage points at the inline buffer
// when the fingerprint fits, otherwise temporarily borrows the heap
// scratch buffer (caller must not call any function that mutates the
// scratch buffer while the key is in use).
static void make_key(subtype_cache_entry_t* key, size_t hash)
{
  key->hash = hash;
  key->fp_len = fp_scratch_len;
  key->fp_heap = NULL;

  if(fp_scratch_len <= FP_INLINE_SIZE)
  {
    memcpy(key->fp_inline, fp_scratch, fp_scratch_len);
  }
  else
  {
    // Borrow the scratch buffer. The lookup completes before any other
    // scratch use, and we never insert directly from a key — insert
    // copies again from the scratch buffer.
    key->fp_heap = fp_scratch;
  }
}


static void ensure_initialized(void)
{
  if(!cache_initialized)
  {
    subtype_cache_map_init(&cache, 16);
    cache_initialized = true;
  }
}


void subtype_cache_clear(void)
{
  // Reset accumulator and poison flag unconditionally: even when the
  // cache hasn't been initialized on this thread, a prior top-level
  // call may have left them in a non-default state. is_part_sub_part's
  // save/restore at frame entry already isolates each top-level call
  // from the previous one in normal flow; this is the defensive
  // backstop.
  min_match_idx = INT_MAX;
  subtree_poisoned = false;

  if(!cache_initialized)
    return;

  if(subtype_cache_map_size(&cache) == 0)
    return;

  // Iterate-and-free everything, then reset to an empty hashmap. We
  // call destroy/init rather than removeindex per slot because that
  // path is documented for the hashmap and avoids walking the bitmap
  // here.
  subtype_cache_map_destroy(&cache);
  subtype_cache_map_init(&cache, 16);
}


subtype_cache_saved_t subtype_cache_swap(void)
{
  subtype_cache_saved_t saved = { NULL, min_match_idx, subtree_poisoned };
  min_match_idx = INT_MAX;
  subtree_poisoned = false;

  if(cache_initialized && (subtype_cache_map_size(&cache) > 0))
  {
    subtype_cache_map_t* copy = POOL_ALLOC(subtype_cache_map_t);
    *copy = cache;
    memset(&cache, 0, sizeof(cache));
    cache_initialized = false;
    saved.map = copy;
  }

  return saved;
}


void subtype_cache_restore(subtype_cache_saved_t saved)
{
  if(saved.map != NULL)
  {
    if(cache_initialized)
      subtype_cache_map_destroy(&cache);

    subtype_cache_map_t* copy = (subtype_cache_map_t*)saved.map;
    cache = *copy;
    cache_initialized = true;
    POOL_FREE(subtype_cache_map_t, copy);
  } else {
    subtype_cache_clear();
  }

  min_match_idx = saved.min_match_idx;
  subtree_poisoned = saved.subtree_poisoned;
}


bool subtype_cache_lookup(ast_t* sub, ast_t* super, uint8_t mode,
  subtype_cache_value_t* out)
{
  ensure_initialized();

  size_t hash = build_fingerprint(sub, super, mode);

  subtype_cache_entry_t key;
  make_key(&key, hash);

  size_t index = HASHMAP_UNKNOWN;
  subtype_cache_entry_t* hit = subtype_cache_map_get(&cache, &key, &index);
  if(hit == NULL)
    return false;

  out->result = hit->result;
  out->sound = hit->sound;
  out->kind = (subtype_cache_kind_t)hit->kind;
  return true;
}


// Why a kept answer isn't a definite one.
#define KEPT_DEFINITE 0x0
#define KEPT_EXPANSIVE 0x1
#define KEPT_OTHER 0x2
#define KEPT_REFUTATION 0x4


// Adds an entry with the fingerprint that is in the scratch buffer.
static void put_entry(subtype_cache_map_t* map, size_t hash, bool result,
  bool sound, uint8_t kind, bool preserve_displaced_kind)
{
  subtype_cache_entry_t* entry = POOL_ALLOC(subtype_cache_entry_t);
  entry->hash = hash;
  entry->fp_len = fp_scratch_len;
  entry->result = result;
  entry->sound = sound;
  entry->kind = kind;

  if(fp_scratch_len <= FP_INLINE_SIZE)
  {
    memcpy(entry->fp_inline, fp_scratch, fp_scratch_len);
    entry->fp_heap = NULL;
  }
  else
  {
    entry->fp_heap = (uint8_t*)ponyint_pool_alloc_size(fp_scratch_len);
    memcpy(entry->fp_heap, fp_scratch, fp_scratch_len);
  }

  // _put returns the displaced entry (if a same-key entry already
  // existed) so we can free it. The hashmap's free_fn is not called
  // on _put displacement.
  subtype_cache_entry_t* displaced = subtype_cache_map_put(map, entry);
  if(displaced != NULL)
  {
    if(!result && !sound && !displaced->result && displaced->sound)
    {
      if(displaced->kind == kind)
      {
        entry->sound = true;
      }
      else if(preserve_displaced_kind)
      {
        entry->sound = true;
        entry->kind = displaced->kind;
      }
    }

    entry_free(displaced);
  }
}


void subtype_cache_insert(ast_t* sub, ast_t* super, uint8_t mode,
  bool result, bool sound, subtype_cache_kind_t kind)
{
  ensure_initialized();

  size_t hash = build_fingerprint(sub, super, mode);
  put_entry(&cache, hash, result, sound, (uint8_t)kind, false);
}


int subtype_cache_min_match_idx_get(void)
{
  return min_match_idx;
}


void subtype_cache_min_match_idx_set(int v)
{
  min_match_idx = v;
}


bool subtype_cache_subtree_poisoned_get(void)
{
  return subtree_poisoned;
}


void subtype_cache_subtree_poisoned_set(bool v)
{
  subtree_poisoned = v;
}


void subtype_kept_start(size_t min_parts)
{
  if(kept_active)
    return;

  subtype_cache_map_init(&kept, 1024);
  memset(kept_defs, 0, sizeof(kept_defs));
  kept_min_parts = min_parts;
  kept_active = true;
}


void subtype_kept_stop(void)
{
  if(!kept_active)
    return;

  subtype_cache_map_destroy(&kept);
  kept_active = false;
}


bool subtype_kept_active(void)
{
  return kept_active;
}


bool subtype_kept_wants(size_t parts)
{
  return parts >= kept_min_parts;
}


static size_t kept_fingerprint(ast_t* sub, ast_t* super, int tag)
{
  pony_assert(kept_active);
  scratch_reset();
  scratch_append_u32((uint32_t)tag);
  fingerprint_node(sub);
  fingerprint_node(super);
  return ponyint_hash_block(fp_scratch, fp_scratch_len);
}


static size_t kept_defs_bit(ast_t* sub, ast_t* super)
{
  size_t hash = ponyint_hash_ptr(ast_data(sub)) ^
    (ponyint_hash_ptr(ast_data(super)) * 31);
  return hash % KEPT_DEFS_BITS;
}


bool subtype_kept_has_defs(ast_t* sub, ast_t* super)
{
  size_t bit = kept_defs_bit(sub, super);
  return (kept_defs[bit / 64] & ((uint64_t)1 << (bit % 64))) != 0;
}


bool subtype_kept_get(ast_t* sub, ast_t* super, int tag,
  subtype_kept_t* answer)
{
  subtype_cache_entry_t key;
  make_key(&key, kept_fingerprint(sub, super, tag));
  size_t index = HASHMAP_UNKNOWN;
  subtype_cache_entry_t* hit = subtype_cache_map_get(&kept, &key, &index);

  if(hit == NULL)
    return false;

  answer->ok = hit->result;
  answer->expansive = (hit->kind & KEPT_EXPANSIVE) != 0;
  answer->other = (hit->kind & KEPT_OTHER) != 0;
  answer->refutation = (hit->kind & KEPT_REFUTATION) != 0;
  answer->sound = hit->sound;
  return true;
}


void subtype_kept_add(ast_t* sub, ast_t* super, int tag,
  subtype_kept_t answer)
{
  uint8_t kind = (uint8_t)(
    (answer.expansive ? KEPT_EXPANSIVE : KEPT_DEFINITE) |
    (answer.other ? KEPT_OTHER : KEPT_DEFINITE) |
    (answer.refutation ? KEPT_REFUTATION : KEPT_DEFINITE));
  put_entry(&kept, kept_fingerprint(sub, super, tag), answer.ok, answer.sound,
    kind, true);
  size_t bit = kept_defs_bit(sub, super);
  kept_defs[bit / 64] |= (uint64_t)1 << (bit % 64);
}
