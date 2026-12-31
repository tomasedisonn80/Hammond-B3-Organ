#!/bin/sh
# Installs for the current user. Set PREFIX=/usr/local (with sudo) for everyone.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ -n "${PREFIX:-}" ]; then
    bin=$PREFIX/bin; vst3=$PREFIX/lib/vst3; share=$PREFIX/share
else
    bin=$HOME/.local/bin; vst3=$HOME/.vst3; share=${XDG_DATA_HOME:-$HOME/.local/share}
fi
mkdir -p "$bin" "$vst3" "$share/applications" "$share/doc/hammond-b3"
rm -rf "$vst3/HammondB3.vst3"
cp -R "$here/HammondB3.vst3" "$vst3/"
install -m 755 "$here/hammond_b3_studio" "$bin/"
cp -R "$here/docs/." "$share/doc/hammond-b3/"
cat > "$share/applications/hammond-b3-studio.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Hammond B3 Studio
Exec="$bin/hammond_b3_studio"
Categories=AudioVideo;Audio;Music;
DESKTOP
echo "Installed the plugin to $vst3 and the app to $bin"
