#include "heap_to_stack.h"
#include "copy_stack_roots.h"
#include "fold_tag_tests.h"
#include "gc_calls.h"
#include "simplify_allocating_functions.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"
#include "../common/new_object_checks.h"
#include "../common/runtime_names.h"

#include <llvm/IR/Module.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/DebugInfo.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/Hashing.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallSet.h>
#include <llvm/ADT/Statistic.h>
#include <llvm/Support/Debug.h>

#include <algorithm>
#include <limits>

using namespace llvm;

#define DEBUG_TYPE "pony-heap-to-stack"

STATISTIC(NumHeapAlloc, "Number of heap allocations considered");
STATISTIC(NumStackAlloc, "Number of allocations promoted to stack");

// Pony's heap allocator uses size classes starting at 2^HEAP_MINBITS bytes.
// This must match HEAP_MINBITS in libponyrt/mem/heap.h.
static constexpr unsigned HEAP_MINBITS = 5;

// Maximum aggregate nesting depth tracked by ElemPath and padding checks.
// Exceeding this cap conservatively keeps the allocation on the heap.
static constexpr unsigned MAX_ELEM_PATH_DEPTH = 16;

// Worklist limits for caller escape analysis and bounded interprocedural
// inspection of exact-definition callees.
static constexpr unsigned MAX_CALLER_STEPS = 4096;
static constexpr unsigned MAX_CALLEE_ARGS = 64;
static constexpr unsigned MAX_CALLEE_STEPS = 512;

// Limits on the search for the tag test that a read of a number depends on: how
// many blocks to step back from the read, or from a use of the number, to reach
// the test, and the number of uses of the read and of the values computed from
// it. Codegen puts the read right behind the test.
static constexpr unsigned MAX_TAG_TEST_BLOCKS = 4;
static constexpr unsigned MAX_TAGGED_NUMBER_USES = 16;

// Inlining a recursive constructor can bring more objects that move to the
// stack, whose constructors can be inlined too, so without a limit it could go
// on forever. Once the copies have added this many instructions to a function,
// the pass leaves its other recursive constructor calls alone for the rest of
// that run. An object that keeps 32 others of its own type fits.
static constexpr size_t MAX_RECURSIVE_CONSTRUCTOR_INSTS = 4000;

// The alloca's alignment must match the runtime's heap guarantee. The
// `align` attribute on pony_alloc, pony_alloc_small and
// pony_alloc_small_shared_start carries that value; it is set in
// codegen_set_runtime_attrs (codegen.c).

static void printTransform(Instruction *i, const char *s)
{
  LLVM_DEBUG({
    while(i && !i->getDebugLoc())
      i = i->getNextNode();

    if(i == nullptr)
      return;

    DebugLoc loc = i->getDebugLoc();
    DILocation *location = loc.get();
    DIScope *scope = location->getScope();
    DILocation *at = location->getInlinedAt();

    if(at != nullptr)
    {
      DIScope *scope_at = at->getScope();
      dbgs() << "[" << i->getParent()->getParent()->getName()
             << "] " << scope->getFilename() << ":" << loc.getLine()
             << ":" << loc.getCol() << "@" << scope_at->getFilename()
             << ":" << at->getLine() << ":" << at->getColumn()
             << ": " << s << "\n";
    }
    else
    {
      dbgs() << "[" << i->getParent()->getParent()->getName()
             << "] " << scope->getFilename() << ":" << loc.getLine()
             << ":" << loc.getCol() << ": " << s << "\n";
    }
  });
}

namespace pony {

// Chain of StructType / ArrayType element indices locating a scalar pointer
// inside a tracked aggregate value. Empty when the tracked value is itself a
// scalar pointer.
using ElemPath = SmallVector<unsigned, 4>;

// Where a tracked pointer can point, relative to the allocation.
enum class PtrOffset : uint8_t
{
  // The start of the allocation.
  NONE,
  // Inside the allocation or one past its end, such as the address of an
  // embedded object. Like the start, this address is never null and never has
  // the top bit set on a 64-bit target. One past the end can be the address of
  // a global.
  INBOUNDS,
  // Anywhere. Whether the address is null, equals a global or has the top bit
  // set can depend on where the allocation is.
  ANY
};

struct PathKey
{
  ElemPath path;
  PtrOffset offset = PtrOffset::NONE;

  bool operator==(const PathKey &other) const
  {
    return (offset == other.offset) && (path == other.path);
  }
};

// Interns PathKey values to compact uint32_t IDs so worklists, visited sets,
// and callee caches avoid ElemPath copies and linear scans.
class PathTable
{
  SmallVector<PathKey, 16> entries;
  SmallDenseMap<uint64_t, SmallVector<uint32_t, 2>, 16> buckets;

  static uint64_t hashKey(const PathKey &key)
  {
    return (uint64_t)hash_combine((uint8_t)key.offset,
      hash_combine_range(key.path.begin(), key.path.end()));
  }

public:
  static constexpr uint32_t BASE_PTR_ID = (uint32_t)PtrOffset::NONE;
  static constexpr uint32_t INBOUNDS_PTR_ID = (uint32_t)PtrOffset::INBOUNDS;
  static constexpr uint32_t ANY_PTR_ID = (uint32_t)PtrOffset::ANY;

  PathTable()
  {
    entries.push_back(PathKey{{}, PtrOffset::NONE});
    entries.push_back(PathKey{{}, PtrOffset::INBOUNDS});
    entries.push_back(PathKey{{}, PtrOffset::ANY});
  }

  uint32_t intern(const PathKey &key)
  {
    if(key.path.empty())
      return (uint32_t)key.offset;

    uint64_t h = hashKey(key);
    auto &bucket = buckets[h];
    for(uint32_t id : bucket)
    {
      if(entries[id] == key)
        return id;
    }

    uint32_t id = (uint32_t)entries.size();
    entries.push_back(key);
    bucket.push_back(id);
    return id;
  }

  const PathKey &get(uint32_t id) const { return entries[id]; }
};

struct TrackedUse
{
  const Use *use;
  uint32_t path_id;
};

using VisitedValueSet = SmallDenseSet<std::pair<const Value*, uint32_t>, 32>;

struct CalleeArgKey
{
  const Function *fn;
  unsigned arg_idx;
  uint32_t path_id;

  bool operator==(const CalleeArgKey &other) const
  {
    return (fn == other.fn) && (arg_idx == other.arg_idx) &&
      (path_id == other.path_id);
  }
};

struct CalleeArgKeyInfo
{
  static unsigned getHashValue(const CalleeArgKey &key)
  {
    return (unsigned)hash_combine(key.fn, key.arg_idx, key.path_id);
  }

  static bool isEqual(const CalleeArgKey &a, const CalleeArgKey &b)
  {
    return a == b;
  }
};

using CalleeArgSet = SmallDenseSet<CalleeArgKey, 16, CalleeArgKeyInfo>;
using CalleeCaptureCache =
  SmallDenseMap<CalleeArgKey, bool, 32, CalleeArgKeyInfo>;

struct FunctionEscapeCache
{
  PathTable path_table;
  CalleeCaptureCache callee_cache;
};

struct StepBudget
{
  unsigned used = 0;
  unsigned limit = 0;
  bool exceeded = false;

  bool consume(unsigned n = 1)
  {
    if((n > limit) || (used > (limit - n)))
    {
      exceeded = true;
      return false;
    }

    used += n;
    return true;
  }

