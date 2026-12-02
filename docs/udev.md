# Giving QQVia access to raw HID

QQVia reads and writes VIA keyboards through `/dev/hidraw*`. On many systems
those nodes are root-only by default. QQVia does **not** run `sudo`, change
permissions, or install rules automatically. It only displays the rule and
offers to copy it.

The same text is available in **Settings → Permissions (udev)**.

## Recommended rule (uaccess)

Create `/etc/udev/rules.d/50-qqvia.rules` as root with:

```udev
KERNEL=="hidraw*", SUBSYSTEM=="hidraw", TAG+="uaccess"
```

Then reload the rules and reconnect the keyboard:

```sh
sudo udevadm control --reload-rules
sudo udevadm trigger
```

`uaccess` works with systemd-logind (or another session manager that implements
the ACL handoff). It grants access only to the user with the active local
session, which is safer than making every hidraw node world-writable.

## Fallback rule (input group)

If `uaccess` is unavailable, add this line instead:

```udev
KERNEL=="hidraw*", SUBSYSTEM=="hidraw", MODE="0660", GROUP="input"
```

Make sure your user is in the `input` group, then sign out and back in:

```sh
sudo usermod -aG input "$USER"
```

This grants access to every member of the `input` group and applies to all raw
HID devices, so prefer the `uaccess` rule when possible.

## Narrowing the rule to your keyboard

The generic rule is convenient for a desktop used with several keyboards. To
limit access by USB ID, add `ATTRS{idVendor}` and `ATTRS{idProduct}`. QQVia
shows the IDs for the connected keyboard in **Settings → Device**.

```udev
KERNEL=="hidraw*", SUBSYSTEM=="hidraw", ATTRS{idVendor}=="1209", ATTRS{idProduct}=="0001", TAG+="uaccess"
```

USB IDs are hexadecimal. Use lowercase letters in udev rules.

## Verifying access

1. Reconnect the keyboard.
2. Run `ls -l /dev/hidraw*` and check the ACL or group for the node belonging to
   your keyboard.
3. Press **F5** in QQVia to rescan.
4. If the keyboard still does not appear, run `sudo udevadm info -a -n /dev/hidrawX`
   and confirm the VIA interface is a raw HID interface (usage page `0xFF60`,
   usage `0x61` is typical).

QQVia intentionally does not fall back to libusb or detach kernel drivers. A
keyboard that has no VIA raw HID interface cannot be configured by QQVia.

## Flatpak, Snap, and containers

Sandboxed packages need their own USB or device permission. The AppImage does
not use a sandbox and reads `/dev/hidraw*` directly, so the udev rule above is
sufficient.
