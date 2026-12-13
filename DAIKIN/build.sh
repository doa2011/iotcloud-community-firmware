#!/bin/sh
set -eu
cd "$(dirname "$0")"
variant="${PHICOMM_FIRMWARE_VARIANT:-full}"
case "$variant" in
  full) target=bry88ab ;;
  hub) target=bry88ab-hub ;;
  g3) target=bry88bba15g ;;
  g3-mi-home) target=bry88bba15g-mi-home ;;
  g3-mi-home-test) target=bry88bba15g-mi-home-test ;;
  *) echo "Unsupported DAIKIN variant: $variant" >&2; exit 1 ;;
esac
export PHICOMM_FIRMWARE_VARIANT="$variant"
"${PIO:-pio}" run -e "$target"
python3 package.py