  bool checkTotal(size_t pending)
  {
    if((pending > limit) || (used > (limit - (unsigned)pending)))
    {
      exceeded = true;
      return false;
    }

    return true;
  }
};

#ifndef NDEBUG
static void assertTrackedPathValid(Type *ty, ArrayRef<unsigned> path)
{
  for(unsigned idx : path)
  {
    if(auto *st = dyn_cast<StructType>(ty))
    {
      assert(idx < st->getNumElements());
      ty = st->getElementType(idx);
    }
    else if(auto *arr = dyn_cast<ArrayType>(ty))
    {
      assert(idx < arr->getNumElements());
      ty = arr->getElementType();
    }
    else
    {
      llvm_unreachable("ElemPath stepped through non-aggregate type");
    }
  }

  assert(ty->isPointerTy() && "ElemPath must terminate at a scalar pointer");
}
#endif

static bool enqueueUses(const Value *val, uint32_t path_id,
  const PathTable &path_table, SmallVectorImpl<TrackedUse> &work,
  VisitedValueSet &visited, StepBudget &budget)
{
#ifndef NDEBUG
  assertTrackedPathValid(val->getType(), path_table.get(path_id).path);
#else
  (void)path_table;
#endif
  if(!visited.insert({val, path_id}).second)
    return true;

  for(const Use &u : val->uses())
  {
    work.push_back({&u, path_id});
    if(!budget.checkTotal(work.size()))
      return false;
  }

  return true;
}

static bool pathHasPrefix(ArrayRef<unsigned> path, ArrayRef<unsigned> prefix)
{
  return (path.size() >= prefix.size()) &&
    std::equal(prefix.begin(), prefix.end(), path.begin());
}

static APInt offset128(const APInt &off)
{
  return off.sextOrTrunc(128);
}

static bool rangesOverlap(const APInt &off1, TypeSize size1,
  const APInt &off2, TypeSize size2)
{
  if(size1.isScalable() || size2.isScalable())
    return true;

  uint64_t s1 = size1.getFixedValue();
  uint64_t s2 = size2.getFixedValue();
  if((s1 == 0) || (s2 == 0))
    return false;

  APInt end1 = off1 + APInt(128, s1);
  APInt end2 = off2 + APInt(128, s2);
  return off1.slt(end2) && off2.slt(end1);
}

static bool rangeContains(const APInt &outer_off, TypeSize outer_size,
  const APInt &inner_off, TypeSize inner_size)
{
  if(outer_size.isScalable() || inner_size.isScalable())
    return false;

  APInt outer_end = outer_off + APInt(128, outer_size.getFixedValue());
  APInt inner_end = inner_off + APInt(128, inner_size.getFixedValue());
  return outer_off.sle(inner_off) && inner_end.sle(outer_end);
}

static bool aggregateElementOffsetAndType(Type *ty, ArrayRef<unsigned> path,
  const DataLayout &dl, uint64_t &offset, Type *&elem_ty)
{
  constexpr uint64_t max_u64 = std::numeric_limits<uint64_t>::max();
  offset = 0;

  for(unsigned idx : path)
  {
    if(auto *st = dyn_cast<StructType>(ty))
    {
      if(!st->isSized() || (idx >= st->getNumElements()))
        return false;

      const StructLayout *sl = dl.getStructLayout(st);
      TypeSize elem_off = sl->getElementOffset(idx);
      if(elem_off.isScalable())
        return false;

      uint64_t add = elem_off.getFixedValue();
      if(add > (max_u64 - offset))
        return false;

      offset += add;
      ty = st->getElementType(idx);
    }
    else if(auto *arr = dyn_cast<ArrayType>(ty))
    {
      if(idx >= arr->getNumElements())
        return false;

      Type *elt = arr->getElementType();
      if(!elt->isSized())
        return false;

      TypeSize stride_ts = dl.getTypeAllocSize(elt);
      if(stride_ts.isScalable())
        return false;

      uint64_t stride = stride_ts.getFixedValue();
      if((stride > 0) && ((uint64_t)idx > (max_u64 / stride)))
        return false;

      uint64_t add = (uint64_t)idx * stride;
      if(add > (max_u64 - offset))
        return false;

      offset += add;
      ty = elt;
    }
    else
    {
      return false;
    }
  }

  if(!ty->isPointerTy())
    return false;

  elem_ty = ty;
  return true;
}

static bool findAggregatePathAtOffset(Type *ty, uint64_t rel_offset,
  Type *target_ty, const DataLayout &dl, ElemPath &out_path)
{
  out_path.clear();

  while(true)
  {
    if((rel_offset == 0) && (ty == target_ty))
      return true;

    if(out_path.size() >= MAX_ELEM_PATH_DEPTH)
      return false;

    if(auto *st = dyn_cast<StructType>(ty))
    {
      if(!st->isSized() || (st->getNumElements() == 0))
        return false;

      const StructLayout *sl = dl.getStructLayout(st);
      TypeSize struct_size = sl->getSizeInBytes();
      if(struct_size.isScalable() ||
        (rel_offset >= struct_size.getFixedValue()))
        return false;

      unsigned idx = sl->getElementContainingOffset(rel_offset);
      if(idx >= st->getNumElements())
        return false;

      TypeSize elem_off = sl->getElementOffset(idx);
      if(elem_off.isScalable() || (rel_offset < elem_off.getFixedValue()))
        return false;

      out_path.push_back(idx);
      rel_offset -= elem_off.getFixedValue();
      ty = st->getElementType(idx);
    }
    else if(auto *arr = dyn_cast<ArrayType>(ty))
    {
      Type *elt = arr->getElementType();
      if(!elt->isSized())
        return false;

      TypeSize stride_ts = dl.getTypeAllocSize(elt);
      if(stride_ts.isScalable() || (stride_ts.getFixedValue() == 0))
        return false;

      uint64_t stride = stride_ts.getFixedValue();
      uint64_t idx = rel_offset / stride;
      if((idx >= arr->getNumElements()) ||
        (idx > std::numeric_limits<unsigned>::max()))
        return false;

      out_path.push_back((unsigned)idx);
      rel_offset %= stride;
      ty = elt;
    }
    else
    {
      return false;
    }
  }
}

// Returns true when storing a value of type `ty` writes every byte in
// `[rel_off, rel_off + target_size)` through non-padding fields.
static bool typeWritesNonPaddingRangeRel(Type *ty, uint64_t rel_off,
  uint64_t target_size, const DataLayout &dl, unsigned depth)
{
  constexpr uint64_t max_u64 = std::numeric_limits<uint64_t>::max();

  if((depth > MAX_ELEM_PATH_DEPTH) || (target_size == 0) || !ty->isSized())
    return false;

  if(target_size > (max_u64 - rel_off))
    return false;

  uint64_t target_end = rel_off + target_size;

  if(auto *st = dyn_cast<StructType>(ty))
  {
    if(st->getNumElements() == 0)
      return false;

    const StructLayout *sl = dl.getStructLayout(st);
    TypeSize struct_size = sl->getSizeInBytes();
    if(struct_size.isScalable() || (target_end > struct_size.getFixedValue()))
      return false;

    uint64_t covered = rel_off;
    unsigned start_idx = sl->getElementContainingOffset(rel_off);

    for(unsigned i = start_idx, e = st->getNumElements();
      (i < e) && (covered < target_end); ++i)
    {
      Type *elt = st->getElementType(i);
      if(!elt->isSized())
        return false;

      TypeSize elem_off_ts = sl->getElementOffset(i);
      TypeSize elem_store_ts = dl.getTypeStoreSize(elt);
      if(elem_off_ts.isScalable() || elem_store_ts.isScalable())
        return false;

      uint64_t elem_store_size = elem_store_ts.getFixedValue();
      if(elem_store_size == 0)
        continue;

      uint64_t elem_start = elem_off_ts.getFixedValue();
      if(elem_store_size > (max_u64 - elem_start))
        return false;

      uint64_t elem_end = elem_start + elem_store_size;
      if(elem_end <= covered)
        continue;

      if(elem_start > covered)
        return false;

      uint64_t sub_end = (elem_end < target_end) ? elem_end : target_end;
      uint64_t sub_size = sub_end - covered;

      if(!typeWritesNonPaddingRangeRel(elt, covered - elem_start, sub_size,
          dl, depth + 1))
        return false;

      covered = sub_end;
    }

    return covered == target_end;
  }

  if(auto *arr = dyn_cast<ArrayType>(ty))
  {
    uint64_t num_elems = arr->getNumElements();
    Type *elt = arr->getElementType();
    if((num_elems == 0) || !elt->isSized())
      return false;

    TypeSize stride_ts = dl.getTypeAllocSize(elt);
    if(stride_ts.isScalable() || (stride_ts.getFixedValue() == 0))
      return false;

    uint64_t stride = stride_ts.getFixedValue();
    if(num_elems > (max_u64 / stride))
      return false;

    uint64_t total_bytes = num_elems * stride;
    if(target_end > total_bytes)
      return false;

    uint64_t first_idx = rel_off / stride;
    uint64_t last_idx = (target_end - 1) / stride;

    uint64_t head_rel = rel_off - (first_idx * stride);
    uint64_t head_end = (first_idx + 1) * stride;
    uint64_t head_sub_end = (head_end < target_end) ? head_end : target_end;
    uint64_t head_sub_size = head_sub_end - rel_off;

    if(!typeWritesNonPaddingRangeRel(elt, head_rel, head_sub_size, dl,
        depth + 1))
      return false;

    if(first_idx == last_idx)
      return true;

    // Check one representative full middle element (including any tail
    // padding inside its alloc stride) rather than iterating the array.
    if((first_idx + 1) < last_idx)
    {
      if(!typeWritesNonPaddingRangeRel(elt, 0, stride, dl, depth + 1))
        return false;
    }

    uint64_t tail_sub_size = target_end - (last_idx * stride);
    return typeWritesNonPaddingRangeRel(elt, 0, tail_sub_size, dl, depth + 1);
  }

  TypeSize store_size = dl.getTypeStoreSize(ty);
  if(store_size.isScalable())
    return false;

  return target_end <= store_size.getFixedValue();
}

static bool typeWritesNonPaddingRange(Type *ty, const APInt &base_off,
  const APInt &target_off, uint64_t target_size, const DataLayout &dl)
{
  if((target_size == 0) || !ty->isSized())
    return false;

  TypeSize ty_store_size = dl.getTypeStoreSize(ty);
  if(!rangeContains(base_off, ty_store_size, target_off,
      TypeSize::getFixed(target_size)))
    return false;

  uint64_t rel_off = (target_off - base_off).getZExtValue();
  return typeWritesNonPaddingRangeRel(ty, rel_off, target_size, dl, 0);
}

bool reachesAvoiding(const Instruction *from, const Instruction *to,
  const SmallPtrSetImpl<Instruction*> &stops)
{
  SmallPtrSet<const BasicBlock*, 8> interesting_blocks;
  interesting_blocks.insert(from->getParent());
  interesting_blocks.insert(to->getParent());
  for(Instruction *stop : stops)
    interesting_blocks.insert(stop->getParent());

  SmallVector<const Instruction*, 16> work;
  SmallPtrSet<const BasicBlock*, 16> visited;

  if(from->isTerminator())
  {
    for(const BasicBlock *succ : successors(from->getParent()))
    {
      if(visited.insert(succ).second)
        work.push_back(&succ->front());
    }
  }
  else
  {
    work.push_back(from->getNextNode());
  }

  while(!work.empty())
  {
    const Instruction *inst = work.pop_back_val();
    const BasicBlock *bb = inst->getParent();
    bool stopped = false;

    if(interesting_blocks.count(bb))
    {
      for(; inst != nullptr; inst = inst->getNextNode())
      {
        if(inst == to)
          return true;

        if(stops.count(inst) || (inst == from))
        {
          stopped = true;
          break;
        }
      }
    }

    if(stopped)
      continue;

    for(const BasicBlock *succ : successors(bb))
    {
      if(visited.insert(succ).second)
        work.push_back(&succ->front());
    }
  }

  return false;
}

// Adds to `overwrites` every store into `slot` that writes every byte in
// `[target_off, target_off + target_size)` through non-padding fields. The
// store can go through scalar GEPs and bitcasts of `slot`. Returns false if
// `budget` is exceeded.
static bool collectOverwrites(AllocaInst *slot, const APInt &target_off,
  uint64_t target_size, const DataLayout &dl,
  SmallPtrSetImpl<Instruction*> &overwrites, StepBudget &budget)
{
  SmallVector<Value*, 8> ptrs;
  SmallPtrSet<Value*, 8> seen;
  ptrs.push_back(slot);
  seen.insert(slot);

  while(!ptrs.empty())
  {
    Value *ptr = ptrs.pop_back_val();

    for(User *u : ptr->users())
    {
      if(!budget.consume())
        return false;

      if(isa<GetElementPtrInst>(u) || isa<BitCastInst>(u))
      {
        if(!u->getType()->isPointerTy())
          continue;

        if(seen.insert(u).second)
          ptrs.push_back(u);
      }
      else if(auto *si = dyn_cast<StoreInst>(u))
      {
        if(si->getPointerOperand() != ptr)
          continue;

        APInt si_offset(
          dl.getIndexTypeSizeInBits(si->getPointerOperand()->getType()), 0);
        Value *base = si->getPointerOperand()->
          stripAndAccumulateConstantOffsets(dl, si_offset, true);

        if((base == slot) &&
          typeWritesNonPaddingRange(si->getValueOperand()->getType(),
            offset128(si_offset), target_off, target_size, dl))
          overwrites.insert(si);
      }
    }
  }

  return true;
}

// A comparison reads the address but doesn't let it escape. Equality with null
// gives the same result for any address that is never null. An ordered
// comparison with null gives the same result for any two addresses with the
// same top bit, so it needs a 64-bit target (see PtrOffset). An ordered
// comparison with a global depends on where the stack and the heap sit relative
// to the globals. A comparison with another object's address could see a stack
// slot that a later loop iteration reuses.
static bool isLocationIndependentComparison(ICmpInst *cmp, Value *value,
  PtrOffset offset)
{
  if(offset == PtrOffset::ANY)
    return false;

  Value *other = cmp->getOperand(0) == value ?
    cmp->getOperand(1) : cmp->getOperand(0);

  if(isa<ConstantPointerNull>(other))
  {
    if(cmp->isEquality())
      return true;

    const DataLayout &dl = cmp->getModule()->getDataLayout();
    return dl.getPointerSizeInBits() == 64;
  }

  return (offset == PtrOffset::NONE) && cmp->isEquality() &&
    isa<GlobalValue>(other);
}

// Whether `condition` tests the tag bit of this pointer. Two inbounds offsets
// from one address either both have the bit set or both don't.
static bool isTagTestOf(const Value *condition, const Value *pointer)
{
  auto *cmp = dyn_cast<ICmpInst>(condition);

  if(cmp == nullptr)
    return false;

  const Value *tested = tag_tested_pointer(cmp->getPredicate(),
    cmp->getOperand(0), cmp->getOperand(1), cmp->getModule()->getDataLayout());

  return (tested != nullptr) &&
    (tested->stripInBoundsOffsets() == pointer->stripInBoundsOffsets());
}

static bool runsOnlyIfTagged(const BasicBlock *block, const Value *pointer)
{
  for(unsigned i = 0; i < MAX_TAG_TEST_BLOCKS; i++)
  {
    const BasicBlock *pred = block->getSinglePredecessor();

    if(pred == nullptr)
      return false;

    auto *br = dyn_cast<CondBrInst>(pred->getTerminator());

    if((br != nullptr) && (br->getSuccessor(0) == block) &&
      isTagTestOf(br->getCondition(), pointer))
      return true;

    block = pred;
  }

  return false;
}

// Whether the instruction that uses `operand` ignores it when `pointer` doesn't
// have the tag bit set. LLVM can also invert the test or combine it with
// another condition. This doesn't recognize those forms.
static bool ignoresOperandIfUntagged(const Use &operand, const Value *pointer)
{
  auto *user = cast<Instruction>(operand.getUser());

  if(auto *select = dyn_cast<SelectInst>(user))
    return (operand.getOperandNo() == 1) &&
      isTagTestOf(select->getCondition(), pointer);

  return (user->getOpcode() == Instruction::And) &&
    isTagTestOf(user->getOperand(1 - operand.getOperandNo()), pointer);
}

// Whether the integer that `read` makes from a pointer matters only if the
// pointer has the tag bit set. The pointer is then a tagged number and not the
// address of the allocation. Codegen puts the read behind a tag test, but
// SimplifyCFG can turn the branch into a select and move the read, and what is
// computed from it, in front of the select. This accepts a read of a
// PtrOffset::ANY pointer too, but the tag test of that pointer keeps the
// allocation on the heap.
//
// KeepNativeStoreChecks keeps some calls to ponyint_gc_native_store
// (libponyrt/sched/scheduler.c) until after this pass, but the inliner can
// inline the others before it. Then only the body's use of the address as an
// integer, in the page map lookup, keeps the object on the heap. This must not
// accept that use.
static bool readsOnlyTaggedNumber(const PtrToIntInst *read)
{
  const Value *pointer = read->getPointerOperand();

  if(runsOnlyIfTagged(read->getParent(), pointer))
    return true;

  SmallVector<const Instruction*, 8> work = {read};
  SmallPtrSet<const Instruction*, 8> seen;
  unsigned uses = 0;

  while(!work.empty())
  {
    const Instruction *inst = work.pop_back_val();

    for(const Use &use : inst->uses())
    {
      if(++uses > MAX_TAGGED_NUMBER_USES)
        return false;

      auto *user = cast<Instruction>(use.getUser());

      if(ignoresOperandIfUntagged(use, pointer) ||
        runsOnlyIfTagged(user->getParent(), pointer))
        continue;

      // The user runs for an object too. If it only computes a value, the uses
      // of that value have to pass the same check.
      if(user->mayReadOrWriteMemory() || !isSafeToSpeculativelyExecute(user))
        return false;

      if(seen.insert(user).second)
        work.push_back(user);
    }
  }

  return true;
}

static bool canBeReused(Instruction *def, Instruction *alloc,
  DominatorTree &dt)
{
  if(def->use_empty() || !dt.dominates(def, alloc))
    return false;

  BasicBlock *def_block = def->getParent();
  BasicBlock *alloc_block = alloc->getParent();

  SmallSet<User*, 16> users;
  SmallSet<BasicBlock*, 16> user_blocks;

  for(auto iter = def->use_begin(), end = def->use_end();
    iter != end; ++iter)
  {
    Use *use = &(*iter);
    Instruction *user = cast<Instruction>(use->getUser());
    BasicBlock *user_block = user->getParent();

    if((alloc_block != user_block) && dt.dominates(alloc_block, user_block))
    {
      printTransform(alloc, "captured allocation");
      printTransform(def, "captured here (dominated reuse)");
      return true;
    }

    if(!isa<PHINode>(user))
    {
      users.insert(user);
      user_blocks.insert(user_block);
    }
  }

  typedef std::pair<BasicBlock*, Instruction*> Work;
  SmallVector<Work, 16> work;
  SmallSet<BasicBlock*, 16> visited;

  Instruction *start = alloc->getNextNode();
  work.push_back(Work(alloc_block, start));

  while(!work.empty())
  {
    Work w = work.pop_back_val();
    BasicBlock *bb = w.first;
    Instruction *inst = w.second;

    if(user_blocks.count(bb))
    {
      if((bb != def_block) && (bb != alloc_block))
      {
        printTransform(alloc, "captured allocation");
        printTransform(def,
          "captured here (block contains neither alloc nor def)");
        return true;
      }

      while(inst != nullptr)
      {
        if((inst == def) || (inst == alloc))
          break;

        if(users.count(inst))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (reused)");
          return true;
        }

        inst = inst->getNextNode();
      }
    }
    else if(((bb == def_block) || (bb == alloc_block)) && (inst != start))
    {
      continue;
    }

    Instruction *term = bb->getTerminator();
    unsigned count = term->getNumSuccessors();

    for(unsigned i = 0; i < count; i++)
    {
      BasicBlock *successor = term->getSuccessor(i);
      inst = &successor->front();
      bool found = false;

      while(isa<PHINode>(inst))
      {
        if(def == cast<PHINode>(inst)->getIncomingValueForBlock(bb))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (phi use)");
          return true;
        }

        if(def == inst)
          found = true;

        inst = inst->getNextNode();
      }

      if(!found &&
        visited.insert(successor).second &&
        dt.dominates(def_block, successor))
      {
        work.push_back(Work(successor, inst));
      }
    }
  }

  return false;
}

