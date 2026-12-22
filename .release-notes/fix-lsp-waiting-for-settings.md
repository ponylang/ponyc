## Fix pony-lsp not compiling anything for some editors

pony-lsp waits for the settings from your editor before it compiles. If your editor could tell pony-lsp that settings changed, but couldn't be asked for them, pony-lsp waited until you changed a setting. It now starts without settings in that case.

If you change `defines` or `ponypath` while your editor is running, pony-lsp now compiles your open files again. Before, you didn't see a difference until something else was compiled, for example because you saved a file. If you remove a setting, it no longer stays in effect.
