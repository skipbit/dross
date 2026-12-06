#!/bin/bash
#
# Runs the formatting and analysis tools at the version docker/Dockerfile
# pins. The pull request checks call this too, so a source that passes here
# passes there.
#
#   scripts/tools.sh format        rewrite the sources in place
#   scripts/tools.sh format-check  fail on a source that is not formatted
#   scripts/tools.sh lint          run clang-tidy over the linted modules
#
# Outside the container it starts one and runs itself inside it.

set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if [ -z "${DROSS_TOOLS_CONTAINER:-}" ]; then
  exec env REPO_ROOT="$root" HOST_UID="$(id -u)" HOST_GID="$(id -g)" \
    docker compose -f "$root/docker/docker-compose.yml" run --rm --build tools \
    scripts/tools.sh "$@"
fi

cd "$root"

formatted_sources() {
  find src include test -type f \( -name '*.cpp' -o -name '*.h' \) -print0
}

# clang-tidy covers the modules cleaned up for it so far, and a module added
# here stays clean from then on. Findings in any header of src/ or
# include/dross/ these sources pull in fail the check too, so modules are
# added from the ones nothing else depends on.
linted_sources() {
  find src/platform -type f -name '*.cpp' -print0
}

# The linted sources as one regular expression over the paths in the
# compilation database, which is how run-clang-tidy takes them. It fails when
# there are none or when one has no entry in the database, as run-clang-tidy
# would skip that source without a word.
linted_sources_regex() {
  linted_sources | python3 -c '
import json, os, re, sys

def path_of(entry):
    if os.path.isabs(entry["file"]):
        return entry["file"]
    return os.path.normpath(os.path.join(entry["directory"], entry["file"]))

with open(sys.argv[1]) as database_file:
    database = {path_of(entry) for entry in json.load(database_file)}
sources = [os.path.abspath(path) for path in sys.stdin.read().split("\0") if path]
if not sources:
    sys.exit("no linted sources")
missing = [path for path in sources if path not in database]
if missing:
    sys.exit("not in the compilation database: " + " ".join(missing))
print("|".join("^" + re.escape(path) + "$" for path in sources))
' build/lint/compile_commands.json
}

case "${1:-}" in
  format)
    formatted_sources | xargs -0 -r clang-format -i
    ;;
  format-check)
    clang-format --version
    # A pattern that stopped matching would otherwise check nothing and pass.
    count="$(formatted_sources | tr -cd '\0' | wc -c)"
    echo "$count files"
    if [ "$count" -eq 0 ]; then
      echo "no sources to check" >&2
      exit 1
    fi
    formatted_sources | xargs -0 -r clang-format --dry-run --Werror
    ;;
  lint)
    clang-tidy --version
    # --fresh: build/lint may hold a cache made on the host, naming a compiler
    # the image does not have.
    CC=clang CXX=clang++ CXXFLAGS=-stdlib=libc++ cmake --preset lint --fresh
    files_re="$(linted_sources_regex)"
    run-clang-tidy -p build/lint -j "$(nproc)" -warnings-as-errors='*' "$files_re"
    ;;
  *)
    echo "usage: scripts/tools.sh format | format-check | lint" >&2
    exit 2
    ;;
esac
