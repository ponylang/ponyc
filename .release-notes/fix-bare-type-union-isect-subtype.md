## Fix bare types being accepted as union or intersection types

Bare types, such as bare lambdas, have no runtime type descriptor and cannot be used as union or intersection types. Previously, `ponyc` accepted a bare type as a union or intersection type in some type-checking paths, including returning a bare lambda from an `iftype` branch and assigning a tuple containing a bare lambda to `(((@{(U32): U32} | U32), U32) | String)`.

`ponyc` now rejects bare types as union or intersection types in those type-checking paths.
