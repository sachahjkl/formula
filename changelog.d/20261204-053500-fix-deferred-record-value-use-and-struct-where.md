type: Fixed

**Resolve deferred records on value-position uses (polymorphic globals & type aliases).** Fixed a regression where a record deferred behind a slice or pointer field (such as `Table { recs: []Rec }` through a type alias `Rec :: a.Rec`) remained unlaid-out when subsequently used by value in `[N]Rec` inside a package-level polymorphic struct instantiation (`Window_Memory`), causing zero-sized array fields and overlapping offsets. Also added optional `where` clause parsing on polymorphic `struct` declarations in `src/parser/parser.fm`.
