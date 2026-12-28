#ifndef LIBPONYLTO_NOALLOC_RECORDS_H
#define LIBPONYLTO_NOALLOC_RECORDS_H

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace pony {

// The check of \noalloc\ functions in a ThinLTO link. LTO optimizes each module
// by itself, in parallel, and only then is it known which calls through a
// vtable are left. What such a call runs is often in another module. So
// NoAllocCheck makes a NoAllocRecord for each module, and noalloc_errors looks
// at all of them after the link.

// A call with PONY_ATTR_RECORDED_CALL that is left after LTO.
struct NoAllocCall
{
  // The value of the attribute.
  std::string list;
  // The symbol of the function that LTO found out the call runs. Empty if the
  // call still goes through a vtable.
  std::string callee;
  // Whether a default argument runs on the way to the call.
  bool in_default;
};

// A function that NoAllocCheck starts at.
struct NoAllocFunction
{
  std::string symbol;
  // Whether it's a \noalloc\ function. If not, a call through a vtable can run
  // it.
  bool is_noalloc;
  // What the function does that a \noalloc\ function can't do, or nullptr. It
  // doesn't include what `calls` run.
  const char* found;
  // Whether a default argument runs on the way to `found`.
  bool in_default;
  // Empty if `found` isn't nullptr.
  std::vector<NoAllocCall> calls;
};

// One entry of PONY_MD_CALL_TARGETS.
struct NoAllocTargets
{
  std::string list;
  // The symbol of each function and the name that codegen gave it.
  std::vector<std::pair<std::string, std::string>> functions;
};

struct NoAllocRecord
{
  std::vector<NoAllocFunction> functions;
  std::vector<NoAllocTargets> targets;
  NoAllocRecord* next = nullptr;
};

// The text of the error for a \noalloc\ function. `target` is the name of the
// function that a virtual call can run and that does what `found` says, or
// empty.
std::string noalloc_error(const std::string& name, const char* found,
  const std::string& target, bool in_default);

// Any thread can call this.
void add_noalloc_record(std::unique_ptr<NoAllocRecord> record);

// Takes all records that were added and returns the errors that they give, in
// an order that doesn't depend on the order of the records. No thread can add a
// record during this call.
std::vector<std::string> noalloc_errors();

} // namespace pony

#endif
