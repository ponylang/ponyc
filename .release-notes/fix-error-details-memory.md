## Fix pony-lsp and other tools running out of memory on some compile errors

A compile error with many details (the lines that `ponyc` prints under `Info:`) could make pony-lsp use up all of your memory and crash. A value that doesn't fit a union of about ten interfaces was enough. The memory for an error doubled with each of its details. Each detail now takes the same small amount of memory. The same could happen in pony-lint and pony-agent-server, and in your own programs that use the `pony_compiler` library.

If you use the `pony_compiler` library, an `Error` in the `infos` of another `Error` now has empty `infos`. Before, it had copies of the details that came after it. All details are still in the `infos` of the error itself.
