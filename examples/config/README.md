# Read and convert settings

Run these commands from the root of the repository or the extracted Formula archive.
Both [services.conf](services.conf) and [services.variables](services.variables) contain the same six settings.

```sh
formula run examples/config/src main examples/config/services.conf network.tls.provider
formula run examples/config/src main examples/config/services.conf -- --variables
formula run examples/config/src main examples/config/services.variables -- --flat
formula run examples/config/src main examples/config/services.variables -- --prefs
```

The first command prints `openssl`. The other commands write the converted text to standard output.
The `--` separator passes the following option to the example. Without an option, the example writes dotted keys.
The example never loads a provider or changes a file.

## Choose a syntax

- In a flat file, write `network.tls.provider = openssl`. The first `=` separates the name and value.
- In a grouped file, write `:/network/tls` on its own line. Write `provider openssl` on the next line.
  Each header replaces the full group path. Use `:/` for the root.

Use lowercase ASCII letters, digits, `_` and `-` in each name. Indentation has no effect.
Each full key must be unique. For an empty value, write `title =` or a bare `title` in a group.
In a group, `title = hello` gives the literal value `= hello`.

The reader trims outer whitespace. It keeps internal spaces, quotes, backslashes, `#` and `=` in the value.
Start a comment on a separate line with `#`. Conversion preserves the order of settings and discards comments and alignment.

## Use the values

[The program](src/main.fm) uses `std:encoding/config` for both syntaxes.
The document owns the text. A lookup returns the entry and a Boolean that indicates whether the key exists.
If parsing fails, the program prints the file name, line number and reason to standard error.

`--prefs` writes a `wbprefs 1` profile for Trame. The application registers the keys and checks their types and ranges.
Only the application decides when to load a provider and bind a service.