static bool handleTailCall(CallBase &cb, SmallVectorImpl<CallInst*> *tail)
{
  if(tail == nullptr)
    return true;

  auto *ci = dyn_cast<CallInst>(&cb);
  if((ci != nullptr) && ci->isTailCall())
  {
    // A call that gets the address of an object on the stack can't be a loop
    // or a jump.
    if(ci->isMustTailCall() ||
      ci->getAttributes().hasFnAttr(PONY_ATTR_GC_JUMP))
      return false;

    tail->push_back(ci);
  }

  return true;
}

static bool isGcCollectingCall(const CallBase &call)
{
  if(call.getMetadata(PONY_MD_GC_FRAME) != nullptr)
    return true;

  const Function *callee = call.getCalledFunction();
  if(callee == nullptr)
    return false;

  return callee->hasFnAttribute(PONY_ATTR_GC_COLLECTING) ||
    callee->hasFnAttribute(PONY_ATTR_GC_NEEDS_POLL);
}

// Whether `root_frame` is a write-only local GC frame alloca built by
// add_frame_record (src/libponyc/codegen/gengc.c) and passed only to GC polls,
// trailing parent-frame arguments of collecting calls, or as the parent
// pointer of an inner local GC frame after inlining.
//
// `verified_frames` is bound to a single `tail` collector (one `canStackAlloc`
// or `calleeDoesNotCaptureArg` call): on a cache hit, any `tail` calls on
// `root_frame` were already recorded into `tail` on the first visit.
static bool isWriteOnlyGcFrame(AllocaInst *root_frame,
  SmallVectorImpl<CallInst*> *tail,
  SmallPtrSetImpl<const AllocaInst*> &verified_frames, StepBudget &budget)
{
  if(verified_frames.count(root_frame))
    return true;

  SmallVector<const AllocaInst*, 4> visited_frames;
  SmallPtrSet<const AllocaInst*, 8> seen_frames;
  SmallVector<Value*, 8> ptrs;
  SmallPtrSet<Value*, 16> seen_vals;

  seen_frames.insert(root_frame);
  visited_frames.push_back(root_frame);
  seen_vals.insert(root_frame);
  ptrs.push_back(root_frame);

  const Function *fn = root_frame->getFunction();

  while(!ptrs.empty())
  {
    Value *ptr = ptrs.pop_back_val();
    for(const Use &u : ptr->uses())
    {
      if(!budget.consume())
        return false;

      auto *user = dyn_cast<Instruction>(u.getUser());
      if(user == nullptr)
        return false;

      if(auto *lt = dyn_cast<LifetimeIntrinsic>(user))
      {
        if(lt->isArgOperand(&u))
          continue;
        return false;
      }

      if(auto *si = dyn_cast<StoreInst>(user))
      {
        if(u.getOperandNo() == si->getPointerOperandIndex())
          continue;

        // An inlined collecting callee can store the outer frame pointer into
        // field 0 (parent) of an inner local GC frame alloca.
        if(u.getOperandNo() == 0)
        {
          Value *dest_base = getUnderlyingObject(si->getPointerOperand());
          if(auto *inner = dyn_cast<AllocaInst>(dest_base))
          {
            if(inner->getFunction() == fn)
            {
              if(verified_frames.count(inner))
                continue;

              if(seen_frames.insert(inner).second)
              {
                visited_frames.push_back(inner);
                if(seen_vals.insert(inner).second)
                  ptrs.push_back(inner);
              }
              continue;
            }
          }
        }

        return false;
      }

      if(isa<GetElementPtrInst>(user) || isa<BitCastInst>(user) ||
        isa<PHINode>(user) || isa<SelectInst>(user))
      {
        if(!user->getType()->isPointerTy())
          return false;

        if(auto *gep = dyn_cast<GetElementPtrInst>(user))
        {
          if(u.getOperandNo() != gep->getPointerOperandIndex())
            return false;
        }
        else if(isa<SelectInst>(user) && (u.getOperandNo() == 0))
        {
          return false;
        }

        if(seen_vals.insert(user).second)
          ptrs.push_back(user);
        continue;
      }

      if(auto *cb = dyn_cast<CallBase>(user))
      {
        if(!cb->isArgOperand(&u))
          return false;

        if(pony::isGcRecord(*cb))
        {
          if(seen_vals.insert(cb).second)
            ptrs.push_back(cb);
          continue;
        }

        const Function *callee = cb->getCalledFunction();
        bool valid_gc_use =
          beginsGcCollection(callee) ||
          (isGcCollectingCall(*cb) &&
            (cb->getArgOperandNo(&u) == (cb->arg_size() - 1)));

        if(valid_gc_use && handleTailCall(*cb, tail))
          continue;
      }

      return false;
    }
  }

  for(const AllocaInst *frame : visited_frames)
    verified_frames.insert(frame);

  return true;
}

