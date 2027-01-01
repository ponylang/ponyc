#include "gcroots.h"
#include "gengc.h"
#include "ponyassert.h"

#ifdef _MSC_VER
#  pragma warning(push)
#  pragma warning(disable:4244)
#  pragma warning(disable:4800)
#  pragma warning(disable:4267)
#  pragma warning(disable:4624)
#  pragma warning(disable:4141)
#  pragma warning(disable:4146)
#endif

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/CFG.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/ValueHandle.h>
#include <llvm/IR/ValueMap.h>

#ifdef _MSC_VER
#  pragma warning(pop)
#endif

#include <set>
#include <vector>

using namespace llvm;

namespace
{

struct StaticType
{
  ast_t* type;
  deferred_reification_t* reify;
  ast_t* expr;
  // For a value, how many sites the function had when it got this type. 0 for a
  // slot.
  size_t sites;
};

struct Live
{
  WeakTrackingVH value;
  bool is_slot;
  StaticType type;
};

struct Site
{
  // NULL if the call was deleted.
  WeakVH call;
  bool has_unknown;
  std::vector<Live> live;
};

typedef SmallPtrSet<BasicBlock*, 16> BlockSet;

// A value or a stack slot that can hold a pointer to an object.
struct Tracked
{
  Value* value;
  bool is_slot;
  // For a slot, its static type, or NULL if it isn't known.
  const StaticType* slot_type;
};

struct Analysis
{
  // In the order of their definitions.
  std::vector<Tracked> tracked;
  DenseMap<Value*, size_t> index_of;
  // For each block that has sites, the indices of what is live at its end.
  DenseMap<BasicBlock*, std::set<size_t>> live_out;
  DenseMap<Instruction*, size_t> site_of;
};

// What can run after the definition of a value and up to a call, without
// running the definition again in between.
class Between
{
public:
  Between(Value* value, Instruction* call)
    : def(dyn_cast<Instruction>(value)), call(call)
  {
    BasicBlock* def_block = (def != nullptr) ? def->getParent() : nullptr;
    SmallVector<BasicBlock*, 8> pending;
    if(call->getParent() != def_block)
      pending.push_back(call->getParent());

    while(!pending.empty())
    {
      for(BasicBlock* pred : predecessors(pending.pop_back_val()))
      {
        if(before.insert(pred).second && (pred != def_block))
          pending.push_back(pred);
      }
    }
  }

  bool can_run(Instruction* inst) const
  {
    BasicBlock* block = inst->getParent();
    if((def != nullptr) && (block == def->getParent()) &&
      !def->comesBefore(inst))
      return false;

    return (inst == call) || (before.count(block) > 0) ||
      ((block == call->getParent()) && inst->comesBefore(call));
  }

private:
  Instruction* def;
  Instruction* call;
  // The blocks that can run before the one that the call is in.
  BlockSet before;
};

} // namespace

// A ValueMap forgets a value that is deleted. In a plain map, a new value at
// the same address would get the old one's type.
struct gcroots_t
{
  ValueMap<Value*, StaticType> values;
  ValueMap<Value*, StaticType> slots;
  ValueMap<Value*, bool> not_roots;
  std::vector<ast_t*> owned_types;
  // The result of deferred_reify for each type and reification. A value can be
  // live at many sites, and a copy for each site takes a lot of memory.
  DenseMap<std::pair<ast_t*, deferred_reification_t*>, ast_t*> reified;
  // The names that gcroots_drop_names removes.
  std::vector<WeakVH> renamed;
  std::vector<Site> sites;
};

static bool contains_pointer(Type* type)
{
  return gengc_contains_pointer(wrap(type));
}

static void add_live(Site& site, SmallPtrSetImpl<Value*>& added, Value* value,
  bool is_slot, const StaticType& type)
{
  if(added.insert(value).second)
    site.live.push_back({WeakTrackingVH(value), is_slot, type});
}

