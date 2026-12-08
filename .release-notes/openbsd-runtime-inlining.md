## Fix runtime functions not inlining into Pony programs on OpenBSD

ponyc merges the runtime into each program so that it can inline runtime functions, such as object allocation and the garbage collector's poll, into your code. On OpenBSD, runtime functions were not inlined into your code, so programs made a function call each time they allocated an object or polled the garbage collector. Runtime functions now inline into Pony code on OpenBSD as they do on other platforms.
