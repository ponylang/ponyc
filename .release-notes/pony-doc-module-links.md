## Fix MkDocs links to Pony modules and source files with punctuation in their names

If a module directory was named `fruit#1`, links to its types in the generated MkDocs site could take you to the wrong page. The browser treated everything after `#` as a fragment.

`pony-doc` now encodes paths in the MkDocs links it generates to module, type and source pages. A link to `Apple` uses `fruit%231-Apple.md`. Source links keep the line number after the path. The filenames stay the same.
