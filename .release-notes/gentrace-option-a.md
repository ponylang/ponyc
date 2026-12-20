## Tracing a boxed tuple from C is no longer guaranteed to trace its elements

C code that traces Pony objects through `pony_traceknown`, `pony_traceknown_routed`, `pony_traceunknown` or `pony_traceunknown_routed` could pass a boxed tuple, such as a tuple held as an `Any val`, with a mutable or immutable mode, and the runtime traced the tuple's elements. That trace is no longer guaranteed to reach the elements: it can keep only the box alive, and a debug runtime can abort on a mutable or immutable trace of a boxed tuple that holds objects.

C code has no supported way to find a boxed tuple's elements, so C code that can be handed a boxed tuple must trace it as opaque. C code that holds the element objects itself, for example because Pony code passed them to it, keeps them alive by tracing each one. An element that is itself a boxed tuple is traced the same way: as opaque, with each of its own elements traced.

Before, C code could keep a tuple's elements alive by tracing the box:

```c
pony_traceunknown_routed(ctx, box, PONY_TRACE_IMMUTABLE);
```

Now it traces the box as opaque and each element object itself:

```c
pony_traceunknown_routed(ctx, box, PONY_TRACE_OPAQUE);
pony_traceunknown_routed(ctx, element, PONY_TRACE_IMMUTABLE);
```
