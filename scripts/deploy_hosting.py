#!/usr/bin/env python3
"""Publish the site to Firebase Hosting with an access token, not firebase-tools.

Why this exists: the deploy job authenticates to Google with workload identity
federation, and firebase-tools will not take the external-account credentials
file that google-github-actions/auth writes. It answers "Failed to authenticate,
have you run firebase login?" and the site never moves. This talks to the
Hosting REST API directly with the access token the same action already hands
us, so the deploy needs no key, no refresh token and no hand-run session.

The four calls are the ones the CLI makes: create a version, tell the service
which files it is about to receive, upload the ones it asks for, then release
the version to the live channel.

Modes:
  stage  create the version and upload the files, do not release. Nothing a
         visitor sees changes. This is what proves the path before a tag.
  live   the same, then release to the live channel.

Usage:
  deploy_hosting.py --dir site --site vyron-gg --project vyron-85e29 --mode live
The access token is read from GOOGLE_OAUTH_ACCESS_TOKEN.
"""
import argparse
import hashlib
import json
import os
import sys
import urllib.error
import urllib.parse
import urllib.request

API = "https://firebasehosting.googleapis.com/v1beta1"

# What firebase.json in the site repo ignores. The site publishes from the
# repository root, so the same files are skipped here; the API would happily
# accept a firebase.json in the public folder otherwise.
IGNORED_NAMES = {"firebase.json", ".firebaserc"}


def token():
    t = os.environ.get("GOOGLE_OAUTH_ACCESS_TOKEN", "").strip()
    if not t:
        sys.exit("no access token: set GOOGLE_OAUTH_ACCESS_TOKEN")
    return t


def call(method, url, body=None, raw=None, content_type="application/json"):
    data = None
    if raw is not None:
        data = raw
    elif body is not None:
        data = json.dumps(body).encode()
    req = urllib.request.Request(url, data=data, method=method)
    req.add_header("Authorization", "Bearer " + token())
    req.add_header("Content-Type", content_type)
    try:
        with urllib.request.urlopen(req, timeout=180) as r:
            payload = r.read()
            return json.loads(payload) if payload else {}
    except urllib.error.HTTPError as e:
        detail = e.read().decode("utf-8", "replace")
        sys.exit("%s %s failed: HTTP %s %s" % (method, url, e.code, detail[:800]))


def collect(root):
    """Every file the site serves, as {"/path": (abs path, sha256 hex)}."""
    files = {}
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if not d.startswith(".") and d != "node_modules"]
        for name in filenames:
            if name in IGNORED_NAMES or name.startswith("."):
                continue
            full = os.path.join(dirpath, name)
            rel = "/" + os.path.relpath(full, root).replace(os.sep, "/")
            with open(full, "rb") as fh:
                digest = hashlib.sha256(fh.read()).hexdigest()
            files[rel] = (full, digest)
    return files


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", required=True)
    ap.add_argument("--site", required=True)
    ap.add_argument("--project", required=True)
    ap.add_argument("--mode", choices=["stage", "live"], default="stage")
    args = ap.parse_args()

    root = os.path.abspath(args.dir)
    if not os.path.isdir(root):
        sys.exit("no site directory at %s" % root)

    files = collect(root)
    if not files:
        sys.exit("nothing to publish under %s" % root)
    print("HOSTING %d files under %s" % (len(files), root))

    # 1. A version to put them in. The site's serving config is the default:
    #    no rewrites, no headers, no clean-url rules.
    version = call("POST", "%s/sites/%s/versions" % (API, args.site), {"config": {}})
    name = version.get("name")
    if not name:
        sys.exit("the service did not name the version it made: %s" % version)
    print("HOSTING version %s" % name)

    # 2. Tell it what is coming, and what it already has.
    wanted = {rel: digest for rel, (_full, digest) in files.items()}
    populated = call("POST", "%s/%s:populateFiles" % (API, name), {"files": wanted})
    upload_url = populated.get("uploadUrl")
    required = populated.get("uploadRequiredHashes") or []
    print("HOSTING %d files to upload, %d already there" % (len(required), len(wanted) - len(required)))

    # 3. Upload the ones it asked for, by hash.
    by_hash = {}
    for rel, (full, digest) in files.items():
        by_hash[digest] = full
    if required and not upload_url:
        sys.exit("the service asked for uploads but gave no upload url")
    for digest in required:
        full = by_hash.get(digest)
        if not full:
            sys.exit("asked for a file this run did not hash: %s" % digest)
        with open(full, "rb") as fh:
            blob = fh.read()
        # The service takes the bytes gzipped and says so in as many words:
        # "content must be gzipped" is what an uncompressed upload gets back.
        import gzip as _gzip
        _req = urllib.request.Request("%s/%s" % (upload_url.rstrip("/"), digest),
                                      data=_gzip.compress(blob), method="POST")
        _req.add_header("Authorization", "Bearer " + token())
        _req.add_header("Content-Type", "application/octet-stream")
        _req.add_header("Content-Encoding", "gzip")
        with urllib.request.urlopen(_req, timeout=180) as _r:
            _r.read()
    print("HOSTING uploaded %d files" % len(required))

    if args.mode == "stage":
        print("HOSTING staged only: version %s is not released, the live site is unchanged" % name)
        return

    # 4. Make it the live one.
    release = call("POST", "%s/sites/%s/releases?versionName=%s"
                   % (API, args.site, urllib.parse.quote(name, safe="")))
    print("HOSTING released %s" % release.get("name", "?"))
    print("HOSTING live: https://%s.web.app" % args.site)


