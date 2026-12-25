#!/bin/bash
# Compila Hex en Release y lo mete en un AppImage con linuxdeploy y su plugin
# de Qt. Uso, desde la raíz del repo, en Linux x86-64:
#
#   packaging/linux/build-appimage.sh --notes-es "…" --notes-en "…"
#
# Deja en dist/: Hex-x86_64.AppImage, su .sha256 y hex-linux-x64.json, el
# manifiesto que lee Hex para actualizarse. Los tres van como ficheros de la
# misma release que el instalador de Windows.
#
# Hace falta Qt 6 para gcc_64 (QT, por defecto /opt/Qt/6.11.3/gcc_64), cmake
# 3.21 o más nuevo, ninja y linuxdeploy con linuxdeploy-plugin-qt (LINUXDEPLOY,
# la carpeta con los dos AppImage; por defecto /opt/linuxdeploy). Mejor en una
# distro vieja (Ubuntu 22.04): el AppImage funciona con su glibc y las más nuevas.
set -euo pipefail

NOTES_ES=""
NOTES_EN=""
while [ $# -gt 0 ]; do
    case "$1" in
        --notes-es) NOTES_ES="$2"; shift 2 ;;
        --notes-en) NOTES_EN="$2"; shift 2 ;;
        *) echo "No conozco $1" >&2; exit 2 ;;
    esac
done

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
QT="${QT:-/opt/Qt/6.11.3/gcc_64}"
LINUXDEPLOY="${LINUXDEPLOY:-/opt/linuxdeploy}"
CMAKE="${CMAKE:-cmake}"
BUILD="$ROOT/build-appimage"
DIST="$ROOT/dist"
APPDIR="$BUILD/AppDir"
NAME="Hex-x86_64.AppImage"

[ -x "$QT/bin/qmake" ] || { echo "No encuentro Qt en $QT (QT=...)." >&2; exit 1; }
[ -x "$LINUXDEPLOY/linuxdeploy-x86_64.AppImage" ] || { echo "No encuentro linuxdeploy en $LINUXDEPLOY." >&2; exit 1; }

VERSION="$(sed -n 's/^project(HexCore VERSION \([0-9]*\.[0-9]*\.[0-9]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[ -n "$VERSION" ] || { echo "No encuentro la versión en CMakeLists.txt." >&2; exit 1; }
echo "Hex $VERSION"

# 1. Compilar en Release, siempre desde cero: una carpeta vieja puede mezclar
# objetos de versiones distintas (en Windows dio un Hex que se caía al arrancar).
rm -rf -- "$ROOT/build-appimage"
"$CMAKE" -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT" >/dev/null
"$CMAKE" --build "$BUILD" --target hex-core

