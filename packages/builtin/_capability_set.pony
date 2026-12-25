interface tag _CapabilitySet
  """
  The compiler's type for a capability set without a type in a constraint or an
  `iftype` condition, such as the `#send` in `[A: #send]`. Unlike `Any`, it puts
  no upper bound on the type argument, so it accepts a `\nosupertype\` type too.
  """
