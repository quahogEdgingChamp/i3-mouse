#!/bin/sh
# Publishes a release of the git remote "origin" on Forgejo or Gitea: pushes the
# branch, tags vVERSION, creates that tag's release (or reuses it) and uploads
# build/i3-mouse-VERSION.dmg, build/i3-mouse-VERSION.tar.gz and any FILE given,
# each replacing an older upload of the same name. Then, if origin push-mirrors
# to GitHub and gh is installed, it waits for the tag to arrive there and makes
# the same release on GitHub, since a mirror carries commits and tags only.
#
#   make release                       the DMG, the tarball, build/*.rpm and build/*-x64.exe
#   scripts/release.sh [FILE...]       the same after make dmg dist
#
# Notes come from this version's section of CHANGELOG.md. Credentials come from
# git's credential helper (the same login git push uses) and gh's own login, so
# nothing secret lives in this repository. I3M_GITHUB=OWNER/REPO names the
# GitHub copy when the mirror can't be read from the server.
set -eu

cd "$(dirname "$0")/.."
version=$(sed -n 's/^#define I3M_VERSION "\(.*\)"/\1/p' src/version.h)
tag="v$version"
dmg="build/i3-mouse-$version.dmg"
tarball="build/i3-mouse-$version.tar.gz"
[ -f "$dmg" ] || { echo "no $dmg; run make dmg first" >&2; exit 1; }
[ -f "$tarball" ] || { echo "no $tarball; run make dist first" >&2; exit 1; }
for f in "$@"; do [ -f "$f" ] || { echo "no such file: $f" >&2; exit 1; }; done
set -- "$dmg" "$tarball" "$@"

remote=$(git remote get-url origin)
case "$remote" in
    https://*) ;;
    *) echo "origin must be an https remote: $remote" >&2; exit 1 ;;