// Whether a root borrow (`isGcRootBorrow`) has at least one use and every use
// passes the address only to a finishing call (`gc_finish_roots`) or stores it
// into a write-only local GC frame alloca. Also records any tail
// finishing/collecting calls in caller context so their tail flags are cleared
// before promotion.
static bool isTraceOnlyBorrow(CallBase &borrow,
  SmallVectorImpl<CallInst*> *tail,
  SmallPtrSetImpl<const AllocaInst*> &verified_frames, StepBudget &budget)
{
  if(borrow.use_empty())
    return false;

  for(const Use &u : borrow.uses())
  {
    if(!budget.consume())
      return false;

    if(auto *cb = dyn_cast<CallBase>(u.getUser()))
    {
      if(cb->isArgOperand(&u) && (cb->getArgOperandNo(&u) != 0) &&
        isGcFinishRoots(cb->getCalledFunction()))
      {
        if(!handleTailCall(*cb, tail))
          return false;
        continue;
      }
    }

    if(auto *si = dyn_cast<StoreInst>(u.getUser()))
    {
      if(u.getOperandNo() == 0)
      {
        Value *base = getUnderlyingObject(si->getPointerOperand());
        if(auto *frame = dyn_cast<AllocaInst>(base))
        {
          if((frame->getFunction() == borrow.getFunction()) &&
            isWriteOnlyGcFrame(frame, tail, verified_frames, budget))
            continue;
        }
      }
    }

    return false;
  }

  return true;
}