// Adds the objects that value refers to, or notes that they aren't known.
static void add_objects(gcroots_t* g, Site& site,
  SmallPtrSetImpl<Value*>& added, Value* value)
{
  SmallVector<Value*, 8> pending;
  SmallPtrSet<Value*, 8> seen;
  pending.push_back(value);

  while(!pending.empty())
  {
    Value* v = pending.pop_back_val();

    if(!seen.insert(v).second || !contains_pointer(v->getType()) ||
      isa<Constant>(v) || isa<AllocaInst>(v) || (g->not_roots.count(v) > 0))
      continue;

    auto known = g->values.find(v);

    if(known != g->values.end())
    {
      add_live(site, added, v, false, known->second);
      continue;
    }

    // An address in an object, or part of a tuple, keeps what it comes from
    // alive.
    if(auto* gep = dyn_cast<GetElementPtrInst>(v))
    {
      pending.push_back(gep->getPointerOperand());
    } else if(auto* insert = dyn_cast<InsertValueInst>(v)) {
      pending.push_back(insert->getAggregateOperand());
      pending.push_back(insert->getInsertedValueOperand());
    } else if(auto* extract = dyn_cast<ExtractValueInst>(v)) {
      pending.push_back(extract->getAggregateOperand());
    } else if(isa<FreezeInst>(v) || isa<BitCastInst>(v) ||
      isa<AddrSpaceCastInst>(v)) {
      pending.push_back(cast<Instruction>(v)->getOperand(0));
    } else {
      site.has_unknown = true;
      return;
    }
  }
}

// The blocks at whose end a value is live, given the blocks at whose start it
// is. A value isn't live at the start of a block that `kills` holds, unless the
// block is in live_in already.
static void walk_back(SmallVectorImpl<BasicBlock*>& live_in,
  const BlockSet& kills, BlockSet& live_out)
{
  BlockSet visited(live_in.begin(), live_in.end());

  while(!live_in.empty())
  {
    BasicBlock* block = live_in.pop_back_val();

    for(BasicBlock* pred : predecessors(block))
    {
      live_out.insert(pred);

      if(!kills.count(pred) && visited.insert(pred).second)
        live_in.push_back(pred);
    }
  }
}

static void note_live_out(Analysis& a, size_t index, const BlockSet& blocks)
{
  for(BasicBlock* block : blocks)
  {
    auto here = a.live_out.find(block);
    if(here != a.live_out.end())
      here->second.insert(index);
  }
}

static void find_value_live_out(Analysis& a, size_t index)
{
  Value* value = a.tracked[index].value;
  auto* def = dyn_cast<Instruction>(value);
  BasicBlock* def_block = (def != nullptr) ? def->getParent() : nullptr;
  BlockSet starts;
  BlockSet live_out;

  for(Use& use : value->uses())
  {
    auto* user = cast<Instruction>(use.getUser());
    BasicBlock* block = user->getParent();

    if(auto* phi = dyn_cast<PHINode>(user))
    {
      // The value is used at the end of the block that it comes from.
      block = phi->getIncomingBlock(use);
      live_out.insert(block);
    }

    if(block != def_block)
      starts.insert(block);
  }

  SmallVector<BasicBlock*, 8> live_in(starts.begin(), starts.end());
  BlockSet kills;
  if(def_block != nullptr)
    kills.insert(def_block);
  walk_back(live_in, kills, live_out);
  note_live_out(a, index, live_out);
}

static bool is_lifetime_end(Instruction* inst)
{
  auto* intrinsic = dyn_cast<IntrinsicInst>(inst);
  return (intrinsic != nullptr) &&
    (intrinsic->getIntrinsicID() == Intrinsic::lifetime_end);
}

enum class Access
{
  None,
  Read,
  // Replaces all of what the slot holds, or ends its lifetime.
  Kill
};

