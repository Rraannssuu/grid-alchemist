#!/usr/bin/env bash
set -euo pipefail

mkdir -p assets/vfx
TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT

git clone --depth 1 https://github.com/patch-gg/pixelfx.git "$TMP_DIR/pixelfx"
cd "$TMP_DIR/pixelfx"

# Format: "pixelfx_id:output_name"
EFFECTS=(
    "arcane/blink-in:blink_in"
    "arcane/mana-burst:mana_burst"
    "arcane/magic-circle-cast:magic_circle"
    "ice/frost-nova:frost_nova"
    "ui/coin-collect:coin_collect"
    "spawn/spawn-portal:spawn_portal"
    "ui/confetti:confetti"
)

OUT_DIR="$OLDPWD/assets/vfx"

for entry in "${EFFECTS[@]}"; do
    fx_id="${entry%%:*}"
    out_name="${entry##*:}"
    echo "Rendering $fx_id -> $out_name..."
    node tools/render.mjs "$fx_id" --sheet --no-actor
    base_name="$(basename "$fx_id")"
    cp "records/${fx_id}/${base_name}.png"  "${OUT_DIR}/${out_name}.png"
    cp "records/${fx_id}/${base_name}.json" "${OUT_DIR}/${out_name}.json"
done

echo "Done! Exported VFX sheets to $OUT_DIR"