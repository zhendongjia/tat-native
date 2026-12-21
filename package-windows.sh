#!/usr/bin/env bash
# MSYS2/UCRT64: bash package-windows.sh /d/build /d/output/TatNative
set -euo pipefail
fail() { printf '%s\n' "$*" >&2; exit 1; }

[[ $# == 2 ]] || fail "Usage: $0 BUILD_DIR NEW_PACKAGE_DIR"
[[ ${MSYSTEM:-} == UCRT64 ]] || fail "Run this script from MSYS2 UCRT64."
build=$(cygpath -au "$1")
out=$(cygpath -au "$2")
system32=$(cygpath -au "$SYSTEMROOT/System32")
qt="$MINGW_PREFIX/share/qt6"
here=$(dirname -- "$0")

for name in TatNative.exe tat-bench.exe; do
    [[ -f "$build/$name" ]] || fail "Missing $build/$name"
done
# Creating the final directory without -p also protects concurrent packages.
mkdir -p -- "$(dirname -- "$out")"
mkdir -- "$out" || fail "Use a new destination directory."
mkdir -- "$out/platforms" "$out/licenses"
cp -- "$build"/{TatNative,tat-bench}.exe "$out/"
if [[ -f "$here/README.md" ]]; then cp -- "$here/README.md" "$out/"; fi
cp -R -- "$here/examples" "$out/"
printf '[Paths]\nPrefix=.\nPlugins=.\nTranslations=translations\n' > "$out/qt.conf"
sources=("$qt"/plugins/platforms/{qwindows,qoffscreen}.dll)
cp -- "${sources[@]}" "$out/platforms/"
for file in "$qt"/translations/{qt,qtbase}_zh_CN.qm; do
    if [[ -f "$file" ]]; then
        mkdir -p -- "$out/translations"
        cp -- "$file" "$out/translations/"
        sources+=("$file")
    fi
done

# Follow PE imports of the staged files, including the explicitly selected
# platform plugins. Resolve only from UCRT64, never from the caller's PATH.
# Keep arguments to native objdump ASCII even for non-ASCII destinations.
queue=(TatNative.exe tat-bench.exe platforms/qwindows.dll platforms/qoffscreen.dll)
declare -A seen=()
for ((i=0; i<${#queue[@]}; ++i)); do
    imports=$(cd "$out" && objdump -p "${queue[i]}" | awk '$1 == "DLL" && $2 == "Name:" {sub(/\r$/, "", $3); print $3}')
    [[ -n "$imports" ]] || continue # data-only DLLs such as ICU
    while IFS= read -r name; do
        key=${name,,}
        [[ $key =~ ^[-a-z0-9._+]+\.dll$ ]] || fail "Unexpected DLL name $name"
        [[ -z ${seen[$key]:-} ]] || continue
        seen[$key]=1
        case "$key" in api-ms-*|ext-ms-*) continue ;; esac
        file="$MINGW_PREFIX/bin/$name"
        if [[ -f "$file" ]]; then
            cp -- "$file" "$out/"
            sources+=("$file")
            queue+=("$name")
        elif [[ ! -f "$system32/$name" ]]; then
            fail "Unresolved import $name in ${queue[i]}"
        fi
    done <<< "$imports"
done

# Include license notices for all runtime owners and header-only Boost.Regex.
sources+=("$MINGW_PREFIX/include/boost/regex.hpp")
owners=$(pacman -Qqo -- "${sources[@]}" | LC_ALL=C sort -u)
mapfile -t packages <<< "$owners"
pacman -Q -- "${packages[@]}" > "$out/licenses/packages.txt"
for package in "${packages[@]}"; do
    name=${package#"$MINGW_PACKAGE_PREFIX"-}
    if [[ -d "$MINGW_PREFIX/share/licenses/$name" ]]; then
        cp -R -- "$MINGW_PREFIX/share/licenses/$name" "$out/licenses/"
    elif [[ $name == icu ]]; then
        mkdir -- "$out/licenses/icu"
        cp -- "$MINGW_PREFIX"/share/icu/*/LICENSE "$out/licenses/icu/"
    elif [[ $name == lz4 ]]; then
        # UCRT64 lz4 1.10.0-1 omits the library's BSD notice.
        mkdir -- "$out/licenses/lz4"
        cp -- "$here/licenses/lz4.txt" "$out/licenses/lz4/LICENSE"
    else
        fail "Missing license directory for $package"
    fi
done
printf 'Packaged %d PE files in %s\n' "${#queue[@]}" "$out"
