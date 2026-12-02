# blue

![Blue messaging window on Omarchy](docs/screenshot.png)

**blue** brings iMessage, SMS, and RCS from your paired iPhone straight to your Linux / Omarchy desktop over Bluetooth—no Mac server, no Apple ID login, and no cloud relay required.

## Features

- **Real-time iMessage, SMS, and RCS** via BlueZ **MAP** (`org.bluez.obex.MessageAccess1`) with inbox backfill on reconnect, read-status sync, and MAP 1.4 `bMessage` sending.
- **Contact sync & unification** via **PBAP** (`org.bluez.obex.PhonebookAccess1`, `vcard30`), merging phone numbers and Apple ID emails for the same contact into one conversation.
- **Group chat names & participants** via BLE **ANCS** (`com.apple.MobileSMS` notifications).
- **Native Qt 6 Quick / C++20 desktop UI**: live Omarchy theme & Hyprland rounding, collapsible & resizable sidebar, `Ctrl++`/`Ctrl+-` UI zoom, deterministic frozen-smoke avatars with custom circular photo cropping & randomization, and 0 Hz idle CPU.
- **Local encrypted-permission history**: stored in `~/.local/share/blue/blue.db` (`0600`, SQLite WAL).

> **Note:** Bluetooth MAP only exposes messages received while connected and recent inbox listings; iOS does not expose full iCloud Messages history archives, media attachments, tapbacks, or typing indicators over Bluetooth.

## Install on Arch Linux

### Option 1: Prebuilt package from GitHub Releases (recommended)

Every tagged release builds Arch packages (`.pkg.tar.zst`) and standalone binaries for both **`x86_64`** and **`aarch64`** via GitHub Actions.

```bash
# 1. Install runtime dependencies (and enable Bluetooth + OBEX)
sudo pacman -S --needed qt6-base qt6-declarative qt6-svg qt6-wayland bluez bluez-obex sqlite
systemctl --user enable --now obex.service

# 2. Download and install the latest Arch package for your architecture
ARCH=$(uname -m)
URL=$(curl -fsSL https://api.github.com/repos/maxberggren/blue/releases/latest \
  | grep -oE "https://[^\"]+blue-[^\"]+${ARCH}\.pkg\.tar\.zst" | head -n1)
curl -fL "$URL" -o /tmp/blue.pkg.tar.zst
sudo pacman -U /tmp/blue.pkg.tar.zst
```

If you only want the standalone binary (no `.desktop` entry/icon):

```bash
ARCH=$(uname -m)
curl -fL "https://github.com/maxberggren/blue/releases/latest/download/blue-linux-${ARCH}" \
  -o ~/.local/bin/blue
chmod +x ~/.local/bin/blue
```

### Option 2: Build from source

```bash
git clone https://github.com/maxberggren/blue.git
cd blue
./bin/setup-bluetooth   # configures /etc/bluetooth/main.conf (Class + Experimental) and obex.service
./bin/install           # builds and installs the Arch package via makepkg -fsi
```

## Pairing your iPhone

1. Make sure BlueZ is configured for MAP/ANCS (`./bin/setup-bluetooth` sets `Class = 0x240408` and `Experimental = true` in `/etc/bluetooth/main.conf` and enables `obex.service`).
2. Launch `blue` (or press `Super + Space` → **Blue**), press `S` (or `Ctrl+S`), click **Scan**, and connect your iPhone.
3. On your iPhone open **Settings → Bluetooth → (i)** next to this computer and enable **Show Notifications** and **Sync Contacts**.

## Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Enter` | Send message |
| `Shift+Enter` | Insert new line |
| `I` | Focus message input |
| `Ctrl+N` / `N` | New conversation |
| `Ctrl+K` / `/` | Search conversations |
| `Ctrl+Up` / `K` | Previous conversation |
| `Ctrl+Down` / `J` | Next conversation |
| `Ctrl+B` | Toggle compact avatar sidebar |
| `Ctrl++` / `Ctrl+-` / `Ctrl+0` | Zoom UI in, out, or reset |
| `Ctrl+S` / `S` | iPhone & Bluetooth setup |
| `Ctrl+R` | Sync inbox & contacts |
| `Ctrl+Shift+P` | Pin or unpin conversation |
| `?` / `F1` | Show shortcuts |
| `Esc` | Close overlay |
| `Ctrl+Q` / `Q` | Quit |

