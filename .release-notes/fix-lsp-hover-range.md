## Fix pony-lsp hover marking the wrong text

If you hovered over the `U32` in `U32(1)`, your editor marked `U32(1)`. For the `None` in `do None end`, it marked `None e`, and a longer name was only marked in part. The variable of a `with` and the parameter types of a lambda type had the same problem. Now it's the whole name and nothing else.
