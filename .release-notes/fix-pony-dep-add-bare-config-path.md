## Fix `pony-dep add` failing on bare config filenames

Previously, running `pony-dep add` with a config file that had no directory component (such as `dep.conf` instead of `./dep.conf`) failed with `error: cannot create output directory: dep.conf/.pony-dep-add-<name>` when the file already existed. When the file did not exist, `pony-dep add` created a directory named `dep.conf` and then failed with `error: cannot read config file: dep.conf`.

`pony-dep add` now treats bare config filenames as files in the current working directory, matching `./dep.conf`.
