#include "noalloc_records.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <set>
#include <tuple>

namespace pony {

static std::atomic<NoAllocRecord*> records{nullptr};

std::string noalloc_error(const std::string& name, const char* found,
  const std::string& target, bool in_default)
{
  std::string msg = "function '" + name +
    "' is marked \\noalloc\\ but performs " + found;

  if(!target.empty())
    msg += " in '" + target + "', which a virtual call can run";

  if(in_default)
    msg += ". A call that omits arguments runs the default arguments, and "
      "converts the other arguments and the result. None of that is "
      "allowed to allocate here. If a default argument allocates, write "
      "the argument in the call";

  return msg;
}

void add_noalloc_record(std::unique_ptr<NoAllocRecord> record)
{
  NoAllocRecord* added = record.release();
  added->next = records.load(std::memory_order_relaxed);

  while(!records.compare_exchange_weak(added->next, added,
    std::memory_order_release, std::memory_order_relaxed))
  {}
}

namespace {

bool comes_before(const NoAllocFunction* a, const NoAllocFunction* b)
{
  auto key = [](const NoAllocFunction* function)
  {
    std::vector<std::tuple<std::string, std::string, bool>> calls;

    for(auto& call : function->calls)
      calls.push_back({call.list, call.callee, call.in_default});

    return std::make_tuple(std::string((function->found != nullptr) ?
      function->found : ""), function->in_default, std::move(calls));
  };

  return key(a) < key(b);
}

// The containers are sorted, so that the result doesn't depend on the order of
// the records.
class RecordCheck
{
public:
  explicit RecordCheck(const std::vector<std::unique_ptr<NoAllocRecord>>& all);

  std::vector<std::string> errors() const;

private:
  // LTO can make several versions of a function. They have the same symbol
  // here, and can be in different records.
  typedef std::vector<const NoAllocFunction*> versions_t;

  struct Target
  {
    std::string name;
    // Nullptr if there's no record of the function.
    const versions_t* versions;
  };

  std::map<std::string, versions_t> functions;
  // The functions in each list, by symbol.
  std::map<std::string, std::map<std::string, Target>> lists;

  // The error for `root`, or an empty string.
  std::string error(const NoAllocFunction& root) const;
};

RecordCheck::RecordCheck(
  const std::vector<std::unique_ptr<NoAllocRecord>>& all)
{
  for(auto& record : all)
  {
    for(auto& function : record->functions)
      functions[function.symbol].push_back(&function);

    // Several modules can have a list with the same name, and a function can
    // have several names in it.
    for(auto& targets : record->targets)
    {
      auto& list = lists[targets.list];

      for(auto& [symbol, name] : targets.functions)
      {
        Target& target = list.insert({symbol, {name, nullptr}}).first->second;
        target.name = std::min(target.name, name);
      }
    }
  }

  for(auto& entry : functions)
    std::sort(entry.second.begin(), entry.second.end(), comes_before);

  for(auto& list : lists)
  {
    for(auto& [symbol, target] : list.second)
    {
      auto it = functions.find(symbol);

      if(it != functions.end())
        target.versions = &it->second;
    }
  }
}

std::string RecordCheck::error(const NoAllocFunction& root) const
{
  struct Todo
  {
    const NoAllocFunction* function;
    // The name of the function that the call in the code of `root` runs, or
    // empty for `root`.
    std::string target;
    bool in_default;
  };

  std::vector<Todo> work = {{&root, {}, false}};
  std::set<const versions_t*> seen_functions;
  std::set<std::string> seen_lists;

  while(!work.empty())
  {
    Todo todo = std::move(work.back());
    work.pop_back();

    if(todo.function->found != nullptr)
      return noalloc_error(root.symbol, todo.function->found, todo.target,
        todo.in_default || todo.function->in_default);

    for(auto& call : todo.function->calls)
    {
      bool in_default = todo.in_default || call.in_default;

      auto add = [&](const Target& target)
      {
        if((target.versions == nullptr) ||
          !seen_functions.insert(target.versions).second)
          return;

        for(const NoAllocFunction* function : *target.versions)
          work.push_back({function,
            todo.target.empty() ? target.name : todo.target, in_default});
      };

      auto list = lists.find(call.list);

      if(list == lists.end())
        return noalloc_error(root.symbol, "a virtual call that can allocate",
          todo.target, in_default);

      auto target = list->second.find(call.callee);

      if(target != list->second.end())
      {
        if(target->second.versions == nullptr)
          return noalloc_error(root.symbol, "a virtual call that can allocate",
            todo.target, in_default);

        add(target->second);
      } else if(seen_lists.insert(call.list).second) {
        // LTO didn't find out which function the call runs, or it's a function
        // that the list doesn't have, so it could be any of the list.
        //
        // If there's no record of a function, LTO removed it, because nothing
        // can run it.
        for(auto& target : list->second)
          add(target.second);
      }
    }
  }

  return {};
}

std::vector<std::string> RecordCheck::errors() const
{
  std::set<std::string> sorted;

  for(auto& entry : functions)
  {
    for(const NoAllocFunction* function : entry.second)
    {
      std::string text;

      if(function->is_noalloc)
        text = error(*function);

      if(!text.empty())
        sorted.insert(std::move(text));
    }
  }

  return {sorted.begin(), sorted.end()};
}

} // anonymous namespace

std::vector<std::string> noalloc_errors()
{
  std::vector<std::unique_ptr<NoAllocRecord>> all;
  NoAllocRecord* record = records.exchange(nullptr, std::memory_order_acquire);

  while(record != nullptr)
  {
    all.emplace_back(record);
    record = record->next;
  }

  return RecordCheck(all).errors();
}

} // namespace pony
