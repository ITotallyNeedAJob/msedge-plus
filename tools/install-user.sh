#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

build=${1:-build}
data_home=${XDG_DATA_HOME:-"$HOME/.local/share"}
prefix=$data_home/msedge+/app
# Desktop Entry Exec uses its own quoting and percent-expansion rules.
if [[ $prefix != /* || $prefix == *[\"\\\$\`%]* || $prefix == *$'\n'* || $prefix == *$'\r'* || $prefix == *$'\t'* ]]; then
  printf '%s\n' 'Use an absolute XDG_DATA_HOME without desktop-entry special characters.' >&2
  exit 2
fi

cmake --install "$build" --prefix "$prefix"
launcher=$prefix/share/applications/msedge+.desktop
if [[ ! -f $launcher ]]; then
  printf '%s\n' 'This build has no desktop launcher. Reconfigure with EDGEHTML_WITH_DESKTOP=ON.' >&2
  exit 1
fi
install -Dm644 "$prefix/share/icons/hicolor/scalable/apps/msedge+.svg" \
  "$data_home/icons/hicolor/scalable/apps/msedge+.svg"
mkdir -p "$data_home/applications"
tmp=$(mktemp "$data_home/applications/.msedge+.XXXXXX")
trap 'rm -f "$tmp"' EXIT
while IFS= read -r line; do
  if [[ $line == Exec=* ]]; then
    printf 'Exec="%s/bin/msedge+" browse -- %%u\n' "$prefix"
  else
    printf '%s\n' "$line"
  fi
done < "$launcher" > "$tmp"
chmod 644 "$tmp"
mv -f "$tmp" "$data_home/applications/msedge+.desktop"
mkdir -p "$HOME/.local/bin"
command_path=$HOME/.local/bin/msedge+
if [[ ! -e $command_path && ! -L $command_path ]]; then
  ln -s "$prefix/bin/msedge+" "$command_path"
elif [[ ! -L $command_path || $(readlink "$command_path") != "$prefix/bin/msedge+" ]]; then
  printf 'Existing command left unchanged: %s\n' "$command_path" >&2
fi
if command -v update-desktop-database >/dev/null; then
  update-desktop-database "$data_home/applications" || true
fi
printf 'Installed MSEdge+ for this account. Open it from the app menu or run:\n  %q\n' "$prefix/bin/msedge+"
