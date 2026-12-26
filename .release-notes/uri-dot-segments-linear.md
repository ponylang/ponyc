## Fix `RemoveDotSegments` taking very long for a long path

The time that `RemoveDotSegments` took grew with the square of the length of the path. A path of a few megabytes took minutes. `NormalizeURI` and `ResolveURI` use it, so a long URI from someone else could keep your program busy.

The time now grows with the length of the path. The result is the same.
