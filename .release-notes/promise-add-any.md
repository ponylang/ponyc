## Fix `Promise.add` not waiting for both promises if a type is `Any`

`Promise.add` makes a promise that is fulfilled when two others are. If the type of a value was `Any val`, `Any tag` or an interface without methods, it was fulfilled as soon as one of the two was. In place of the missing value, you got an internal object of the `promises` package.

It now waits for both values, whatever their types are.
