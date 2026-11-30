// lib's public alias PubChain names its private _H through the private alias
// _Inner, and the public alias PubTuple names its private _J inside a tuple.
// Both make the private type usable from main. Expects "lib._H" then
// "lib._J".
use l = "lib"

actor Main
  new create(env: Env) =>
    env.out.print(l.MakeH().name())
    (let j, _) = l.MakeJ()
    env.out.print(j.name())
