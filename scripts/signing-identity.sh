#!/bin/sh
# Prints the SHA-1 of a stable code-signing identity for local builds, creating
# it the first time in its own keychain (no password, no prompts).
#
# Why: macOS ties the Accessibility permission to the app's signature. An ad hoc
# signature changes with every build, so every rebuild loses the permission. A
# certificate that stays the same keeps it. The certificate is self-signed and
# only means something on this Mac.
#
#   scripts/signing-identity.sh           print the identity (create if needed)
#   scripts/signing-identity.sh --keychain print the keychain path
set -eu

KEYCHAIN="${I3M_KEYCHAIN:-$HOME/Library/Keychains/i3-mouse-signing.keychain-db}"
NAME="i3-mouse local signing"

if [ "${1:-}" = "--keychain" ]; then
    echo "$KEYCHAIN"
    exit 0
fi

find_sha() {
    security find-certificate -c "$NAME" -Z "$KEYCHAIN" 2>/dev/null | awk '/SHA-1/ { print $3; exit }'
}

if [ ! -f "$KEYCHAIN" ]; then
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    openssl req -x509 -newkey rsa:2048 -nodes -days 7300 -subj "/CN=$NAME" \
        -keyout "$tmp/key.pem" -out "$tmp/cert.pem" \
        -addext "keyUsage=critical,digitalSignature" \
        -addext "extendedKeyUsage=critical,codeSigning" \
        -addext "basicConstraints=critical,CA:false" >/dev/null 2>&1
    openssl pkcs12 -export -inkey "$tmp/key.pem" -in "$tmp/cert.pem" -name "$NAME" \
        -out "$tmp/id.p12" -passout pass:i3m >/dev/null 2>&1
    security create-keychain -p "" "$KEYCHAIN"
    security set-keychain-settings "$KEYCHAIN"            # never locks itself
    security unlock-keychain -p "" "$KEYCHAIN"
    security import "$tmp/id.p12" -k "$KEYCHAIN" -P i3m -T /usr/bin/codesign >/dev/null
    security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "" "$KEYCHAIN" >/dev/null
    echo "created signing identity \"$NAME\" in $KEYCHAIN" >&2
fi

security unlock-keychain -p "" "$KEYCHAIN" 2>/dev/null || true
sha=$(find_sha)
[ -n "$sha" ] || { echo "no identity in $KEYCHAIN" >&2; exit 1; }
echo "$sha"
