#!/bin/bash

# Run all project tests

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(git rev-parse --show-toplevel 2>/dev/null || (cd "$SCRIPT_DIR/.." && pwd))"

# Generated test outputs belong below the selected target.  When this
# script is invoked standalone (without scripts/env.sh), derive the
# default target here; an explicit KERN_NEXUS_TESTS takes precedence.
if [ -z "${KERN_NEXUS_TMP:-}" ] && [ -z "${KERN_NEXUS_TESTS:-}" ]; then
  KERN_NEXUS_TMP="${TMPDIR:-/tmp}/kern-nexus"
fi
# Canonicalize the selected target before any make invocation
# changes directory.  (-m permits a not-yet-created target; explicit
# root overrides are canonicalized the same way.)
if [ -n "${KERN_NEXUS_TMP:-}" ]; then
  KERN_NEXUS_TMP="$(realpath -m -- "$KERN_NEXUS_TMP")"
fi
for _root_var in KERN_NEXUS_TESTS KERN_NEXUS_DEPS KERN_NEXUS_BUILD; do
  eval "_root_val=\${$_root_var:-}"
  if [ -n "$_root_val" ]; then
    eval "$_root_var=\$(realpath -m -- \"\$_root_val\")"
  fi
done
unset _root_var _root_val
if [ -n "${KERN_NEXUS_TMP:-}" ] && [ -z "${KERN_NEXUS_TESTS:-}" ]; then
  KERN_NEXUS_TESTS="$KERN_NEXUS_TMP/artifacts/tests"
fi
if [ -n "${KERN_NEXUS_TMP:-}" ] && [ -z "${KERN_NEXUS_DEPS:-}" ]; then
  KERN_NEXUS_DEPS="$KERN_NEXUS_TMP/artifacts/deps"
fi
export KERN_NEXUS_TMP KERN_NEXUS_TESTS KERN_NEXUS_DEPS KERN_NEXUS_BUILD

echo "Running secure memory and session cleanup tests..."
make -C "$REPO_ROOT/components/secure_memory/test" run

echo "Running deflate_codec tests..."
make -C "$REPO_ROOT/components/deflate_codec/test" run

echo "Running bbqr tests..."
make -C "$REPO_ROOT/components/bbqr/test" run

echo "Running QR parser tests..."
make -C "$REPO_ROOT/main/qr/test" run

# bip138 and the core PSBT tests link the host mbedTLS; a machine without
# libmbedtls-dev (psa/crypto.h + -lmbedcrypto) cannot build them.  Say so
# instead of failing the whole suite.
HAVE_HOST_MBEDTLS=0
if echo '#include <psa/crypto.h>' | ${CC:-cc} -E - >/dev/null 2>&1 &&
   echo 'int main(void){return 0;}' | ${CC:-cc} -x c - -lmbedcrypto         -o /dev/null >/dev/null 2>&1; then
  HAVE_HOST_MBEDTLS=1
fi

echo "Running bip377 tests..."
make -C "$REPO_ROOT/components/bip377" run

echo "Running BIP flow tests..."
make -C "$REPO_ROOT/main/pages/bip_flow/test" run

if [ "$HAVE_HOST_MBEDTLS" = 1 ]; then
  echo "Running bip138 tests..."
  # Upstream bip138's Makefile writes objects/archives into its own
  # tree.  Build from a disposable copy under artifacts/tests so the
  # nested submodule stays pristine (no fork needed).
  BIP138_SRC="$REPO_ROOT/components/bip138"
  BIP138_WORK="$KERN_NEXUS_TESTS/bip138-src"
  rm -rf "$BIP138_WORK"
  mkdir -p "$BIP138_WORK"
  cp -a "$BIP138_SRC"/. "$BIP138_WORK"/
  rm -rf "$BIP138_WORK/.git"
  make -C "$BIP138_WORK" run

  echo "Running core tests..."
  make -C "$REPO_ROOT/main/core/test" run
else
  echo "SKIP bip138/core tests: host mbedTLS not found (install libmbedtls-dev)"
fi

echo "Running k_quirc tests..."
K_QUIRC_TEST_DIR="$REPO_ROOT/components/k_quirc/test"
# Keep the CMake tree out of the submodule when the caller has a build root.
K_QUIRC_TEST_BUILD="${KERN_NEXUS_TESTS}/k_quirc-test"
cmake -S "$K_QUIRC_TEST_DIR" -B "$K_QUIRC_TEST_BUILD" -DK_QUIRC_SANITIZE=OFF
cmake --build "$K_QUIRC_TEST_BUILD" --parallel
ctest --test-dir "$K_QUIRC_TEST_BUILD" --output-on-failure

echo "All tests passed!"
