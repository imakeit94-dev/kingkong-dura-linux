#!/bin/sh
# Start wayvnc against ivan's live Phosh Wayland session (port 5900, PAM auth)
SOCK=$(ls /run/user/1000/wayland-* 2>/dev/null | grep -v "\.lock$" | head -n 1)
if [ -z "$SOCK" ]; then
  echo "No Wayland socket found under /run/user/1000/" >&2
  exit 1
fi
exec su -s /bin/sh ivan -c "XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=$(basename "$SOCK") wayvnc -C /home/ivan/.config/wayvnc/config"
