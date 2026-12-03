#!/bin/sh
# Publishes build/i3-mouse-VERSION.dmg as a release of the git remote "origin"
# on Forgejo or Gitea: creates tag vVERSION's release (or reuses it) and
# uploads the DMG, replacing an older upload of the same name.
#
#   make dmg && scripts/release.sh            notes from CHANGELOG.md
#
# Credentials come from git's credential helper (the same login git push uses),
# so nothing secret lives in this repository.
set -eu

cd "$(dirname "$0")/.."
version=$(sed -n 's/^#define I3M_VERSION "\(.*\)"/\1/p' src/version.h)
tag="v$version"
dmg="build/i3-mouse-$version.dmg"
[ -f "$dmg" ] || { echo "no $dmg; run make dmg first" >&2; exit 1; }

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

# release notes: this version's section of CHANGELOG.md
notes=$(awk -v v="$version" '
    /^## / { if (found) exit; if (index($0, "[" v "]") || index($0, " " v)) { found = 1; next } }
    found { print }' CHANGELOG.md)
[ -n "$notes" ] || notes="i3-mouse $version"
notes="$notes

### Install
Open the DMG and drag **i3-mouse** to **Applications**, then open it from Spotlight.
The app is not notarized by Apple, so the first time macOS may refuse to open it:
go to **System Settings › Privacy & Security** and click **Open Anyway** (or run
\`xattr -dr com.apple.quarantine /Applications/i3-mouse.app\`). The welcome
window then asks for the Accessibility permission. macOS 14 or later, Apple silicon."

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

name=$(basename "$dmg")
old=$(call "$api/releases/$id/assets" |
      python3 -I -c 'import json,sys; [print(a["id"]) for a in json.load(sys.stdin) if a["name"] == sys.argv[1]]' "$name")
for a in $old; do call -X DELETE "$api/releases/$id/assets/$a" >/dev/null; done

url=$(call -F "attachment=@$dmg" "$api/releases/$id/assets?name=$name" |
      python3 -I -c 'import json,sys; print(json.load(sys.stdin)["browser_download_url"])')
echo "uploaded $url"
