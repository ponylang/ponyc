"""
Types in a separate package for testing stores into structs.
"""

class Payload
  let x: U64

  new create(x': U64) => x = x'

struct Holder
  var payload: Payload

  new create(payload': Payload) => payload = payload'

  fun ref set(payload': Payload) => payload = payload'
