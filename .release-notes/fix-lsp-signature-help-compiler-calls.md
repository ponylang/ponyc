## Fix signature help in pony-lsp for partial applications and default values

Signature help showed a constructor that isn't in your code, such as `new create($1$2: U32 val, $1$3: Adder ref)`, while you wrote the arguments of a partial application like `adder~add(1)`. It now shows `add`. You could also get such a constructor on `adder` in `adder~add()` and on an object literal without fields. There, you now get the call around it, if there is one.

A call that leaves out all of its arguments, such as `add()` when every parameter has a default value, had no signature help. Now it does.

With the cursor on a default value in the declaration of a method, you could get the signature of that method, as if you were calling it. That no longer happens.
