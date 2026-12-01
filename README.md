# blue

![Blue messaging window on Omarchy](docs/screenshot.png)

**blue** brings iMessage, SMS, and RCS from your paired iPhone straight to your Omarchy desktop over Bluetooth—no Mac server, no Apple ID login, and no cloud relay required.

## How it works

`blue` speaks standard Bluetooth profiles directly to BlueZ on Linux:

- **MAP (`org.bluez.obex.MessageAccess1`)**: receives incoming iMessage, SMS, and RCS notifications in real time, backfills missed inbox messages on reconnect, marks messages read on the phone, and sends replies via MAP 1.4 `bMessage` payloads (including Apple ID emails and confirmed group rosters).
- **PBAP (`org.bluez.obex.PhonebookAccess1`)**: syncs your iPhone contacts (`vcard30`, skipping `0.vcf`) so phone numbers and Apple ID emails for the same contact unify cleanly into one conversation.
- **ANCS (BLE GATT)**: listens to `com.apple.MobileSMS` notifications to recover group chat names and unnamed group participants.
- **Local history**: stored locally in `~/.local/share/blue/blue.db` (`0600` permissions, SQLite WAL).

> **Note:** Bluetooth MAP only exposes messages seen while connected and recent inbox listings; iOS does not expose full iCloud Messages history archives, media attachments, tapbacks, or typing indicators over Bluetooth.

## Setup

1. Ensure `bluez-obex` is installed and running:
   ```bash
   omarchy-pkg-add bluez-obex
   systemctl --user enable --now obex.service
   ```
2. Build and install `blue`:
   ```bash
   ./bin/install
   ```
3. Launch `blue` (or press `Super + Space` → **Blue**), press `S` (or `Ctrl+S`), click **Scan**, and choose your iPhone.
4. On your iPhone open **Settings → Bluetooth → (i)** next to this computer and turn on **Show Notifications** and **Sync Contacts**.

## Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Enter` | Send message |
| `Shift+Enter` | Insert new line |
| `Ctrl+N` / `N` | New conversation |
| `Ctrl+K` / `/` | Search conversations |
| `Ctrl+Up` / `K` | Previous conversation |
| `Ctrl+Down` / `J` | Next conversation |
| `Ctrl+S` / `S` | iPhone & Bluetooth setup |
| `Ctrl+R` | Sync inbox & contacts |
| `Ctrl+Shift+P` | Pin or unpin conversation |
| `?` / `F1` | Show shortcuts |
| `Esc` | Close overlay |
| `Ctrl+Q` / `Q` | Quit |

## CLI

```bash
blue [open] [--demo]       # open the messaging window (or demo mode)
blue status [--json]       # print Bluetooth, OBEX, MAP, PBAP, and ANCS status
blue threads [--json]      # list locally stored conversations
blue contacts [--json]     # list synced iPhone contacts
blue screenshot <out.png>  # render the window offscreen with demo data
blue skill install         # install the agent skill to ~/.agents/skills/blue/
```

## Development

```bash
./bin/build    # compile build/blue with qmake6 + make
./bin/test     # run the offscreen Qt Test suite
./bin/install  # build and install the Arch package via makepkg -fsi
```