## CLI

```bash
blue [open] [--demo]                                # open the messaging window (or demo mode)
blue status [--json]                                # Bluetooth, OBEX, MAP, PBAP, ANCS & unread count
blue threads [--json] [--search Q] [--unread]       # list conversations
blue messages <target> [--json] [--limit N]         # show recent messages in a conversation
blue send <target> <message...> [--stdin] [--json]  # send a message via your paired iPhone
blue draft <target> <message...>                    # pre-fill a draft in the open Blue window
blue read <target>                                  # mark a conversation as read
blue search <query> [--json] [--limit N]            # search across all stored message bodies
blue contacts [--json] [--search Q] [--limit N]     # list or search synced iPhone contacts
blue sync [--contacts] [--inbox] [--json]           # sync inbox and/or contacts over Bluetooth
blue watch [--json]                                 # stream incoming messages live (NDJSON with --json)
blue mcp [--allow-send]                             # run an MCP stdio server for local AI agents
blue screenshot <out.png>                           # render the window offscreen with demo data
blue skill install                                  # install the agent skill to ~/.agents/skills/blue/
```

`<target>` can be a thread key (`addr:+46...`), a phone number or Apple ID email, or a contact/conversation name (case-insensitive substring match; refuses to guess if ambiguous). When the `blue` desktop window is open, `blue send`, `blue draft`, `blue status`, and `blue mcp` automatically route through its active Bluetooth MAP session (as does `blue sync`, which asks the open window to re-list the inbox) over an owner-only local Unix socket (`$XDG_RUNTIME_DIR/blue-ipc.sock`).

## MCP Server (for Claude, Cursor, Antigravity, etc.)

`blue mcp` runs a local Model Context Protocol (MCP `2024-11-05`, JSON-RPC 2.0 over stdio) server so local AI agents can inspect conversations, search messages, stage drafts in the open `blue` window, and optionally send replies.

It is **read-only + safe drafts by default**. Pass `--allow-send` to opt in to `blue_send_message`.

### Exposed tools

| Tool | Mode | Description |
|---|---|---|
| `blue_status` | Default | Bluetooth, OBEX, MAP, PBAP, ANCS state + unread/contact counts |
| `blue_list_threads` | Default | List or filter conversations (`search`, `unread_only`, `limit`) |
| `blue_read_messages` | Default | Read recent messages in a conversation (`target`, `limit`) |
| `blue_search_messages` | Default | Full-text search across all stored message bodies (`query`, `limit`) |
| `blue_list_contacts` | Default | List or search synced iPhone contacts (`search`, `limit`) |
| `blue_draft_message` | Default | Pre-fill a draft in the open `blue` window for manual review (`target`, `message`) |
| `blue_send_message` | `--allow-send` | Send an iMessage/SMS/RCS via the paired iPhone (`target`, `message`) |

### Connecting a client

**Claude Code:**
```bash
# Read-only + drafts (recommended default)
claude mcp add blue -- blue mcp

# Or with sending enabled
claude mcp add blue -- blue mcp --allow-send
```

**Claude Desktop / Cursor / Antigravity / generic `mcp.json`:**
```json
{
  "mcpServers": {
    "blue": {
      "command": "blue",
      "args": ["mcp"]
    }
  }
}
```
Change `"args": ["mcp"]` to `["mcp", "--allow-send"]` if you want agents to be able to call `blue_send_message`.

> **Tip:** Keep the `blue` desktop window open so `blue mcp` and `blue send` reuse its active Bluetooth MAP session over `$XDG_RUNTIME_DIR/blue-ipc.sock` (`0600`) without triggering iOS "MAP busy" conflicts. If the window is closed, `blue` falls back to connecting to BlueZ MAP directly.

## Development

```bash
./bin/build    # compile build/blue with qmake6 + make
./bin/test     # run the offscreen Qt Test suite
./bin/install  # build and install the Arch package via makepkg -fsi
```

## License

MIT — see [LICENSE](LICENSE).
