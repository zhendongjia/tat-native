#!/bin/bash
# Usage on macOS: bash package-macos.sh BUILD_DIR NEW_OUTPUT_DIR
set -euo pipefail
[[ $(uname -s) == Darwin && $# == 2 ]] || { echo "Expected macOS and BUILD_DIR NEW_OUTPUT_DIR" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
build=$(cd "$1" && pwd)
qt=$(brew --prefix qtbase)
plugins=$("$qt/bin/qtpaths" --query QT_INSTALL_PLUGINS)
[[ -x "$build/TatNative.app/Contents/MacOS/TatNative" && -x "$build/tat-bench" ]]
mkdir "$2"
cd "$2"
app=TatNative.app
contents=$app/Contents
resources=$contents/Resources
frameworks=$contents/Frameworks
platforms=$contents/PlugIns/platforms
ditto "$build/$app" "$app"
cp "$build/tat-bench" "$contents/MacOS/"
mkdir -p "$platforms" "$resources/translations" "$resources/licenses"
cp "$plugins"/platforms/{libqcocoa,libqoffscreen}.dylib "$platforms/"
printf '[Paths]\nPlugins=PlugIns\nTranslations=Resources/translations\n' > "$resources/qt.conf"
qm=$("$qt/bin/qtpaths" --query QT_INSTALL_TRANSLATIONS)/qtbase_zh_CN.qm
if [[ -f "$qm" ]]; then cp "$qm" "$resources/translations/"; fi
if [[ -n "${TAT_SUPPORT_DIR:-}" ]]; then
    ditto "$TAT_SUPPORT_DIR/licenses" "$resources/licenses"
    cp "$TAT_SUPPORT_DIR/qt6/translations/qtbase_zh_CN.qm" "$resources/translations/"
fi
mkdir -p "$resources/licenses/icu"
cp "$(brew --prefix icu4c)/LICENSE" "$resources/licenses/icu/"
for spdx in "$qt"/share/qt/sbom/*.spdx; do
    if [[ -f "$spdx" ]]; then cp "$spdx" "$resources/licenses/"; fi
done
mkdir TatNative.iconset
xcrun swift "$here/mac-icon.swift" TatNative.iconset
iconutil -c icns TatNative.iconset -o "$resources/TatNative.icns"
plutil -replace CFBundleIconFile -string TatNative.icns "$contents/Info.plist"
minos=$(otool -l "$contents/MacOS/TatNative" | awk '$1=="minos"{print $2}')
plutil -replace LSMinimumSystemVersion -string "$minos" "$contents/Info.plist"
plutil -lint "$contents/Info.plist"
"$qt/bin/macdeployqt" "$app" -no-plugins -no-codesign -no-strip \
    -executable="$contents/MacOS/tat-bench" \
    -executable="$platforms/libqcocoa.dylib" \
    -executable="$platforms/libqoffscreen.dylib"

# Homebrew Qt can leave a framework install ID or plugin search path pointing
# outside the bundle. Pin every transitive dependency to a verified local file.
python3 - "$contents" <<'PY'
from pathlib import Path
import subprocess as sp, sys, os
root = Path(sys.argv[1]).resolve()
fw = root/'Frameworks'
files = list((root/'MacOS').glob('*')) + list(root.rglob('*.dylib'))
files.extend(x/'Versions'/'Current'/x.stem for x in fw.glob('*.framework'))
def linked(f):
    text = sp.check_output(['otool','-L',f], text=True)
    return [s.strip().split(' (compatibility version')[0] for s in text.splitlines()[1:]]
for f in files:
    f=f.resolve()
    def local(s):
        if s.startswith('@loader_path/'):
            return (f.parent / s[len('@loader_path/'):]).resolve()
        if s.startswith('@executable_path/'):
            return (root/'MacOS'/s[len('@executable_path/'):]).resolve()
        return (fw / (s.split('/lib/')[-1] if '/lib/' in s else s[len('@rpath/'):] if s.startswith('@rpath/') else s)).resolve()
    changes=[]
    for lib in linked(f):
        if lib.startswith(('/usr/lib/','/System/Library/')): continue
        dep=local(lib)
        if not dep.is_file() or fw not in dep.parents: sys.exit(f'Unresolved {f} -> {lib}')
        if dep==f:
            changes += ['-id','@rpath/'+str(dep.relative_to(fw))]
        elif lib.startswith(('@rpath/', '/')):
            changes += ['-change',lib,'@loader_path/'+os.path.relpath(dep,f.parent)]
    if changes:
        sp.run(['install_name_tool',*changes,f],check=True)
    for lib in linked(f):
        if lib.startswith(('/usr/lib/','/System/Library/')): continue
        dep=local(lib)
        if not dep.is_file() or fw not in dep.parents or lib.startswith('/'):
            sys.exit(f'External dependency {lib}')
print(f'Checked {len(files)} Mach-O images')
PY

for binary in "$frameworks"/*.dylib "$frameworks"/*.framework "$platforms"/*.dylib "$contents/MacOS/tat-bench"; do
    codesign --force --sign - --timestamp=none "$binary"
done
codesign --force --sign - --timestamp=none "$app"
codesign --verify --deep --strict --verbose=2 "$app"
test -s "$resources/examples/thread.txt" && test -s "$resources/examples/thread.tat"
"$contents/MacOS/tat-bench" "$resources/examples/thread.txt" "$resources/examples/thread.tat" ERROR Auto --ansi
archive="TatNative-macOS-$(uname -m).zip"
ditto -c -k --keepParent --norsrc "$app" "$archive"
shasum -a 256 "$archive"