if __name__ == "__main__":
    main()
#!/usr/bin/env python3
"""Publish the site to Firebase Hosting with an access token, not firebase-tools.

Why this exists: the deploy job authenticates to Google with workload identity
federation, and firebase-tools will not take the external-account credentials
file that google-github-actions/auth writes. It answers "Failed to authenticate,
have you run firebase login?" and the site never moves. This talks to the
Hosting REST API directly with the access token the same action already hands
us, so the deploy needs no key, no refresh token and no hand-run session.

The four calls are the ones the CLI makes: create a version, tell the service
which files it is about to receive, upload the ones it asks for, then release
the version to the live channel.

Modes:
  stage  create the version and upload the files, do not release. Nothing a
         visitor sees changes. This is what proves the path before a tag.
  live   the same, then release to the live channel.

Usage:
  deploy_hosting.py --dir site --site vyron-gg --project vyron-85e29 --mode live
The access token is read from GOOGLE_OAUTH_ACCESS_TOKEN.
"""
import argparse
import hashlib
import json
import os
import sys
import urllib.error
import urllib.parse
import urllib.request

API = "https://firebasehosting.googleapis.com/v1beta1"

# What firebase.json in the site repo ignores. The site publishes from the
# repository root, so the same files are skipped here; the API would happily
# accept a firebase.json in the public folder otherwise.
IGNORED_NAMES = {"firebase.json", ".firebaserc"}


def token():
    t = os.environ.get("GOOGLE_OAUTH_ACCESS_TOKEN", "").strip()
    if not t:
        sys.exit("no access token: set GOOGLE_OAUTH_ACCESS_TOKEN")
    return t


def call(method, url, body=None, raw=None, content_type="application/json"):
    data = None
    if raw is not None:
        data = raw
    elif body is not None:
        data = json.dumps(body).encode()
    req = urllib.request.Request(url, data=data, method=method)
    req.add_header("Authorization", "Bearer " + token())
    req.add_header("Content-Type", content_type)
    try:
        with urllib.request.urlopen(req, timeout=180) as r:
            payload = r.read()
            return json.loads(payload) if payload else {}
    except urllib.error.HTTPError as e:
        detail = e.read().decode("utf-8", "replace")
        sys.exit("%s %s failed: HTTP %s %s" % (method, url, e.code, detail[:800]))


def collect(root):
    """Every file the site serves, as {"/path": (abs path, sha256 hex)}."""
    files = {}
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if not d.startswith(".") and d != "node_modules"]
        for name in filenames:
            if name in IGNORED_NAMES or name.startswith("."):
                continue
            full = os.path.join(dirpath, name)
            rel = "/" + os.path.relpath(full, root).replace(os.sep, "/")
            with open(full, "rb") as fh:
                digest = hashlib.sha256(fh.read()).hexdigest()
            files[rel] = (full, digest)
    return files


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", required=True)
    ap.add_argument("--site", required=True)
    ap.add_argument("--project", required=True)
    ap.add_argument("--mode", choices=["stage", "live"], default="stage")
    args = ap.parse_args()

    root = os.path.abspath(args.dir)
    if not os.path.isdir(root):
        sys.exit("no site directory at %s" % root)

    files = collect(root)
    if not files:
        sys.exit("nothing to publish under %s" % root)
    print("HOSTING %d files under %s" % (len(files), root))

    # 1. A version to put them in. The site's serving config is the default:
    #    no rewrites, no headers, no clean-url rules.
    version = call("POST", "%s/sites/%s/versions" % (API, args.site), {"config": {}})
    name = version.get("name")
    if not name:
        sys.exit("the service did not name the version it made: %s" % version)
    print("HOSTING version %s" % name)

    # 2. Tell it what is coming, and what it already has.
    wanted = {rel: digest for rel, (_full, digest) in files.items()}
    populated = call("POST", "%s/%s/populateFiles" % (API, name), {"files": wanted})
    upload_url = populated.get("uploadUrl")
    required = populated.get("uploadRequiredHashes") or []
    print("HOSTING %d files to upload, %d already there" % (len(required), len(wanted) - len(required)))

    # 3. Upload the ones it asked for, by hash.
    by_hash = {}
    for rel, (full, digest) in files.items():
        by_hash[digest] = full
    if required and not upload_url:
        sys.exit("the service asked for uploads but gave no upload url")
    for digest in required:
        full = by_hash.get(digest)
        if not full:
            sys.exit("asked for a file this run did not hash: %s" % digest)
        with open(full, "rb") as fh:
            blob = fh.read()
        call("POST", "%s/%s" % (upload_url.rstrip("/"), digest), raw=blob,
             content_type="application/octet-stream")
    print("HOSTING uploaded %d files" % len(required))

    if args.mode == "stage":
        print("HOSTING staged only: version %s is not released, the live site is unchanged" % name)
        return

    # 4. Make it the live one.
    release = call("POST", "%s/sites/%s/releases?versionName=%s"
                   % (API, args.site, urllib.parse.quote(name, safe="")))
    print("HOSTING released %s" % release.get("name", "?"))
    print("HOSTING live: https://%s.web.app" % args.site)


if __name__ == "__main__":
    main()
