## Fix pony-lsp call hierarchy showing the wrong caller

The call hierarchy in pony-lsp showed a call in a lambda as a call by `apply` in a type like `$1$6`, which isn't in your code. The caller is now the method that you wrote the lambda in, and the calls in the lambda are in the outgoing calls of that method.

A call in the initializer of a field of a class, actor or struct was shown as a call in a constructor. The caller is now that type.

The methods of an object literal had a generated type name too. It's now `object literal`, also in the type hierarchy.
