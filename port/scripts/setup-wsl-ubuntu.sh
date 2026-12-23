#!/usr/bin/env bash
# Install VitaSDK + the packages this port needs, inside WSL2 / Ubuntu (or any Debian-ish Linux).
#
#   bash port/scripts/setup-wsl-ubuntu.sh
#
# Then, in every new shell:  source ~/.vitarc
#
# NOTE: VITASDK lives in the Linux filesystem. Do NOT reuse a Windows/MSYS2 VitaSDK install,
# and keep the source tree on ext4 (~/src), not on /mnt/c or /mnt/d — cross-filesystem builds
# are several times slower and case-insensitivity hides broken #includes.

set -euo pipefail

VITASDK="${VITASDK:-/usr/local/vitasdk}"

echo "== apt packages =="
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  build-essential cmake ninja-build git wget curl p7zip-full python3 \
  libssl-dev age unzip

echo "== VITASDK prefix ($VITASDK) =="
sudo mkdir -p "$VITASDK"
sudo chown -R "$USER":"$USER" "$VITASDK"

echo "== vdpm =="
if [ ! -d "$HOME/vdpm" ]; then
  git clone https://github.com/vitasdk/vdpm "$HOME/vdpm"
fi
cd "$HOME/vdpm"
export VITASDK
./install-all.sh

cat > "$HOME/.vitarc" <<EOF
export VITASDK="$VITASDK"
export PATH="\$VITASDK/bin:\$PATH"
EOF
# shellcheck disable=SC2016
grep -q '.vitarc' "$HOME/.bashrc" || echo '[ -f ~/.vitarc ] && . ~/.vitarc' >> "$HOME/.bashrc"
# shellcheck disable=SC1090
. "$HOME/.vitarc"

echo "== verify =="
arm-vita-eabi-gcc --version | head -n 1
vdpm --version || true

echo "== packages for this port =="
for pkg in vita2d libvorbis libvorbisfile libmathneon; do
  if vdpm list 2>/dev/null | grep -qx "$pkg"; then
    vdpm "$pkg" || echo "  (failed: $pkg — check 'vdpm list')"
  else
    echo "  skip: $pkg not in the vdpm catalog on this SDK series"
  fi
done

echo
echo "Done. Build the timing harness with:"
echo "  source ~/.vitarc"
echo "  cmake -S port/vita -B build/vita -DCMAKE_BUILD_TYPE=Release \\"
echo "        -DCMAKE_TOOLCHAIN_FILE=\"\$VITASDK/share/vita.toolchain.cmake\""
echo "  cmake --build build/vita -j"