static bool stepAggregateUse(const Use *use, uint32_t path_id,
  PathTable &path_table, SmallVectorImpl<TrackedUse> &work,
  VisitedValueSet &visited, StepBudget &budget)
{
  Instruction *inst = cast<Instruction>(use->getUser());
  const PathKey &key = path_table.get(path_id);

  switch(inst->getOpcode())
  {
    case Instruction::InsertValue:
    {
      auto *ins = cast<InsertValueInst>(inst);
      if(use->getOperandNo() == 1)
      {
        if((ins->getNumIndices() + key.path.size()) > MAX_ELEM_PATH_DEPTH)
          return false;

        PathKey next_key;
        next_key.offset = key.offset;
        next_key.path.append(ins->idx_begin(), ins->idx_end());
        next_key.path.append(key.path.begin(), key.path.end());
        uint32_t next_id = path_table.intern(next_key);
        return enqueueUses(ins, next_id, path_table, work, visited, budget);
      }

      if(use->getOperandNo() == 0)
      {
        if(pathHasPrefix(key.path, ins->getIndices()))
          return true;

        return enqueueUses(ins, path_id, path_table, work, visited, budget);
      }

      return false;
    }

    case Instruction::ExtractValue:
    {
      auto *ext = cast<ExtractValueInst>(inst);
      if(use->getOperandNo() != 0)
        return false;

      if(!pathHasPrefix(key.path, ext->getIndices()))
        return true;

      PathKey next_key;
      next_key.offset = key.offset;
      next_key.path.append(
        key.path.begin() + ext->getNumIndices(), key.path.end());
      uint32_t next_id = path_table.intern(next_key);
      return enqueueUses(ext, next_id, path_table, work, visited, budget);
    }

    case Instruction::PHI:
    case Instruction::Select:
    {
      if(isa<SelectInst>(inst) && (use->getOperandNo() == 0))
        return false;

      return enqueueUses(inst, path_id, path_table, work, visited, budget);
    }

    // A freeze of anything but poison or undef is a copy.
    case Instruction::Freeze:
      return enqueueUses(inst, path_id, path_table, work, visited, budget);

    case Instruction::BitCast:
    case Instruction::GetElementPtr:
    {
      if(!key.path.empty() || !inst->getType()->isPointerTy())
        return false;

      uint32_t next_id = path_id;
      if(auto *gep = dyn_cast<GetElementPtrInst>(inst))
      {
        if(use->getOperandNo() != gep->getPointerOperandIndex())
          return false;

        if(!gep->hasAllZeroIndices())
        {
          next_id = gep->isInBounds() && (key.offset != PtrOffset::ANY) ?
            PathTable::INBOUNDS_PTR_ID : PathTable::ANY_PTR_ID;
        }
      }

      return enqueueUses(inst, next_id, path_table, work, visited, budget);
    }

    default:
      return false;
  }
}

struct SlotReuseContext
{
  Instruction *alloc;
  DominatorTree *dt;
  SmallVectorImpl<CallInst*> *tail;
  SmallPtrSet<Instruction*, 16> not_reused;
  SmallPtrSet<const AllocaInst*, 8> verified_frames;
};

static bool walkAllocaSlotStore(StoreInst *store, uint32_t path_id,
  PathTable &path_table, SmallVectorImpl<TrackedUse> &work,
  VisitedValueSet &visited, StepBudget &budget,
  SmallPtrSetImpl<const AllocaInst*> &verified_frames,
  SlotReuseContext *reuse_ctx)
{
  Value *dest = store->getPointerOperand();
  const DataLayout &dl = store->getModule()->getDataLayout();

  APInt store_offset(dl.getIndexTypeSizeInBits(dest->getType()), 0);
  Value *store_base =
    dest->stripAndAccumulateConstantOffsets(dl, store_offset, true);

  auto *slot = dyn_cast<AllocaInst>(store_base);
  if((slot == nullptr) || (slot->getFunction() != store->getFunction()))
  {
    if(reuse_ctx != nullptr)
    {
      printTransform(reuse_ctx->alloc, "captured allocation");
      printTransform(store, "captured here (store to non-stack)");
    }
    return false;
  }

  // A store into a root copy is not an escape: only finishing calls read a
  // root copy (isTraceOnlyRootCopy). It is safe while the facts listed at the
  // borrow skip below hold.
  if(isTraceOnlyRootCopy(slot))
    return true;

  PtrOffset key_offset = path_table.get(path_id).offset;
  uint64_t elem_offset = 0;
  Type *elem_type = nullptr;
  if(!aggregateElementOffsetAndType(store->getValueOperand()->getType(),
      path_table.get(path_id).path, dl, elem_offset, elem_type))
    return false;

  TypeSize eff_size = dl.getTypeStoreSize(elem_type);
  if(eff_size.isScalable())
    return false;

  APInt eff_offset = offset128(store_offset) + APInt(128, elem_offset);

  bool store_reach_checked = false;
  bool store_reaches_alloc = false;
  SmallPtrSet<Instruction*, 8> overwrites;

  SmallVector<Value*, 8> slot_ptrs;
  SmallPtrSet<Value*, 8> slot_seen;
  slot_ptrs.push_back(slot);
  slot_seen.insert(slot);

  SmallVectorImpl<CallInst*> *tail =
    (reuse_ctx != nullptr) ? reuse_ctx->tail : nullptr;

  while(!slot_ptrs.empty())
  {
    Value *ptr = slot_ptrs.pop_back_val();

    for(const Use &slot_use : ptr->uses())
    {
      if(!budget.consume())
        return false;

      auto *user = dyn_cast<Instruction>(slot_use.getUser());
      if(user == nullptr)
        return false;

      if(auto *lt = dyn_cast<LifetimeIntrinsic>(user))
      {
        if(lt->isArgOperand(&slot_use))
          continue;

        return false;
      }

      // A trace through a borrow of the slot can run between the allocation
      // and the store. The field that the store writes then holds the object
      // from the store's previous run. After the move, every run of the
      // allocation returns the same stack address, so the trace reads the new
      // object in place of that previous object. This skip, the skip of a
      // store into a root copy above, and the skip of a copy into a root copy
      // below are safe only while these facts hold:
      // - only behavior handlers, a fieldless actor constructor's handler,
      //   collecting copies and collecting dispatches poll, so a non-actor
      //   constructor never polls (genfun_be and genfun_newbe in
      //   src/libponyc/codegen/genfun.c make the handlers poll,
      //   method_eligible in src/libponyc/codegen/gengc.c gives a collecting
      //   copy only to a function, and a constructor makes no call to a
      //   collecting dispatch),
      // - codegen makes a constructor's receiver after its arguments
      //   (gen_call_maybe_narrow in src/libponyc/codegen/gencall.c),
      // - within the function where HeapToStack promotes it, the alloca of a
      //   promoted allocation has no lifetime markers (runOnInstruction); the
      //   inliner adds markers only around the whole inlined body,
      // - the load checks below keep the object on the heap when a program
      //   load could read the previous object after the allocation.
      // Then each field of the object at the stack address holds a valid value
      // whenever a trace reads it: a value from the last construction that
      // finished, or one that a later constructor wrote before it raised an
      // error. Nothing still reads the previous object. If one of the facts
      // changes, a trace can read uninitialized memory or the program can read
      // a freed object.
      if(auto *call = dyn_cast<CallBase>(user))
      {
        if(isGcRootBorrow(*call))
        {
          if(call->isArgOperand(&slot_use) &&
            isTraceOnlyBorrow(*call, tail, verified_frames, budget))
            continue;

          return false;
        }
      }

      // A memcpy of the slot into a root copy gives the trace the slot's
      // bytes, as a borrow of the slot does.
      if(auto *copy = dyn_cast<MemTransferInst>(user))
      {
        auto *copy_dest = dyn_cast<AllocaInst>(
          getUnderlyingObject(copy->getRawDest()));
        if(copy->isArgOperand(&slot_use) &&
          (copy->getArgOperandNo(&slot_use) == 1) &&
          (copy_dest != nullptr) && isTraceOnlyRootCopy(copy_dest))
          continue;

        return false;
      }

      if(isa<GetElementPtrInst>(user) || isa<BitCastInst>(user))
      {
        if(!user->getType()->isPointerTy())
          return false;

        if(auto *gep = dyn_cast<GetElementPtrInst>(user))
        {
          if(slot_use.getOperandNo() != gep->getPointerOperandIndex())
            return false;
        }

        if(slot_seen.insert(user).second)
          slot_ptrs.push_back(user);
      }
      else if(auto *li = dyn_cast<LoadInst>(user))
      {
        if(slot_use.getOperandNo() != li->getPointerOperandIndex())
          return false;

        Value *load_addr = li->getPointerOperand();
        APInt load_offset(dl.getIndexTypeSizeInBits(load_addr->getType()), 0);
        Value *load_base =
          load_addr->stripAndAccumulateConstantOffsets(dl, load_offset, true);

        // Reject non-constant offsets from `slot` (which could read misaligned
        // bytes of the stored pointer and observe numeric address bits).
        if(load_base != store_base)
          return false;

        Type *load_type = li->getType();
        TypeSize load_size = dl.getTypeStoreSize(load_type);
        APInt load_off = offset128(load_offset);
        if(!rangesOverlap(load_off, load_size, eff_offset, eff_size))
          continue;

        if(!rangeContains(load_off, load_size, eff_offset, eff_size))
          return false;

        ElemPath loaded_path;
        uint64_t rel_offset = (eff_offset - load_off).getZExtValue();
        if(!findAggregatePathAtOffset(load_type, rel_offset, elem_type, dl,
            loaded_path))
          return false;

        if(reuse_ctx != nullptr)
        {
          if(!reuse_ctx->not_reused.count(li))
          {
            if(canBeReused(li, reuse_ctx->alloc, *reuse_ctx->dt))
              return false;

            reuse_ctx->not_reused.insert(li);
          }

          // After the move, every run of the allocation uses the same stack
          // address. The load can return an address from an earlier run of the
          // allocation when two paths pass no store in `overwrites`: one from
          // this store to the allocation, and one from the allocation to the
          // load.
          if(!store_reach_checked)
          {
            // `overwrites` includes this store. After any store in
            // `overwrites` runs, the bytes this store writes no longer hold an
            // address that an earlier run of this store wrote.
            if(!collectOverwrites(slot, eff_offset, eff_size.getFixedValue(),
                dl, overwrites, budget))
              return false;
            store_reaches_alloc =
              reachesAvoiding(store, reuse_ctx->alloc, overwrites);
            store_reach_checked = true;
          }

          if(store_reaches_alloc &&
            reachesAvoiding(reuse_ctx->alloc, li, overwrites))
          {
            printTransform(reuse_ctx->alloc, "captured allocation");
            printTransform(li, "captured here (load of earlier store)");
            return false;
          }
        }

        uint32_t loaded_id =
          path_table.intern(PathKey{std::move(loaded_path), key_offset});
        if(!enqueueUses(li, loaded_id, path_table, work, visited, budget))
          return false;
      }
      else if(auto *si = dyn_cast<StoreInst>(user))
      {
        if(slot_use.getOperandNo() != si->getPointerOperandIndex())
        {
          if(reuse_ctx != nullptr)
          {
            printTransform(reuse_ctx->alloc, "captured allocation");
            printTransform(store, "captured here (alloca address stored)");
          }
          return false;
        }
      }
      else
      {
        if(reuse_ctx != nullptr)
        {
          printTransform(reuse_ctx->alloc, "captured allocation");
          printTransform(store, "captured here (alloca use in call/unknown)");
        }
        return false;
      }
    }
  }

  return true;
}

