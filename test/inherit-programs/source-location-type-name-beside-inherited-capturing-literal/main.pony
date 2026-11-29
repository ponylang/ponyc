// C inherits T.mk from t.pony, whose object literal captures a local. That
// literal is one anonymous type, $1$1, so the literal in Main must report its
// type name through __loc as $1$2.
class C is T
actor Main
  new create(env: Env) =>
    C.mk()
    let o = object val fun n(): String => __loc.type_name() end
    env.out.print(o.n())
