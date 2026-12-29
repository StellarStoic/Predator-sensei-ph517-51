#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ $EUID != 0 || ! ${SUDO_UID:-} =~ ^[1-9][0-9]*$ ]]; then
    echo "Run sudo bash packaging/install.sh as the intended desktop user." >&2
    exit 1
fi
if [[ $(cat /sys/class/dmi/id/product_name) != "Predator PH517-51" ||
      $(cat /sys/class/dmi/id/bios_version) != "V1.16" ]]; then
    echo "Installation requires the tested PH517-51 BIOS V1.16." >&2
    exit 1
fi
for tool in dkms systemctl modinfo modprobe runuser; do command -v "$tool" >/dev/null; done
version=0.8.0
kernel=$(uname -r)
src=/usr/src/predator_sensei-$version
target=/usr/local/lib/predator-sensei
unit=/etc/systemd/system/predator-sensei.service
[[ -d /lib/modules/$kernel/build ]] || { echo "Install the running kernel's headers first."; exit 1; }
if [[ -e /usr/local/bin/sensei && $(readlink -f /usr/local/bin/sensei) != "$target/sensei" ]]; then
    echo "Another program already owns /usr/local/bin/sensei." >&2
    exit 1
fi
module=/sys/module/predator_sensei
if [[ -d $module ]]; then
    grep -q 'slot0=1 .*slot3=1 ' /sys/devices/platform/predator-sensei/fan_slots || {
        echo "Return both fans to Auto and quit the dashboard first." >&2
        exit 1
    }
    if ! systemctl is-active --quiet predator-sensei.service; then
        # The 0.7.0 WMI alias could load a read-only instance before
        # systemd requested controls. A failed unit won't run ExecStop.
        if systemctl is-failed --quiet predator-sensei.service &&
           [[ $(cat "$module/version") == 0.7.0 &&
              $(cat "$module/parameters/enable_fan_control") == N &&
              $(cat "$module/parameters/enable_fan_test") == N ]]; then
            echo "Unloading the read-only 0.7.0 driver before upgrading."
            modprobe -r predator_sensei
        else
            echo "Close the development dashboard and unload the test module first." >&2
            exit 1
        fi
    fi
fi
install -d "$src" "$target" /usr/local/bin
install -m 0644 kernel/{Makefile,dkms.conf,predator_sensei.c,*.h} "$src/"
if [[ ! -d /var/lib/dkms/predator_sensei/$version ]]; then
    dkms add -m predator_sensei -v "$version"
fi
if ! dkms status -m predator_sensei -v "$version" -k "$kernel" | grep -q ': installed'; then
    dkms install -m predator_sensei -v "$version" -k "$kernel"
fi
modinfo -F signer predator_sensei
install -m 0644 tools/{dashboard.py,hardware.py,quick_keys.py,tray.py,predator-sensei.svg} "$target/"
install -m 0755 tools/sensei "$target/"
if [[ ! -L /usr/local/bin/sensei ]]; then ln -s "$target/sensei" /usr/local/bin/sensei; fi
install -Dm0644 packaging/predator-sensei.desktop /usr/local/share/applications/predator-sensei.desktop
install -Dm0644 tools/predator-sensei.svg /usr/local/share/icons/hicolor/scalable/apps/predator-sensei.svg
# Cinnamon may not notice a newly created /usr/local/share/applications.
# Use the same desktop ID and never overwrite an existing user launcher.
desktop_user=$(id -nu "$SUDO_UID")
runuser -u "$desktop_user" -- /bin/sh -eu -c '
    apps="$HOME/.local/share/applications"
    launcher="$apps/predator-sensei.desktop"
    mkdir -p "$apps"
    if [ ! -e "$launcher" ] && [ ! -L "$launcher" ]; then
        ln -s /usr/local/share/applications/predator-sensei.desktop "$launcher"
    fi
'
sed "s/@UID@/$SUDO_UID/g" packaging/predator-sensei.service > "$unit"
systemctl daemon-reload
systemctl enable predator-sensei.service
systemctl restart predator-sensei.service
test "$(cat /sys/module/predator_sensei/version)" = "$version"
for node in fan_mode keyboard_rgb quick_key coolboost; do
    test "$(stat -c %u /sys/devices/platform/predator-sensei/$node)" = "$SUDO_UID"
done
echo "Predator Sensei $version installed. Open Predator Sensei from the desktop menu."
