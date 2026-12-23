# Updates: two downloads, one swap

FlowLock updates itself in place. Since 1.5.2 that has meant downloading the
whole installer and running it silently. The installer carries the OpenVPN
client, the adapter driver package and the relay seed, which is why it is around
5 MB for a build whose own files are a couple of megabytes.

A release now publishes a second asset: `FlowLock-App-<version>.zip`, the files
the installer puts in the app folder and nothing else (FlowLock.exe,
WinDivert.dll, WinDivert64.sys, LICENSE, README.md, relays-seed.txt). The app
downloads that, unpacks it beside the install folder, proves it starts, and
swaps it in. The installer is only fetched when a release has no app zip, or when
the swap could not be completed.

## The feed

`/flowlock/version.json` on the site, unchanged in shape, plus an optional block:

```json
{
  "version": "1.9.0",
  "file": "/downloads/FlowLock-1.9.0-setup.bin",
  "size": 5244126,
  "sha256": "…",
  "sig": "…",
  "published": true,
  "app": {
    "file": "/downloads/FlowLock-App-1.9.0.zip",
    "size": 1300000,
    "sha256": "…",
    "sig": "…"
  }
}
```

Both files carry their own SHA-256 and their own ECDSA P-256 signature over that
hash, made with the release key whose public half is compiled into the app. An
app entry without a signature is ignored, and a signature that does not match is
a hard stop: the installer path is tried instead.

A build older than this change (1.6.1, 1.7.0, 1.8.0 without it) reads `file`,
`size`, `sha256` and `sig` exactly as before and takes the installer. Nothing
about the old path changed.

The check is never answered from a cache: the request carries `?t=<tick>`, asks
for no caching, and turns WinHTTP's own cache off for the request. Pressing
"Check for updates" a minute after a release is published finds it.

## The swap

`src/core/appupdate.cpp`, driven by `src/core/update.cpp`:

1. Unpack into `<install folder>\.fl-update-<version>` (same volume, so every
   move below is a rename).
2. Run `<stage>\FlowLock.exe --probe-version=<file>` and require exit 0 and the
   version the feed named. A truncated download or a zip of something else stops
   here, with the install folder untouched.
3. Plan the moves: only the allowlisted names above, and only files whose bytes
   differ. WinDivert64.sys is held by the loaded driver, so an unchanged copy is
   never rewritten.
4. Write `%ProgramData%\FlowLock\update\pending.json` (version, folder, files,
   the caller's command line and pid), then start the guard.
5. Rename each target to `<name>.fl-old`, then the staged file into place. A
   failure at any step unwinds every file already moved, deletes the record, and
   the caller falls back to the installer.
6. The app quits. The guard waits for it, starts the new build, and watches for
   the record to disappear. The new build deletes it once its window is up,
   which is what lets the previous copies go.
7. If the record is still there after 60 s, or the new build exits, the guard
   puts the previous files back, writes `update-failed.json`, and starts the
   build the user already had. The About tab says the update did not install.

If the install folder is not writable from the running process (a per-machine
install under Program Files), the same swap runs in an elevated copy of the app
(`--apply-update`), not a failure.

## The row

About → Updates shows the version, what the next update will download and how
big it is, before it starts; a progress bar while it does; and, on failure, that
the update did not install and the current version still works. "Check for
updates" runs a fresh check; "Install now" applies what it found. The automatic
check at every start still applies a newer build by itself, except under a game.

## CI

`build.yml` builds the zip after the installer, refuses it if it is not smaller
than the installer, unpacks it and compares it against `dist/FlowLock`, then runs
`--app-update-selftest` (unpack, prove, swap, keep the previous copy, refuse a
non-program, roll back) and `--update-selftest` against a feed that carries an
app block. A tag publishes `FlowLock-<v>-setup.exe`, `FlowLock-App-<v>.zip` and
`SHA256SUMS.txt` covering both.

The feed is signed in CI only when the repository secret `FLOWLOCK_RELEASE_KEY`
is set (base64 PKCS#8 DER of the P-256 release key). Without it the staged feed
is left with `published: false`, exactly as it is today, and nothing installed
will pick it up.