static bool isExactInspectableCallee(const Function *callee,
  const FunctionType *call_type, unsigned arg_i)
{
  // hasExactDefinition() rejects declarations, available_externally bodies
  // (which ThinLTO can de-refine in another module), *_odr and interposable
  // linkages, noipa, and nobuiltin.
  return (callee != nullptr) &&
    callee->hasExactDefinition() &&
    !callee->isVarArg() &&
    (call_type == callee->getFunctionType()) &&
    (arg_i < callee->arg_size());
}

// Inspects an already-resolved exact-definition callee (and bounded transitive
// exact callees) to prove that `root_path_id` inside argument `root_arg_i` does
// not escape, return, leak its address, or reach `ponyint_gc_native_store`.
static bool calleeDoesNotCaptureResolvedArg(const Function *root_body,
  unsigned root_arg_i, uint32_t root_path_id,
  const FunctionType *root_call_type, PathTable &path_table,
  CalleeCaptureCache &callee_cache, const CaptureBodyResolver &resolver,
  StepBudget &budget,
  std::optional<CalleeCaptureCache> *unredirected_cache = nullptr)
{
  if(!isExactInspectableCallee(root_body, root_call_type, root_arg_i))
    return false;

  CalleeArgKey root_key{root_body, root_arg_i, root_path_id};
  auto cached = callee_cache.find(root_key);
  if(cached != callee_cache.end())
    return cached->second;

  CalleeArgSet visited_args;
  SmallVector<TrackedUse, 16> work;
  VisitedValueSet visited_values;
  SmallPtrSet<const AllocaInst*, 8> verified_frames;

  auto fail = [&]() -> bool
  {
    if(!budget.exceeded)
      callee_cache.try_emplace(root_key, false);
    return false;
  };

  auto enqueueCalleeArg = [&](const Function *fn, unsigned idx,
    uint32_t path_id) -> bool
  {
    CalleeArgKey key{fn, idx, path_id};
    auto it = callee_cache.find(key);
    if(it != callee_cache.end())
      return it->second;

    if(!visited_args.insert(key).second)
      return true;

    if(visited_args.size() > MAX_CALLEE_ARGS)
    {
      budget.exceeded = true;
      return false;
    }

    const Argument *arg = fn->getArg(idx);
    return enqueueUses(arg, path_id, path_table, work, visited_values, budget);
  };

  if(!enqueueCalleeArg(root_body, root_arg_i, root_path_id))
    return fail();

  while(!work.empty())
  {
    if(!budget.consume())
      return fail();

    TrackedUse item = work.pop_back_val();
    const Use *use = item.use;
    uint32_t path_id = item.path_id;
    const PathKey &key = path_table.get(path_id);
    bool is_scalar = key.path.empty();
    PtrOffset offset = key.offset;

    auto *inst = dyn_cast<Instruction>(use->getUser());
    if(inst == nullptr)
      return fail();

    Value *value = use->get();

    switch(inst->getOpcode())
    {
      case Instruction::Load:
        if(!is_scalar)
          return fail();
        break;

      case Instruction::ICmp:
        if(!is_scalar || !isLocationIndependentComparison(
            cast<ICmpInst>(inst), value, offset))
          return fail();
        break;

      case Instruction::PtrToInt:
        if(!is_scalar || !readsOnlyTaggedNumber(cast<PtrToIntInst>(inst)))
          return fail();
        break;

      case Instruction::InsertValue:
      case Instruction::ExtractValue:
      case Instruction::PHI:
      case Instruction::Select:
      case Instruction::BitCast:
      case Instruction::Freeze:
      case Instruction::GetElementPtr:
        if(!stepAggregateUse(use, path_id, path_table, work,
            visited_values, budget))
          return fail();
        break;

      case Instruction::Store:
      {
        auto *si = cast<StoreInst>(inst);
        if(use->getOperandNo() == si->getPointerOperandIndex())
        {
          if(!is_scalar)
            return fail();
          break;
        }

        if(use->getOperandNo() == 0)
        {
          if(!walkAllocaSlotStore(si, path_id, path_table, work,
              visited_values, budget, verified_frames, nullptr))
            return fail();
          break;
        }

        return fail();
      }

      case Instruction::Call:
      case Instruction::Invoke:
      {
        auto *cb = cast<CallBase>(inst);
        if(!cb->isArgOperand(use))
          return fail();

        unsigned arg_i = cb->getArgOperandNo(use);

        if(is_scalar && isGcRootBorrow(*cb))
        {
          if(!isTraceOnlyBorrow(*cb, nullptr, verified_frames, budget))
            return fail();
          break;
        }

        const Function *callee = cb->getCalledFunction();
        if((callee != nullptr) &&
          (callee->getName() == PONY_GC_NATIVE_STORE_NAME))
          return fail();

        if(is_scalar && cb->doesNotCapture(arg_i))
          break;

        const Function *orig_callee = callee;
        if(resolver.resolve_body)
          callee = resolver.resolve_body(callee);

        if((orig_callee != nullptr) && (callee != nullptr) &&
          resolver.is_unredirected_body &&
          resolver.is_unredirected_body(orig_callee, callee))
        {
          assert(unredirected_cache != nullptr);
          if(!unredirected_cache->has_value())
            unredirected_cache->emplace();

          CaptureBodyResolver unredirected_resolver{
            resolver.resolve_unredirected_body, nullptr, nullptr};
          if(!calleeDoesNotCaptureResolvedArg(callee, arg_i, path_id,
            cb->getFunctionType(), path_table, **unredirected_cache,
            unredirected_resolver, budget))
            return fail();
          break;
        }

        if(!isExactInspectableCallee(callee, cb->getFunctionType(), arg_i))
          return fail();

        if(!enqueueCalleeArg(callee, arg_i, path_id))
          return fail();

        break;
      }

      default:
        return fail();
    }
  }

  // Commit all coinductively proved callee-argument-path entries only after
  // the entire worklist drains cleanly.
  for(const CalleeArgKey &key : visited_args)
    callee_cache[key] = true;

  return true;
}

