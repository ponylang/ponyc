## Fix pony-lsp ranges that end before the capability of a lambda

If a lambda has a capability after its `}`, such as `{() => None } val`, pony-lsp ended the lambda before the capability. A method, field or type that ends with the lambda ended there too. You could see that in the outline, in folds, and when you expanded the selection. If you started at the capability, the selection didn't expand at all. Now the lambda and everything that ends with it include the capability, and you can expand the selection from there.
