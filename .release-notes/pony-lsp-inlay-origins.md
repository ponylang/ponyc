## Fix missing and misplaced inlay hints in pony-lsp

If you put a comment or a line break between a variable name and its type, pony-lsp could show the type twice. It could also repeat a capability you wrote or put a hint inside a comment. The editor now shows the types and capabilities you left out. It also shows the default `None` return type on functions without a body.
