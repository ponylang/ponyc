## Fix pony-lsp treating default values as part of the methods that use them

If a call left out an argument with a default value, pony-lsp treated the default value as a part of the method with the call, even though it's written where the parameter is declared. That caused several problems, and they no longer happen:

- The call hierarchy showed a call in the default value in the wrong method, at a position outside of it. The method that declares the parameter could be missing.
- The range of the method with the call could end in another method. Folding it hid too much, and the outline and the selection were wrong.
- Inlay hints between the call and the declaration were missing.

If you use the `pony_compiler` library, `AST.visit` no longer visits the default arguments that the compiler copied into a call. It still visits the default value of the parameter.