esac
hostpath=${remote#https://}
host=${hostpath%%/*}
repo=${hostpath#*/}
repo=${repo%.git}
api="https://$host/api/v1/repos/$repo"

creds=$(printf 'protocol=https\nhost=%s\n\n' "$host" | git credential fill)
user=$(printf '%s\n' "$creds" | sed -n 's/^username=//p')
pass=$(printf '%s\n' "$creds" | sed -n 's/^password=//p')
# the password goes to curl on stdin, never on its command line
call() { printf 'user = "%s:%s"\n' "$user" "$pass" | curl -fsS --config - "$@"; }

# release notes: this version's section of CHANGELOG.md, then how to install
notes=$(awk -v v="$version" '
    /^## / { if (found) exit; if (index($0, "[" v "]") || index($0, " " v)) { found = 1; next } }
    found { print }' CHANGELOG.md)
[ -n "$notes" ] || notes="i3-mouse $version"
linux="Build it from \`i3-mouse-$version.tar.gz\`: the README's Install › Linux section
lists the packages it needs, then run \`make install\`."
windows=
for f in "$@"; do
    case "$f" in
        *-x64.exe)
            windows="

**Windows** 10 (version 1903) or later, or 11, 64-bit: download \`$(basename "$f")\`
and open it. Windows may say it protected your PC, since the program has no paid
signature: click **More info**, then **Run anyway**. **Install** in the welcome window
puts it in your Programs folder and the Start menu." ;;
        *.rpm)
            rpm=$(basename "$f")
            fedora=$(printf '%s\n' "$rpm" | sed -n 's/.*\.fc\([0-9]*\)\..*/\1/p')
            linux="On Fedora${fedora:+ $fedora}, download the RPM and run
\`sudo dnf install ./$rpm\`. Elsewhere, build it from \`i3-mouse-$version.tar.gz\`:
the README's Install › Linux section lists the packages it needs, then run
\`make install\`." ;;
    esac
done
notes="$notes

### Install

**macOS** 14 or later, Apple silicon: open the DMG and drag **i3-mouse** to
**Applications**, then open it from Spotlight. The app is not notarized by Apple, so
the first time macOS may refuse to open it: go to **System Settings › Privacy &
Security** and click **Open Anyway** (or run
\`xattr -dr com.apple.quarantine /Applications/i3-mouse.app\`). The welcome window
then asks for the Accessibility permission.

**Linux** with X11, such as i3 (not Wayland). $linux
Open i3-mouse from the app launcher; the welcome window checks the desktop.$windows"
notes_file="build/i3-mouse-$version-notes.md"
printf '%s\n' "$notes" > "$notes_file"

git push -q origin "HEAD:refs/heads/$(git rev-parse --abbrev-ref HEAD)"
git tag -f "$tag" >/dev/null
git push -q -f origin "refs/tags/$tag"

json() { python3 -I -c 'import json,sys; print(json.dumps(sys.stdin.read()))'; }

id=$(call "$api/releases/tags/$tag" 2>/dev/null | python3 -I -c 'import json,sys; print(json.load(sys.stdin)["id"])' 2>/dev/null || true)
body=$(printf '%s' "$notes" | json)
if [ -z "$id" ]; then
    id=$(call -H 'Content-Type: application/json' -X POST "$api/releases" \
        -d "{\"tag_name\":\"$tag\",\"name\":\"i3-mouse $version\",\"body\":$body}" |
        python3 -I -c 'import json,sys; print(json.load(sys.stdin)["id"])')
    echo "created release $tag"
else
    call -H 'Content-Type: application/json' -X PATCH "$api/releases/$id" \
        -d "{\"name\":\"i3-mouse $version\",\"body\":$body}" >/dev/null
    echo "updated release $tag"
fi

for f in "$@"; do
    name=$(basename "$f")
    old=$(call "$api/releases/$id/assets" |
          python3 -I -c 'import json,sys; [print(a["id"]) for a in json.load(sys.stdin) if a["name"] == sys.argv[1]]' "$name")
    for a in $old; do call -X DELETE "$api/releases/$id/assets/$a" >/dev/null; done
    url=$(call -F "attachment=@$f" "$api/releases/$id/assets?name=$name" |
          python3 -I -c 'import json,sys; print(json.load(sys.stdin)["browser_download_url"])')
    echo "uploaded $url"
done

# ---- the same release on the GitHub mirror
gh_repo=${I3M_GITHUB:-}
if [ -z "$gh_repo" ]; then
    gh_repo=$(call "$api/push_mirrors" 2>/dev/null | python3 -I -c '
import json, re, sys
for m in json.load(sys.stdin):
    r = re.search(r"github\.com[:/]+([^/]+/[^/]+?)(\.git)?/*$", m.get("remote_address", ""))
    if r:
        print(r.group(1))
        break' 2>/dev/null || true)
fi
[ -n "$gh_repo" ] || { echo "no GitHub mirror found; done"; exit 0; }
command -v gh >/dev/null || {
    echo "gh is not installed: copy the release to $gh_repo by hand (docs/development.md)" >&2
    exit 1
}

# the mirror pushes on its own after a push; asking it to sync is harmless
call -X POST "$api/push_mirrors-sync" >/dev/null 2>&1 || true
want=$(git rev-parse "refs/tags/$tag")
tries=0
until [ "$(gh api "repos/$gh_repo/git/ref/tags/$tag" --jq .object.sha 2>/dev/null)" = "$want" ]; do
    tries=$((tries + 1))
    if [ "$tries" -gt 36 ]; then
        echo "$tag hasn't reached $gh_repo after 3 minutes; run scripts/release.sh again later" >&2
        exit 1
    fi
    sleep 5
done

if gh release view "$tag" --repo "$gh_repo" >/dev/null 2>&1; then
    # --latest: it may have been made there first for one system, unseen by the updaters
    gh release edit "$tag" --repo "$gh_repo" --title "i3-mouse $version" --notes-file "$notes_file" --latest >/dev/null
    gh release upload "$tag" --repo "$gh_repo" --clobber "$@"
    echo "updated https://github.com/$gh_repo/releases/tag/$tag"
else
    gh release create "$tag" --repo "$gh_repo" --verify-tag --title "i3-mouse $version" \
        --notes-file "$notes_file" "$@"
fi
