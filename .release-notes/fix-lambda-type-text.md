## Fix lambda types missing their type parameters in errors

If a lambda or a lambda type had type parameters, compiler errors showed it without them. For example, an error showed `{[X: Any val](X): X} val` as `{(X): X} val`, so nothing told you what `X` is. Errors now show the type parameters, with their constraints and default types.

A lambda type inside another lambda type was shown as `lambdatype`. Errors now show the whole type. For a lambda, they also show the capability of its receiver, as in `{ref(U8)}`.

Hover and signature help in pony-lsp and the documentation from pony-doc had the same problems. They're fixed there too.
