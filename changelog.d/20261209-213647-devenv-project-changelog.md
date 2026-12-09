type: Changed

**`std:devenv/project` reads a changelog in the form of `trame:changelog`**: `changelog_parse` names each line that breaks the form, `changelog_write` writes the canonical file, `changelog_assemble` adds a version from the fragments with its link, and `changelog_html` and `changelog_atom` give the body of a changelog page and its feed. `fragment_parse` takes the name of the fragment and reports each rule that it breaks, on its line, instead of the first one.