# 2. El AppDir: el programa, su entrada de escritorio y su icono.
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/share/applications" "$APPDIR/usr/share/icons/hicolor/256x256/apps"
EXE="$BUILD/app/hex-core"
[ -x "$EXE" ] || EXE="$BUILD/hex-core"
cp "$EXE" "$APPDIR/usr/bin/"
cp "$ROOT/app/assets/hex.png" "$APPDIR/usr/share/icons/hicolor/256x256/apps/hex-core.png"
# Las licencias: la de Hex y las de las piezas de terceros que lleva dentro.
LICENSES="$APPDIR/usr/share/doc/hex-core/licenses"
mkdir -p "$LICENSES"
cp "$ROOT/LICENSE" "$LICENSES/Hex.txt"
cp "$ROOT/packaging/Qt-notice.txt" "$LICENSES/Qt.txt"
for piece in "$ROOT"/third_party/*/; do
    text="$(find "$piece" -maxdepth 1 -type f -name 'LICENSE*' | head -n 1)"
    [ -n "$text" ] || { echo "A $(basename "$piece") le falta su licencia en third_party." >&2; exit 1; }
    cp "$text" "$LICENSES/$(basename "$piece").txt"
done
# Wayland con GPU (wayland-egl) y los videos del Estudio (FFmpeg): el plugin de
# Qt de linuxdeploy no los pone.
mkdir -p "$APPDIR/usr/plugins/multimedia"
cp -r "$QT/plugins/wayland-graphics-integration-client" "$APPDIR/usr/plugins/"
cp "$QT/plugins/multimedia/libffmpegmediaplugin.so" "$APPDIR/usr/plugins/multimedia/"
cat > "$APPDIR/usr/share/applications/hex-core.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Hex
Comment=Local AI chat with the Héctor engine
Comment[es]=Chat de IA local con el motor Héctor
Exec=hex-core
Icon=hex-core
StartupWMClass=Hex-core
Categories=Utility;
Terminal=false
EOF

# 3. Qt y lo demás que haga falta, dentro; y el AppImage.
mkdir -p "$DIST"
rm -f "$DIST/$NAME"
cd "$BUILD"
# Sin FUSE (contenedores, WSL) linuxdeploy se descomprime y se ejecuta igual.
export APPIMAGE_EXTRACT_AND_RUN=1
# Los plugins de Qt, salvo los drivers SQL que Hex no usa: el de Mimer pide una
# librería que ninguna distro trae y linuxdeploy se pararía. Se le da un qmake
# que dice que los plugins están en esa copia (enlaces, no ocupa).
PLUGINS="$BUILD/qt-plugins"
rm -rf "$PLUGINS"
mkdir -p "$PLUGINS/sqldrivers" "$PLUGINS/position"
for dir in "$QT/plugins"/*; do
    case "$(basename "$dir")" in
        # Los de posición vienen con WebEngine (el HTML del panel lateral) y
        # Hex no los usa: el de NMEA pide Qt SerialPort, que no está.
        sqldrivers|position) ;;
        *) ln -s "$dir" "$PLUGINS/" ;;
    esac
done
ln -s "$QT/plugins/sqldrivers/libqsqlite.so" "$PLUGINS/sqldrivers/"
cat > "$BUILD/qmake" <<EOF
#!/bin/sh
"$QT/bin/qmake" "\$@" | sed 's|^QT_INSTALL_PLUGINS:.*|QT_INSTALL_PLUGINS:$PLUGINS|'
EOF
chmod +x "$BUILD/qmake"
export QMAKE="$BUILD/qmake"
export QML_SOURCES_PATHS="$ROOT/app"
export LD_LIBRARY_PATH="$QT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# Wayland además de X11.
export EXTRA_PLATFORM_PLUGINS="libqwayland.so"
export EXTRA_QT_MODULES="waylandclient"
export LDAI_OUTPUT="$DIST/$NAME"
export LINUXDEPLOY_OUTPUT_VERSION="$VERSION"
PATH="$LINUXDEPLOY:$PATH" "$LINUXDEPLOY/linuxdeploy-x86_64.AppImage" --appdir "$APPDIR" \
    --desktop-file "$APPDIR/usr/share/applications/hex-core.desktop" \
    --icon-file "$APPDIR/usr/share/icons/hicolor/256x256/apps/hex-core.png" \
    --deploy-deps-only "$APPDIR/usr/plugins/wayland-graphics-integration-client" \
    --deploy-deps-only "$APPDIR/usr/plugins/multimedia" \
    --plugin qt --output appimage
[ -f "$DIST/$NAME" ] || { echo "linuxdeploy no ha dejado $NAME." >&2; exit 1; }
chmod +x "$DIST/$NAME"

# 4. La suma y el manifiesto: Hex lo busca en la última release (releases/latest/download/).
HASH="$(sha256sum "$DIST/$NAME" | cut -d' ' -f1)"
echo "$HASH  $NAME" > "$DIST/$NAME.sha256"
SIZE="$(stat -c %s "$DIST/$NAME")"
VERSION="$VERSION" SIZE="$SIZE" HASH="$HASH" NAME="$NAME" NOTES_ES="$NOTES_ES" NOTES_EN="$NOTES_EN" \
python3 - "$DIST/hex-linux-x64.json" <<'EOF'
import json, os, sys
e = os.environ
manifest = {
    "format": "hex-app", "version": 1,
    "app": {
        "version": e["VERSION"], "platform": "linux-x64",
        "notes": {"en": e["NOTES_EN"], "es": e["NOTES_ES"]},
        # Absoluta: GitHub redirige el manifiesto a otro servidor y una
        # relativa se resolvería contra ese.
        "installer": {"name": e["NAME"], "size": int(e["SIZE"]), "sha256": e["HASH"],
                      "url": "https://github.com/andres-agv/Hex-core/releases/download/v%s/%s" % (e["VERSION"], e["NAME"])},
    },
}
with open(sys.argv[1], "w", encoding="utf-8") as f:
    json.dump(manifest, f, ensure_ascii=False, indent=4)
EOF
echo "Listo: $DIST/$NAME"
echo "SHA-256: $HASH"