// What user, which has slot as an operand, does with it.
static Access access_of(AllocaInst* slot, Instruction* user)
{
  if(is_lifetime_end(user))
    return Access::Kill;

  // A lifetime start isn't a write: code generation can emit one for a local
  // that is already in use on some of the paths to it.
  if(isa<LifetimeIntrinsic>(user))
    return Access::None;

  auto* store = dyn_cast<StoreInst>(user);
  if((store != nullptr) && (store->getValueOperand() != slot) &&
    (store->getValueOperand()->getType() == slot->getAllocatedType()))
    return Access::Kill;

  // Anything else can read the slot: a load, a call that gets its address, or
  // the name that gcroots_take_address gave the address.
  return Access::Read;
}

static void find_slot_live_out(Analysis& a, size_t index)
{
  auto* slot = cast<AllocaInst>(a.tracked[index].value);
  DenseMap<BasicBlock*, SmallVector<Instruction*, 4>> accesses_in;

  for(User* u : slot->users())
  {
    auto* user = cast<Instruction>(u);
    if(access_of(slot, user) != Access::None)
      accesses_in[user->getParent()].push_back(user);
  }

  SmallVector<BasicBlock*, 8> live_in;
  BlockSet kills;
  BlockSet live_out;
  BasicBlock* entry_block = &slot->getFunction()->getEntryBlock();
  bool unassigned = false;

  for(auto& entry : accesses_in)
  {
    llvm::sort(entry.second, [](Instruction* x, Instruction* y)
      { return x->comesBefore(y); });

    if(access_of(slot, entry.second.front()) == Access::Read)
    {
      live_in.push_back(entry.first);
      unassigned |= entry.first == entry_block;
    }

    if(any_of(entry.second, [&](Instruction* user)
      { return access_of(slot, user) == Access::Kill; }))
      kills.insert(entry.first);
  }

  walk_back(live_in, kills, live_out);
  unassigned |= (live_out.count(entry_block) > 0) && !kills.count(entry_block);

  for(auto& entry : accesses_in)
  {
    for(size_t i = 0; i < entry.second.size(); i++)
    {
      bool read_next = (i + 1 < entry.second.size()) ?
        access_of(slot, entry.second[i + 1]) == Access::Read :
        live_out.count(entry.first) > 0;
      unassigned |= read_next && is_lifetime_end(entry.second[i]);
    }
  }

  // The verify pass rejects a read of a local that is unassigned or consumed.
  pony_assert(!unassigned);
  if(unassigned)
    a.tracked[index].slot_type = nullptr;

  note_live_out(a, index, live_out);
}

// Gives every site in block what is live after it.
static void visit_block(gcroots_t* g, Analysis& a, BasicBlock* block,
  std::set<size_t>& live)
{
  for(Instruction& inst : reverse(*block))
  {
    auto defined = a.index_of.find(&inst);
    if(defined != a.index_of.end())
      live.erase(defined->second);

    auto found = a.site_of.find(&inst);
    if(found != a.site_of.end())
    {
      Site& site = g->sites[found->second];
      SmallPtrSet<Value*, 16> added;

      for(size_t index : live)
      {
        const Tracked& tracked = a.tracked[index];
        if(!tracked.is_slot)
          add_objects(g, site, added, tracked.value);
        else if(tracked.slot_type != nullptr)
          add_live(site, added, tracked.value, true, *tracked.slot_type);
        else
          site.has_unknown = true;
      }
    }

    for(Value* operand : inst.operands())
    {
      auto used = a.index_of.find(operand);
      if(used == a.index_of.end())
        continue;

      if(a.tracked[used->second].is_slot)
      {
        Access access = access_of(cast<AllocaInst>(operand), &inst);
        if(access == Access::Read)
          live.insert(used->second);
        else if(access == Access::Kill)
          live.erase(used->second);
      } else if(!isa<PHINode>(inst)) {
        // Not for a phi, which uses a value at the end of the block that the
        // value comes from.
        live.insert(used->second);
      }
    }
  }
}

gcroots_t* gcroots_new()
{
  return new gcroots_t;
}

