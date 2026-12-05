# libponylto

LLVM optimization passes that run during link-time optimization.

The compiler (libponyc) emits per-package bitcode and hands it to lld for linking. lld runs the LTO optimization pipeline, and libponylto's passes run as part of that pipeline. They are a separate library because they execute inside the linker process, not inside the compiler.

lld loads the passes through LLVM's static plugin mechanism: `Extension.def` declares `HANDLE_EXTENSION(PonyLTO)`, which causes lld's pass-builder setup to call `getPonyLTOPluginInfo()` in `plugin.cc`. That function returns the plugin information, whose `RegisterPassBuilderCallbacks` adds each pass at the appropriate pipeline extension point.

## Passes

- **OptimizeGcCalls** and **LowerGcMaps** preserve the ordinary call for methods proved allocation-free and emit return-address maps for supported scalar calls on optimized Linux AMD64. Where a call needs local roots and has no native map, the caller passes a compiler-generated record. A caller with no local roots forwards its parent frame.

- **HeapToStack** (`heap_to_stack.cc`): Promotes `pony_alloc`, `pony_alloc_small` and `pony_alloc_small_shared_start` calls to stack allocations when the allocated object does not escape the function. Runs as a CGSCC pass so it sees the call graph after cross-module inlining.

- **CopyStackRoots** (`copy_stack_roots.cc`): Runs right after HeapToStack. Codegen passes each pointer root through a borrow (an inline asm call that hides the address from other passes) to the finishing call: the call to `gc_finish_roots` that finishes a collection. For a stack object whose address goes nowhere else, the pass gives the finishing call a borrow of a root copy: a copy of the object's stack slot, made just before the call. Later passes can then keep the object's fields in registers. The pass changes only the functions that codegen marks `pony.never_recurses`: an actor's Dispatch function and its handlers, including code inlined into them. The comment above `CopyStackRoots::run` gives the conditions and the reasons the root copy is correct.

- **InlineRemainingAllocPass** (`inline_remaining_alloc.cc`): Strips noinline from `pony_alloc`, `pony_alloc_small` and `pony_alloc_small_shared_start` and inlines the remaining call sites after HeapToStack has run. Those functions carry noinline (actor.c) so the CGSCC inliner preserves the call sites HeapToStack needs; this pass cleans up afterward.

- **NoAllocCheck** (`noalloc_check.cc`): Reports an error for each function marked `\noalloc\` that can allocate, send a message, create an actor, or make an FFI call or an indirect call. It follows calls into other functions. It runs after HeapToStack, so an allocation that HeapToStack moves to the stack does not count.

OptimizeGcCalls, NoAllocCheck, InlineRemainingAllocPass and LowerGcMaps run last, in that order, in both LTO modes. Full LTO runs them at the full-LTO-last extension point and ThinLTO runs them at the optimizer-last extension point, because lld's full-LTO pipeline doesn't call the optimizer-last extension point and its ThinLTO pipeline doesn't call the full-LTO-last extension point.
