use "files"

primitive ExternalInclude
  """
  Generate local pages for external modules.
  """

primitive ExternalLink
  """
  Link to published documentation for external modules.
  """

primitive ExternalOmit
  """
  Show external types as text.
  """

type BackendCapability is (ExternalInclude | ExternalLink | ExternalOmit)
  """
  A feature that a documentation backend can provide.
  """

trait Backend
  """
  Generates documentation output from a `DocProgram` IR.
  """
  fun capabilities(): Array[BackendCapability] val
    """
    The features this backend supports. The CLI checks this list before
    extraction. Calling `Extractor.apply` directly includes imported modules.
    """

  fun generate(
    program: DocProgram box,
    output_dir: FilePath,
    include_private: Bool)
    ?
  =>
    """
    Generate documentation for the given program.
    """
    None