void gcroots_free(gcroots_t* g)
{
  if(g == nullptr)
    return;

  for(ast_t* type : g->owned_types)
    ast_free_unattached(type);

  for(auto& entry : g->reified)
    ast_free_unattached(entry.second);

  delete g;
}

// True if something before this point can need the static type that v has now.
static bool needs_type(gcroots_t* g, Value* v)
{
  auto known = g->values.find(v);
  return !v->use_empty() ||
    ((known != g->values.end()) && (known->second.sites != g->sites.size()));
}

LLVMValueRef gcroots_set_type(gcroots_t* g, LLVMBuilderRef builder,
  LLVMValueRef value, ast_t* type, deferred_reification_t* reify, ast_t* expr,
  bool owns_type)
{
  if(owns_type)
    g->owned_types.push_back(type);

  if(needs_type(g, unwrap(value)))
    value = gcroots_new_name(g, builder, value);

  Value* v = unwrap(value);
  if(!isa<Constant>(v) && contains_pointer(v->getType()))
    g->values[v] = {type, reify, expr, g->sites.size()};
  return value;
}

LLVMValueRef gcroots_new_name(gcroots_t* g, LLVMBuilderRef builder,
  LLVMValueRef value)
{
  Value* v = unwrap(value);
  if(isa<Constant>(v) || isa<AllocaInst>(v) ||
    !contains_pointer(v->getType()) || (g->not_roots.count(v) > 0))
    return value;

  LLVMValueRef renamed = LLVMBuildFreeze(builder, value, "");
  g->renamed.push_back(WeakVH(unwrap(renamed)));
  return renamed;
}

LLVMValueRef gcroots_take_address(gcroots_t* g, LLVMBuilderRef builder,
  LLVMValueRef slot)
{
  LLVMValueRef address = LLVMBuildFreeze(builder, slot, "");
  g->renamed.push_back(WeakVH(unwrap(address)));
  gcroots_add_not_root(g, address);
  return address;
}

void gcroots_drop_names(gcroots_t* g)
{
  for(auto& name : g->renamed)
  {
    if(auto* renamed = cast_or_null<FreezeInst>((Value*)name))
    {
      renamed->replaceAllUsesWith(renamed->getOperand(0));
      renamed->eraseFromParent();
    }
  }
  g->renamed.clear();
}

bool gcroots_has_type(gcroots_t* g, LLVMValueRef value)
{
  return g->values.count(unwrap(value)) > 0;
}

void gcroots_add_slot(gcroots_t* g, LLVMValueRef slot, ast_t* type,
  deferred_reification_t* reify, bool owns_type)
{
  if(owns_type)
    g->owned_types.push_back(type);

  g->slots[unwrap(slot)] = {type, reify, nullptr, 0};
}

void gcroots_add_not_root(gcroots_t* g, LLVMValueRef value)
{
  g->not_roots[unwrap(value)] = true;
}

size_t gcroots_add_site(gcroots_t* g, LLVMValueRef call)
{
  g->sites.push_back({WeakVH(unwrap(call)), false, {}});
  return g->sites.size() - 1;
}

LLVMValueRef gcroots_site_call(gcroots_t* g, size_t site)
{
  return wrap((Value*)g->sites[site].call);
}

void gcroots_analyse(gcroots_t* g, LLVMValueRef fun)
{
  Analysis a;
  auto* f = unwrap<Function>(fun);

  for(size_t i = 0; i < g->sites.size(); i++)
  {
    if(auto* call = cast_or_null<Instruction>((Value*)g->sites[i].call))
    {
      a.site_of[call] = i;
      a.live_out[call->getParent()];
    }
  }

  auto track = [&](Value* value, const StaticType* slot_type)
  {
    a.index_of[value] = a.tracked.size();
    a.tracked.push_back({value, isa<AllocaInst>(value), slot_type});
  };

  for(auto& arg : f->args())
  {
    if(contains_pointer(arg.getType()))
      track(&arg, nullptr);
  }

  for(auto& block : *f)
  {
    for(auto& inst : block)
    {
      if(auto* slot = dyn_cast<AllocaInst>(&inst))
      {
        auto known = g->slots.find(slot);
        if(contains_pointer(slot->getAllocatedType()))
          track(slot, (known != g->slots.end()) ? &known->second : nullptr);
      } else if(contains_pointer(inst.getType())) {
        track(&inst, nullptr);
      }
    }
  }

  for(size_t i = 0; i < a.tracked.size(); i++)
  {
    if(a.tracked[i].is_slot)
      find_slot_live_out(a, i);
    else
      find_value_live_out(a, i);
  }

  for(auto& entry : a.live_out)
    visit_block(g, a, entry.first, entry.second);
}

