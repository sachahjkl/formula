# Signed self-updater and Minisign 2 (`formula upgrade`)

`formula upgrade` installs the compiler, its standard library and its `formula:` sources from one signed release archive.
The compiler verifies the signature with `std:crypto/minisign2` and `std:crypto/slh_dsa`.

## Release platforms

The version module defines the three release platforms and maps the target operating system to its platform.
Linux amd64 and Darwin arm64 use a `.tar.gz` archive and a `formula` executable.
Windows amd64 uses a `.zip` archive and a `formula.exe` executable.
The package and updater use the native platform. The signing command takes a platform explicitly and defaults to Linux amd64.

`formulatool test-step upgrade` runs the same native test as the `self_tool` suite step.
It uses `build/formula` and the running `formulatool`. It does not need the bootstrap or a network connection.
The test defines its own archive name and format for each host. It checks refusal of the other platform names and archive format.
The test renders both manifest versions from `formula.lpf.in`. Include this template in the Darwin development archive.

## Why Minisign 2 (`SLH-DSA-SHA2-128s`)

- **Post-quantum and hash-based.** `SLH-DSA-SHA2-128s` (NIST FIPS 205, adopted by `minisign 2.0.0`) relies solely on SHA-256. It needs no elliptic-curve arithmetic, no big-integer modular math, and no lattice assumptions.
- **Compact embedded public key.** A Minisign 2 public key is 32 bytes (`base64("SL" || key_id[8] || pk[32])`, 56 characters starting with `U0`), matching Ed25519's copy-and-paste footprint.
- **Signed trusted comment binds release identity.** Minisign 2 signs `SHA256(archive_bytes) || trusted_comment` under FIPS 205 context `"minisign"`. Putting `file:`, `version:`, and `platform:` inside `trusted_comment` prevents downgrade replays, cross-platform swaps, and asset redirection without a separate manifest file.
- **Wire compatible with `jedisct1/minisign 2.0.0`.** Archives signed by `formulatool sign` verify under upstream `minisign -V`, and archives signed by upstream `minisign -S` verify under `std:crypto/minisign2` and `formula upgrade`.

## Verification order

Verify the archive before extraction. Verify the staged files before replacing the installed files.

1. Reject read-only Nix store installations (`/nix/store/...`) with a direct message to update via Nix.
2. Require a valid embedded public key (`FORMULA_UPDATE_PUBKEY`, or explicit `--public-key` for offline/custom tests).
3. Fetch or load the release archive (`formula-<ver>-<platform>.tar.gz` on Linux and Darwin, `.zip` on Windows) and its detached `.minisig2` signature.
4. Verify the Minisign 2 `SLH-DSA-SHA2-128s` signature against the embedded key (`key_id` and 32-byte `pk`).
5. Parse the cryptographically verified `trusted comment` (`timestamp:<unix>\tfile:<name>\tversion:<ver>\tplatform:<platform>`) and check:
   - `file:` equals the exact expected archive filename for the target version and host platform;
   - `platform:` equals the host platform (`linux-amd64`, `windows-amd64` or `darwin-arm64`);
   - `version:` equals the target release version and is strictly newer than the running compiler version (or equal when `--force` is passed; downgrades are refused).
6. Reserve the installation and check for structured source files. Then extract into a private folder on the same filesystem. Reject `..`, absolute paths and symlinks.
   Use `std:compress/gzip` and `std:archive/tar` on Linux and Darwin, and `std:archive/zip` on Windows.
7. Require the compiler, `library/` and `src/driver/main.fm`. Run the staged compiler with `--version`.
   Match its entire release number with the same version line parser as the package command. Build metadata identifies a build of that release.
8. Replace `library/`, the Formula LPF manifest if eligible, `src/` and the executable in that order.
   On failure, restore the previous installation in reverse order.
9. Print an empty line, then one last line, `What changed: https://formula.modus.systems/changelog#<version>`: the section of the installed version on the changelog page ([../infrastructure/documentation.md](../infrastructure/documentation.md), "The changelog page"; scene 8 of [recordings.md](recordings.md)).

## Installation ownership

The installer once removed existing `library.old`, `src.old` and `.formula-upgrade-stage` directories.
On Windows, even `formula --version` removed a file named after the executable with an `.old` suffix.
Names alone cannot establish ownership. No compiler startup command cleans up a previous upgrade.