static bool calleeDoesNotCaptureArg(const Function *root_callee,
  unsigned root_arg_i, uint32_t root_path_id,
  const FunctionType *root_call_type, FunctionEscapeCache &cache,
  const CaptureBodyResolver &resolver)
{
  const Function *orig_root = root_callee;
  const Function *body =
    resolver.resolve_body ? resolver.resolve_body(orig_root) : orig_root;
  bool switched = (orig_root != nullptr) && (body != nullptr) &&
    resolver.is_unredirected_body &&
    resolver.is_unredirected_body(orig_root, body);
  StepBudget budget{0, MAX_CALLEE_STEPS, false};
  std::optional<CalleeCaptureCache> unredirected_cache;
  CalleeCaptureCache &active_cache =
    switched ? unredirected_cache.emplace() : cache.callee_cache;

  CaptureBodyResolver active_resolver = switched ?
    CaptureBodyResolver{resolver.resolve_unredirected_body, nullptr, nullptr} :
    resolver;

  return calleeDoesNotCaptureResolvedArg(body, root_arg_i, root_path_id,
    root_call_type, cache.path_table, active_cache, active_resolver, budget,
    switched ? nullptr : &unredirected_cache);
}

// Whether the call only reads memory and returns nothing, or returns a number
// that doesn't depend on the address in this argument. In a loop, two objects
// that share a stack slot have the same address, so a digestof or an identity
// comparison in the callee would give the same result for both. Whether the
// address is null is the same for each object.
static bool readsWithoutUsingAddress(const CallBase &call, unsigned arg_i)
{
  if(!call.onlyReadsMemory())
    return false;

  Type *type = call.getType();

  if(type->isVoidTy())
    return true;

  if(!type->isFPOrFPVectorTy() && !type->isIntOrIntVectorTy())
    return false;

  CaptureComponents captured = call.getCaptureInfo(arg_i);
  return !capturesAddress(captured) || capturesAddressIsNullOnly(captured);
}

// Whether the call lets an address in this argument, at path_id, outlive the
// call or affect its result.
static bool callCapturesPath(const CallBase &call, const Function *callee,
  unsigned arg_i, uint32_t path_id, FunctionEscapeCache &cache,
  const CaptureBodyResolver &resolver)
{
  const PathKey &key = cache.path_table.get(path_id);

  if(key.path.empty() &&
    (call.doesNotCapture(arg_i) ||
      ((key.offset != PtrOffset::ANY) &&
        readsWithoutUsingAddress(call, arg_i))))
    return false;

  return !calleeDoesNotCaptureArg(callee, arg_i, path_id,
    call.getFunctionType(), cache, resolver);
}

bool callCapturesArg(const CallBase &call, const Function *callee,
  unsigned arg_i, ArrayRef<unsigned> path,
  const CaptureBodyResolver &resolver)
{
  FunctionEscapeCache cache;
  uint32_t path_id = cache.path_table.intern(
    PathKey{ElemPath(path.begin(), path.end()), PtrOffset::NONE});
  return callCapturesPath(call, callee, arg_i, path_id, cache, resolver);
}

static bool isConstructorCall(const Instruction &inst)
{
  auto *call = dyn_cast<CallBase>(&inst);
  return (call != nullptr) &&
    call->getAttributes().hasFnAttr(PONY_ATTR_NEWCALL);
}

static bool canStackAlloc(Instruction *alloc, DominatorTree &dt,
  SmallVectorImpl<CallInst*> &tail,
  SmallSetVector<Instruction*, 4> &new_calls, FunctionEscapeCache &cache,
  function_ref<const Function*(const Function*)> resolve_body)
{
  SmallVector<TrackedUse, 16> work;
  VisitedValueSet visited;
  StepBudget budget{0, MAX_CALLER_STEPS, false};
  SlotReuseContext reuse_ctx{alloc, &dt, &tail, {}, {}};

  if(!enqueueUses(alloc, PathTable::BASE_PTR_ID, cache.path_table, work,
      visited, budget))
    return false;

  while(!work.empty())
  {
    if(!budget.consume())
      return false;

    TrackedUse item = work.pop_back_val();
    const Use *use = item.use;
    uint32_t path_id = item.path_id;
    const PathKey &key = cache.path_table.get(path_id);
    bool is_scalar = key.path.empty();
    PtrOffset offset = key.offset;

    auto *inst = dyn_cast<Instruction>(use->getUser());
    if(inst == nullptr)
      return false;

    Value *value = use->get();

    switch(inst->getOpcode())
    {
      case Instruction::Call:
      case Instruction::Invoke:
      {
        auto &call = *cast<CallBase>(inst);
        if(!handleTailCall(call, &tail))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (call that has to be a jump)");
          return false;
        }

        if(!call.isArgOperand(use))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (non-arg call use)");
          return false;
        }

        unsigned arg_i = call.getArgOperandNo(use);

        if(is_scalar && isGcRootBorrow(call))
        {
          if(!isTraceOnlyBorrow(call, &tail, reuse_ctx.verified_frames,
              budget))
          {
            printTransform(alloc, "captured allocation");
            printTransform(inst, "captured here (non-trace borrow)");
            return false;
          }
          break;
        }

        // The check before a struct field store or a Pointer store. If the
        // object moved to the stack, the check would find no heap chunk for
        // the address and would turn off collection during behaviors for the
        // actor. The object stays on the heap whatever attributes the
        // function has, so this test comes before the read-only test.
        Function *callee = call.getCalledFunction();
        if((callee != nullptr) &&
          (callee->getName() == PONY_GC_NATIVE_STORE_NAME))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (native store check)");
          return false;
        }

        // Do not inline an unredirected callee whose capture proof came from a
        // substituted copy: InlineFunction ignores noinline, noduplicate, and
        // noipa on a defined callee.
        if(is_scalar && (offset == PtrOffset::NONE) &&
          isConstructorCall(*inst) &&
          !readsWithoutUsingAddress(call, arg_i) &&
          (!resolve_body || (resolve_body(callee) == callee)))
          new_calls.insert(inst);

        CaptureBodyResolver resolver{resolve_body, nullptr, nullptr};
        if(callCapturesPath(call, callee, arg_i, path_id, cache, resolver))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (call arg)");
          return false;
        }
        break;
      }

      case Instruction::Load:
        if(!is_scalar)
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (load from aggregate)");
          return false;
        }
        break;

      case Instruction::ICmp:
      {
        if(!is_scalar || !isLocationIndependentComparison(
            cast<ICmpInst>(inst), value, offset))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (comparison)");
          return false;
        }

        break;
      }

      case Instruction::PtrToInt:
      {
        if(!is_scalar || !readsOnlyTaggedNumber(cast<PtrToIntInst>(inst)))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (number)");
          return false;
        }

        break;
      }

      case Instruction::Store:
      {
        auto *si = cast<StoreInst>(inst);
        if(use->getOperandNo() == 0)
        {
          if(!walkAllocaSlotStore(si, path_id, cache.path_table, work, visited,
              budget, reuse_ctx.verified_frames, &reuse_ctx))
            return false;
        }
        else if(use->getOperandNo() == si->getPointerOperandIndex())
        {
          if(!is_scalar)
          {
            printTransform(alloc, "captured allocation");
            printTransform(inst, "captured here (store through aggregate)");
            return false;
          }
        }
        else
        {
          return false;
        }
        break;
      }

      case Instruction::InsertValue:
      case Instruction::ExtractValue:
      case Instruction::BitCast:
      case Instruction::Freeze:
      case Instruction::GetElementPtr:
      case Instruction::PHI:
      case Instruction::Select:
      {
        if(!reuse_ctx.not_reused.count(inst))
        {
          if(canBeReused(inst, alloc, dt))
            return false;

          reuse_ctx.not_reused.insert(inst);
        }

        if(!stepAggregateUse(use, path_id, cache.path_table, work, visited,
            budget))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (aggregate/pointer step)");
          return false;
        }
        break;
      }

      default:
      {
        printTransform(alloc, "captured allocation");
        printTransform(inst, "captured here (unknown)");
        return false;
      }
    }
  }

  return true;
}