bool gcroots_has_unknown(gcroots_t* g, size_t site)
{
  return g->sites[site].has_unknown;
}

size_t gcroots_live_count(gcroots_t* g, size_t site)
{
  return g->sites[site].live.size();
}

gcroots_live_t gcroots_live(gcroots_t* g, pass_opt_t* opt, size_t site,
  size_t index)
{
  Live& live = g->sites[site].live[index];
  pony_assert(live.value != nullptr);
  ast_t* type = live.type.type;
  if(live.type.reify != nullptr)
  {
    ast_t*& reified = g->reified[{type, live.type.reify}];
    if(reified == nullptr)
      reified = deferred_reify(live.type.reify, type, opt);
    type = reified;
  }

  return {wrap((Value*)live.value), live.is_slot, type, live.type.expr};
}

bool gcroots_used_before(gcroots_t* g, size_t site, size_t index)
{
  auto* call = cast<Instruction>((Value*)g->sites[site].call);
  Value* value = g->sites[site].live[index].value;
  Between between(value, call);
  SmallVector<Use*, 8> uses;
  SmallPtrSet<Value*, 8> parts;
  for(Use& use : value->uses())
    uses.push_back(&use);
  while(!uses.empty())
  {
    Use* use = uses.pop_back_val();
    auto* user = cast<Instruction>(use->getUser());

    // Taking a value apart doesn't use it, but using a part does.
    if(isa<ExtractValueInst>(user) || isa<InsertValueInst>(user))
    {
      if(parts.insert(user).second)
      {
        for(Use& part_use : user->uses())
          uses.push_back(&part_use);
      }
      continue;
    }

    auto* phi = dyn_cast<PHINode>(user);
    if(between.can_run((phi != nullptr) ?
      phi->getIncomingBlock(*use)->getTerminator() : user))
      return true;
  }
  return false;
}

static LoadInst* loaded_by(Value* value)
{
  while(auto* renamed = dyn_cast<FreezeInst>(value))
    value = renamed->getOperand(0);

  return dyn_cast<LoadInst>(value);
}

LLVMValueRef gcroots_loaded_from(LLVMValueRef value)
{
  LoadInst* load = loaded_by(unwrap(value));
  return (load != nullptr) ? wrap(load->getPointerOperand()) : nullptr;
}

bool gcroots_kept_by_slot(gcroots_t* g, size_t site, size_t index)
{
  LoadInst* load = loaded_by(g->sites[site].live[index].value);
  if(load == nullptr)
    return false;

  Value* slot = load->getPointerOperand();
  if(none_of(g->sites[site].live, [&](const Live& live)
    { return live.is_slot && (live.value == slot); }))
    return false;

  Between between(load, cast<Instruction>((Value*)g->sites[site].call));
  return none_of(slot->users(), [&](User* user)
  {
    auto* inst = cast<Instruction>(user);
    return !isa<LoadInst>(inst) && between.can_run(inst);
  });
}

LLVMBasicBlockRef gcroots_split_block(LLVMValueRef call)
{
  auto* inst = unwrap<Instruction>(call);
  BasicBlock* block = inst->getParent();
  BasicBlock* rest = block->splitBasicBlock(inst, "gc_ordinary");
  block->getTerminator()->eraseFromParent();
  return wrap(rest);
}
