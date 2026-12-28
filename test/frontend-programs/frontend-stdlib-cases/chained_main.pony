use "./pkg"

trait SC09Middle is SC09Base

primitive SC09Run is SC09Middle
  fun apply(out: _SyncOut) =>
    out.push("trait-default-body-aliased-use-chained", hello())
