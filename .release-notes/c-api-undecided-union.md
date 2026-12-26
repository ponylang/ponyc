## Report a `\c_api\` method with a union that can't be compiled

`ponyc` can't compile some unions of tuples, because it can't decide whether they are stored as a tuple. If a parameter or the result of a method in a `\c_api\` type was such a union, and the method wasn't exported because of another type, such as a tuple parameter, you got no error. The method was left out of the C header, and nothing told you about the union.

`ponyc` now reports the error, even if another type keeps the method from being exported.