// Whether the constructor calls itself, directly or through the constructors
// that it calls.
static bool isRecursiveConstructor(const Function &ctor)
{
  SmallPtrSet<const Function*, 8> visited;
  SmallVector<const Function*, 8> work{&ctor};

  while(!work.empty())
  {
    for(const Instruction &inst : instructions(*work.pop_back_val()))
    {
      if(!isConstructorCall(inst))
        continue;

      const Function *callee = cast<CallBase>(inst).getCalledFunction();

      if(callee == &ctor)
        return true;

      if((callee != nullptr) && visited.insert(callee).second)
        work.push_back(callee);
    }
  }

  return false;
}

// Inlines constructors into a function, up to a limit for recursive ones.
class ConstructorInliner
{
public:
  explicit ConstructorInliner(Function &f) : f(f)
  {
  }

  void run(CallBase &call)
  {
    const Function *ctor = call.getCalledFunction();

    if(ctor == nullptr)
      return;

    InlineFunctionInfo ifi{};

    if(!isRecursive(*ctor))
    {
      InlineFunction(call, ifi);
      return;
    }

    if(budget == 0)
      return;

    // A constant argument can remove most of the copy, so this counts what the
    // copy adds and not the size of the constructor. The last copy can add more
    // than what is left.
    size_t before = f.getInstructionCount();
    InlineFunction(call, ifi);
    size_t after = f.getInstructionCount();
    size_t added = (after > before) ? (after - before) : 1;
    budget -= std::min(budget, added);
  }

private:
  // Inlining constructor calls can't make a constructor recursive, so the
  // answer holds for the whole run.
  bool isRecursive(const Function &ctor)
  {
    auto entry = recursive.try_emplace(&ctor, false);

    if(entry.second)
      entry.first->second = isRecursiveConstructor(ctor);

    return entry.first->second;
  }

  Function &f;
  size_t budget = MAX_RECURSIVE_CONSTRUCTOR_INSTS;
  DenseMap<const Function*, bool> recursive;
};

static bool runOnInstruction(IRBuilder<> &builder, Instruction *inst,
  DominatorTree &dt, FunctionEscapeCache &cache,
  function_ref<const Function*(const Function*)> resolve_body,
  ConstructorInliner &inliner)
{
  auto call_base = dyn_cast<CallBase>(inst);
  if(!call_base)
    return false;

  CallBase &call = *call_base;
  Function *fun = call.getCalledFunction();

  if(fun == nullptr)
    return false;

  bool small = false;

  // These names must match the definitions in actor.c. Those functions are
  // `used`, so LLVM keeps the size argument that is read below. They carry
  // PONY_NOINLINE so the CGSCC inliner preserves these call sites until
  // HeapToStack has run; InlineRemainingAllocPass (inline_remaining_alloc.cc)
  // strips the attribute and inlines whatever call sites remain afterward.
  if(fun->getName().compare("pony_alloc") == 0)
  {
  }
  else if((fun->getName().compare("pony_alloc_small") == 0) ||
    (fun->getName().compare("pony_alloc_small_shared_start") == 0))
  {
    // Memory on the stack has no heap chunk, so a struct that starts with an
    // embedded field and is allocated on the stack needs no shared-start bit.
    small = true;
  }
  else
  {
    return false;
  }

  Value *size = call.getArgOperand(1);
  ++NumHeapAlloc;
  ConstantInt *int_size = dyn_cast_or_null<ConstantInt>(size);

  if(int_size == nullptr)
  {
    printTransform(inst, "variable size allocation");
    return false;
  }

  uint64_t alloc_size = int_size->getZExtValue();

  if(small)
  {
    int_size = ConstantInt::get(builder.getInt64Ty(),
      ((int64_t)1) << (alloc_size + HEAP_MINBITS));
  }
  else
  {
    if(alloc_size > 1024)
    {
      printTransform(inst, "large allocation");
      return false;
    }

    // The runtime returns null for this size, and a stack address isn't null.
    if(alloc_size == 0)
    {
      printTransform(inst, "empty allocation");
      return false;
    }
  }

  SmallVector<CallInst*, 4> tail;
  SmallSetVector<Instruction*, 4> new_calls;

  if(!canStackAlloc(inst, dt, tail, new_calls, cache, resolve_body))
    return false;

  for(auto iter = tail.begin(), end = tail.end(); iter != end; ++iter)
    (*iter)->setTailCall(false);

  BasicBlock::iterator begin = call.getCaller()->getEntryBlock().begin();

  // No lifetime markers. canStackAlloc lets a trace read this stack address
  // through a slot that holds the address from an earlier run of the
  // allocation. With markers around each run, that read would come after the
  // earlier object's lifetime ended, and LLVM could give the memory to another
  // slot.
  const DataLayout &DL = inst->getModule()->getDataLayout();
  AllocaInst *replace = new AllocaInst(builder.getInt8Ty(), 0, int_size,
    inst->getPointerAlignment(DL), "", begin);

  replace->setDebugLoc(inst->getDebugLoc());

  inst->replaceAllUsesWith(replace);

  auto invoke = dyn_cast<InvokeInst>(static_cast<Instruction*>(&call));
  if(invoke)
  {
    UncondBrInst::Create(invoke->getNormalDest(), invoke->getIterator());
    invoke->getUnwindDest()->removePredecessor(call.getParent());
  }

  inst->eraseFromParent();

  for(auto new_call: new_calls)
  {
    inliner.run(cast<CallBase>(*new_call));
  }

  printTransform(replace, "stack allocation");
  --NumHeapAlloc;
  ++NumStackAlloc;

  return true;
}

struct CGSCCUpdateContext
{
  LazyCallGraph &CG;
  CGSCCAnalysisManager &AM;
  CGSCCUpdateResult &UR;
};

static bool runHeapToStackOnFunctionImpl(Function &f,
  FunctionAnalysisManager &FAM, CGSCCUpdateContext *cgscc,
  function_ref<const Function*(const Function*)> resolve_body)
{
  bool changed = false;
  bool restart;
  FunctionEscapeCache cache;
  ConstructorInliner inliner(f);

  do
  {
    restart = false;
    DominatorTree &dt = FAM.getResult<DominatorTreeAnalysis>(f);
    BasicBlock &entry = f.getEntryBlock();
    IRBuilder<> builder(&entry, entry.begin());

    for(auto block = f.begin(); block != f.end(); ++block)
    {
      for(auto iter = block->begin(); iter != block->end();)
      {
        Instruction *inst = &(*iter);

        if(runOnInstruction(builder, inst, dt, cache, resolve_body, inliner))
        {
          changed = restart = true;
          cache.callee_cache.clear();

          FAM.invalidate(f, PreservedAnalyses::none());

          if(cgscc != nullptr)
          {
            auto *FN = cgscc->CG.lookup(f);
            if(FN)
            {
              auto *FC = cgscc->CG.lookupSCC(*FN);
              if(FC)
              {
                updateCGAndAnalysisManagerForCGSCCPass(
                  cgscc->CG, *FC, *FN, cgscc->AM, cgscc->UR, FAM);
              }
            }
          }

          break;
        }

        ++iter;
      }

      if(restart)
        break;
    }
  } while(restart);

  return changed;
}

bool runHeapToStackOnFunction(Function &f, FunctionAnalysisManager &FAM,
  function_ref<const Function*(const Function*)> resolve_body)
{
  if(f.isDeclaration())
    return false;

  return runHeapToStackOnFunctionImpl(f, FAM, nullptr, resolve_body);
}

void addHeapToStackPasses(CGSCCPassManager &PM)
{
  PM.addPass(createCGSCCToFunctionPassAdaptor(SimplifyAllocatingFunctions()));
  PM.addPass(createCGSCCToFunctionPassAdaptor(
    RemoveNativeStoreChecksOfNewObjects()));
  PM.addPass(HeapToStack());
}

PreservedAnalyses HeapToStack::run(LazyCallGraph::SCC &C,
  CGSCCAnalysisManager &AM, LazyCallGraph &CG, CGSCCUpdateResult &UR)
{
  auto &FAM =
    AM.getResult<FunctionAnalysisManagerCGSCCProxy>(C, CG).getManager();

  bool changed = false;
  CGSCCUpdateContext cgscc{CG, AM, UR};

  SmallVector<Function*, 4> functions;
  for(LazyCallGraph::Node &N : C)
    functions.push_back(&N.getFunction());

  for(Function *fp : functions)
  {
    if(fp->isDeclaration())
      continue;

    if(runHeapToStackOnFunctionImpl(*fp, FAM, &cgscc, nullptr))
      changed = true;
  }

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

} // namespace pony
