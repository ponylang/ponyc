use l = "lib"

primitive SC02Helper
  fun name_sc02(): String => "main's Helper"

primitive _SC02Secret
  fun name_sc02(): String => "main's _Secret"

class SC02Box
  fun name_sc02(): String => "main's Box"

trait SC02T2 is l.SC02T

class SC02C is l.SC02T
  new create() => None

class SC02D is SC02T2
  new create() => None

primitive SC02Run
  fun apply(out: _SyncOut) =>
    out.push("default-method-literal-names-from-another-package", SC02C.all())
    out.push("default-method-literal-names-from-another-package", SC02D.all())
    out.push("default-method-literal-names-from-another-package", SC02C.default_argument())
    out.push("default-method-literal-names-from-another-package", SC02D.default_argument())
    out.push("default-method-literal-names-from-another-package", SC02D.pair())
