#!/bin/bash
# build_pkg.sh <stage dir> <version> <output.pkg>
# The stage holds HammondB3.vst3, HammondB3.component, hammond_b3_studio and docs/.
# Signs when MACOS_SIGN_IDENTITY / MACOS_INSTALLER_IDENTITY are set and
# notarizes when NOTARY_APPLE_ID, NOTARY_TEAM_ID and NOTARY_PASSWORD are set.
set -euo pipefail
stage=$1 version=$2 output=$3
root=$(mktemp -d)
app="$root/Applications/Hammond B3 Studio.app"
plugins="$root/Library/Audio/Plug-Ins"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources" "$plugins/VST3" "$plugins/Components"
cp -R "$stage/HammondB3.vst3" "$plugins/VST3/"
cp -R "$stage/HammondB3.component" "$plugins/Components/"
cp "$stage/hammond_b3_studio" "$app/Contents/MacOS/"
cp -R "$stage/docs/." "$app/Contents/Resources/"
cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>hammond_b3_studio</string>
<key>CFBundleIdentifier</key><string>org.hammond-b3-organ.studio</string>
<key>CFBundleName</key><string>Hammond B3 Studio</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$version</string>
<key>CFBundleVersion</key><string>$version</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST

# Sign nested code first. "-" is an ad hoc signature, which Apple silicon needs.
identity=${MACOS_SIGN_IDENTITY:--}
options=(--options runtime --timestamp)
if [ "$identity" = "-" ]; then
    options=()
    echo "::warning::No signing identity; building an unsigned (ad hoc) package."
fi
for bundle in "$plugins/Components/HammondB3.component/Contents/Resources/plugin.vst3" \
              "$plugins/Components/HammondB3.component" "$plugins/VST3/HammondB3.vst3" "$app"; do
    codesign --force ${options[@]+"${options[@]}"} --sign "$identity" "$bundle"
done

# Keep installed bundles where the package puts them.
components=$(mktemp)
pkgbuild --analyze --root "$root" "$components"
i=0
while /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$components" 2>/dev/null; do i=$((i + 1)); done
sign=()
if [ -n "${MACOS_INSTALLER_IDENTITY:-}" ]; then sign=(--sign "$MACOS_INSTALLER_IDENTITY"); fi
pkgbuild --root "$root" --component-plist "$components" --identifier org.hammond-b3-organ.pkg \
    --version "$version" --install-location / ${sign[@]+"${sign[@]}"} "$output"

if [ -n "${NOTARY_PASSWORD:-}" ] && [ -n "${MACOS_INSTALLER_IDENTITY:-}" ]; then
    xcrun notarytool submit "$output" --apple-id "$NOTARY_APPLE_ID" --team-id "$NOTARY_TEAM_ID" \
        --password "$NOTARY_PASSWORD" --wait
    xcrun stapler staple "$output"
fi