Create the empty directory `.formula-upgrade-lock` in the installation with one exclusive directory creation.
If that name exists, stop before extraction. It can belong to another writer or an interrupted operation.
Use a unique `.formula-upgrade-*` directory for this invocation. Keep the extracted tree and the previous files in separate subdirectories.
Resolve all paths and check the types of the targets before moving any file.

Under the reservation, check `compiler.fms` and `compiler.fms.blake3` with `lstat` before staging.
Either name can belong to a modified project. Even one entry or a dangling symbolic link blocks an in-place upgrade.
Stop if either inspection fails for a reason other than a missing entry. Release the reservation on refusal.
Preserve the files and tell the user to extract the new structured archive into a separate directory.
`--force` cannot override this protection. `--check` does not reserve or change the installation.

The optional manifest lives at `share/lpf/providers/formula.lpf`. Check each path component under the installation and staging roots without following links.
The package writer and installer share this path in the version module. Tests use an independent path to check the package layout.
Read through the end of each regular file. Reject a size change or a file above the 16 KiB discovery limit.
Use only the signed manifest as the reference. Its single `version` field must match the signed release.
Substitute the running release in that field for comparison. Replace the installed file only if every byte matches the result.
Leave missing, changed or unreadable manifests in place. This includes manifests with a locally changed version field.
Leave the shared directories, other providers and examples in place.

Each rename is atomic. The set of renames is not atomic. Keep other readers and writers out of the installation during replacement.
On Linux and Darwin, replace the executable with one rename. On Windows, move the executable aside first because it can still be running.
On failure, move installed entries back to staging before restoring their predecessors. Never overwrite an unexpected entry during restoration.
If restoration fails, keep the work directory and the reservation. Report the path for manual recovery.
If the process stops, inspect the current installation and the saved files before removing a stale reservation.

After success or complete restoration, remove only this invocation's work directory and release its reservation.
If Windows keeps an executable open, report the remaining directory for removal after the process exits.
Cleanup failure after installation must not trigger rollback of a working release.

An invalid archive only tests the checks before installation. To test rollback, the version probe in the test fixture
can move its own staged source tree aside. Publication then fails after the new library and manifest replace the old ones.
The previous library, manifest, source tree, executable and unrelated files must remain byte-identical after this failure.

## Transport

- Linux and Darwin use `std:net/http` for `http://` URLs and system `curl` for `https://` URLs.
- Windows uses `curl.exe` for both schemes. Minisign 2 verifies the release independently of the transport.
- `--from-file <archive> [--signature <archive.minisig2>]` installs an offline verified archive with no network access.

The discovery response and the download can refer to different releases. A valid signature alone cannot reveal this discrepancy.
The loopback test announces a newer version and serves a different signed archive at the requested paths.
Reject that archive before reserving the installation. A local file without an explicit version takes its version from its signature.

## Key and release tooling

- The version module defines `FORMULA_UPDATE_PUBKEY` for the updater and the release verifier.
  The release verifier uses this key independently of the key reported by the signing command.
- The package command, release verifier and updater use the same rule for archive names.
  A stable alias and its versioned archive contain the same bytes. Each needs its own signature because the signed comment includes the filename.
  Only the versioned ordinary archive can update an installation. Its signed version must match the requested or discovered version.
- `formulatool keygen` generates an OS-random `SLH-DSA-SHA2-128s` Minisign 2 keypair (`minisign2.pub` and a `0600` hex secret key for `FORMULA_SIGNING_KEY`).
- `formulatool sign` signs a release archive with the bound trusted comment and self-verifies the result.
- `formulatool verify` verifies any file and `.minisig2` signature against a Minisign 2 public key.
  With `--release --version <X.Y.Z> --platform <platform>`, it uses the embedded key and checks the signed filename, version and platform.
  The verifier and updater parse the trusted comment with the same procedure.
- A manual run of `.github/workflows/release.yml` checks the archive checksums and compares each stable name with its versioned counterpart.
  This run covers Darwin arm64, Linux amd64 and Windows amd64 without a signing key or a GitHub Release.
- A release tag must match the packaged version. The signing step requires `FORMULA_SIGNING_KEY`.
  Publication starts only after release verification succeeds for every stable and versioned archive, including the structured packages.

## Refused alternatives

- **Unsigned SHA-256 checksums alone.** A compromised mirror, CDN, or GitHub token can replace both archive and `.sha256` together.
- **Spawning external `minisign` to verify.** Users install the portable `formula` archive without `minisign` installed; verification belongs inside `std:crypto/minisign2` and the compiler binary.
- **Updating only the executable.** The compiler, `std:` modules and `formula:` sources must come from the same release.
