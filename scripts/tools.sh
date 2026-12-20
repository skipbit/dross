#!/bin/bash
#
# Runs the formatting and analysis tools at the version docker/Dockerfile
# pins. The pull request checks call this too, so a source that passes here
# passes there.
#
#   scripts/tools.sh format        rewrite the sources in place
#   scripts/tools.sh format-check  fail on a source that is not formatted
#   scripts/tools.sh lint          run clang-tidy over the sources in src/ and
#                                  test/, with the exceptions below
#   scripts/tools.sh lint-macos    run it over those in src/ only macOS compiles
#
# Outside the container it starts one and runs itself inside it. lint-macos
# is the exception: it runs on macOS, with the clang and clang-tidy on PATH.

set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# clang-tidy covers every source in src/ and test/, the directories below them
# included, except test/ipc/, test/notification/ and test/thread/.
# Findings in any header of src/ or include/dross/ these sources pull in fail
# the check too. git lists them, so a file it does not track is never taken,
# and it lists them before the container starts: a submodule checkout keeps
# its git directory outside the tree the container sees.
linted_sources() {
  git -C "$root" ls-files -- 'src/*.cpp' 'test/*.cpp' \
    ':!test/ipc' ':!test/notification' ':!test/thread'
}

if [ "${1:-}" != lint-macos ] && [ -z "${DROSS_TOOLS_CONTAINER:-}" ]; then
  linted="$(linted_sources)"
  exec env REPO_ROOT="$root" HOST_UID="$(id -u)" HOST_GID="$(id -g)" \
    docker compose -f "$root/docker/docker-compose.yml" run --rm --build \
    -e DROSS_LINTED_SOURCES="$linted" tools scripts/tools.sh "$@"
fi

cd "$root"

formatted_sources() {
  find src include test -type f \( -name '*.cpp' -o -name '*.h' \) -print0
}

# The linted sources as one regular expression over the paths in the
# compilation database, which is how run-clang-tidy takes them. A source that
# src/CMakeLists.txt picks for another system is not compiled here, so it is
# named and left out. It fails when nothing is left or when any other source
# has no entry in the database, as run-clang-tidy would skip that source
# without a word.
linted_sources_regex() {
  printf '%s\n' "${DROSS_LINTED_SOURCES:-}" | python3 -c '
import json, os, re, sys

def path_of(entry):
    if os.path.isabs(entry["file"]):
        return entry["file"]
    return os.path.normpath(os.path.join(entry["directory"], entry["file"]))

with open(sys.argv[1]) as database_file:
    database = {path_of(entry) for entry in json.load(database_file)}
with open("src/CMakeLists.txt") as build_file:
    build = build_file.read()
sources = [os.path.abspath(path) for path in sys.stdin.read().split("\n") if path]
absent = [path for path in sources if path not in database]
elsewhere = [path for path in absent if "/" + os.path.relpath(path, "src") in build]
missing = [path for path in absent if path not in elsewhere]
for path in elsewhere:
    print("not compiled on this system, so not linted: " + os.path.relpath(path), file=sys.stderr)
if missing:
    sys.exit("not in the compilation database: " + " ".join(missing))
linted = [path for path in sources if path in database]
if not linted:
    sys.exit("no linted sources")
print("|".join("^" + re.escape(path) + "$" for path in linted))
' build/lint/compile_commands.json
}

# The sources src/CMakeLists.txt picks for macOS, in the same form. It fails
# when it finds none there, or one the database does not have.
macos_sources_regex() {
  python3 -c '
import json, os, re, sys

with open(sys.argv[1]) as database_file:
    database = {os.path.join(entry["directory"], entry["file"]) for entry in json.load(database_file)}
with open("src/CMakeLists.txt") as build_file:
    picked = re.search(r"if \(APPLE\)(.*?)else", build_file.read(), re.DOTALL)
names = re.findall(r"CMAKE_CURRENT_SOURCE_DIR\}/(\S+\.cpp)", picked.group(1)) if picked else []
sources = [os.path.abspath(os.path.join("src", name)) for name in names]
missing = [path for path in sources if path not in database]
if not sources or missing:
    sys.exit("macOS sources not in the compilation database: " + (" ".join(missing) or "none named"))
print("|".join("^" + re.escape(path) + "$" for path in sources))
' build/lint/compile_commands.json
}

# The HeaderFilterRegex of .clang-tidy, anchored at this checkout. Unanchored,
# it also takes the headers protoc generates in build/ when a directory above
# the checkout is named src.
header_filter() {
  python3 -c '
import re, sys
print("^" + re.escape(sys.argv[1]) + r"/(src|include/dross)/.*\.(h|hpp)$")
' "$root"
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
    CC=clang CXX=clang++ CXXFLAGS=-stdlib=libc++ cmake --preset lint --fresh -D DROSS_WITH_GRPC=ON
    # The gRPC part includes the headers protoc generates.
    cmake --build build/lint --target dross_grpc_generated
    files_re="$(linted_sources_regex)"
    headers_re="$(header_filter)"
    run-clang-tidy -p build/lint -j "$(nproc)" -warnings-as-errors='*' \
      -header-filter="$headers_re" "$files_re"
    ;;
  lint-macos)
    clang-tidy --version
    # The database names the SDK, as clang-tidy does not look for it.
    CC=clang CXX=clang++ cmake --preset lint --fresh -D CMAKE_OSX_SYSROOT="$(xcrun --show-sdk-path)"
    files_re="$(macos_sources_regex)"
    headers_re="$(header_filter)"
    run-clang-tidy -p build/lint -warnings-as-errors='*' \
      -header-filter="$headers_re" "$files_re"
    ;;
  *)
    echo "usage: scripts/tools.sh format | format-check | lint | lint-macos" >&2
    exit 2
    ;;
esac
