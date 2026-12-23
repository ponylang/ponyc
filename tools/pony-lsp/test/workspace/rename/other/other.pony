"""
A package that `overrides.pony` uses.
"""
trait RenameInOtherPackage
  """
  A trait with a method that a class in another package overrides.
  """
  fun title(): String => "other package"
