# Updates: the installer, run in place

FlowLock updates itself the way the Windows apps people already use do it. It
downloads the new installer, checks it, runs it silently, and the app comes back
as the new version. The install replaces the copy that is already on the PC, so
there is never a second copy of the app anywhere and nothing to explain when it
fails: a refused or failed install leaves the app that is there untouched.

Two things start a check, and both end in the same place:

- the automatic check at every start, which applies a newer version by itself
  and never runs while a game is detected;
- **Check for updates** in About or Settings, which is the same check on demand
  and shows what it found before anything is downloaded.

## The feed

`/flowlock/version.json` on the site:

```json
{
  "version": "2.0.2",
  "file": "/downloads/FlowLock-2.0.2-setup.bin",
  "size": 5355674,
  "sha256": "…",
  "sig": "…",
  "published": true
}
```

`size`, `sha256` and `sig` are required. `sig` is an ECDSA P-256 signature over
the SHA-256 of the file, made with the release key whose public half is compiled
into the app. A feed that names a version with a missing or mismatching
signature is refused, and the version already installed keeps running.

The check is never answered from a cache: the request carries `?t=<tick>`, asks
for no caching, and turns WinHTTP's own cache off for the request, so pressing
Check a minute after a release is published finds it.

## The install

1. Download to a temporary file, following the feed's `file`.
2. Check the size, then the SHA-256, then the signature. A truncated download or
   a file that is not ours stops here with nothing changed.
3. Check the hash again immediately before running it, so what runs is the file
   that was verified in this session.
4. Start the installer silently with the app's own path, and quit. The installer
   closes the app, replaces it in place, and starts the new build, which opens
   with the settings, the rules and the history the person already had.
5. If the install cannot start or the installer refuses, the app that is
   installed is untouched and starts as it was. The About row says the update
   did not install and that the current version still works, and the next check
   tries again.

A per-machine install under Program Files raises the ordinary Windows elevation
prompt, exactly as installing it by hand does.

## What it costs

The installer carries the OpenVPN client, the adapter driver package and the
relay seed, so it is a few megabytes rather than the app's own couple of
megabytes. That is the price of one file that installs in place, and it is what
these updaters do. The compression setting is the strongest Inno offers, and the
number published in the feed is the number a person actually downloads.

## CI

`build.yml` builds the installer, then runs `--update-selftest` against a feed
that names it: a good file installs, a file whose hash or signature does not
match is refused with the installed app untouched. A tag publishes
`FlowLock-<v>-setup.exe` and `SHA256SUMS.txt`.

The feed is signed in CI only when the repository secret `FLOWLOCK_RELEASE_KEY`
is set (base64 PKCS#8 DER of the P-256 release key). Without it the staged feed
is left with `published: false`, and nothing installed picks it up.
