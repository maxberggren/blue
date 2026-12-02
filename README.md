# blue

![Blue messaging window on Omarchy](docs/screenshot.png)

**blue** brings iMessage, SMS, and RCS from your paired iPhone straight to your Linux desktop over Bluetooth—no Mac server, no Apple ID login, and no cloud relay required. It runs on any distribution, natively or as a Flatpak.

## Features

- **Real-time iMessage, SMS, and RCS** via BlueZ **MAP** (`org.bluez.obex.MessageAccess1`) with inbox backfill on reconnect, read-status sync, and MAP 1.4 `bMessage` sending.
- **Contact sync & unification** via **PBAP** (`org.bluez.obex.PhonebookAccess1`, `vcard30`), merging phone numbers and Apple ID emails for the same contact into one conversation.
- **Group chat names & participants** via BLE **ANCS** (`com.apple.MobileSMS` notifications).
- **Native Qt 6 Quick / C++20 desktop UI**: follows your desktop's light/dark mode, accent colour and language (and the live Omarchy theme & Hyprland rounding on Omarchy), collapsible & resizable sidebar, `Ctrl++`/`Ctrl+-` UI zoom, deterministic frozen-smoke avatars with custom circular photo cropping & randomization, and 0 Hz idle CPU.
- **Local, owner-only history**: stored in `~/.local/share/blue/blue.db` (`0600`, SQLite WAL); the Flatpak keeps it in `~/.var/app/io.github.maxberggren.Blue/`.

> **Note:** Bluetooth MAP only exposes messages received while connected and recent inbox listings; iOS does not expose full iCloud Messages history archives, media attachments, tapbacks, or typing indicators over Bluetooth.

## Install

Blue runs on any Linux desktop (GNOME, KDE, Hyprland/Omarchy, …) with BlueZ. Setup is three steps.

### 1. Set up Bluetooth (once per computer)

```bash
curl -fsSL https://raw.githubusercontent.com/maxberggren/blue/master/bin/setup-bluetooth | sh
```

This installs BlueZ and its OBEX service with your package manager (pacman, apt, dnf or zypper),
sets `Class = 0x240408` and `Experimental = true` in `/etc/bluetooth/main.conf` (iOS needs these
before it shares Messages, notifications and group names), and restarts Bluetooth. It asks for
your password and is safe to run again. Prefer to do it by hand? Install Blue first and run
`blue doctor`: it checks each piece and prints the exact command for anything missing.

### 2. Install Blue

**Ubuntu, Debian, Fedora, Mint, Pop!_OS, openSUSE and any other distribution: Flatpak**

```bash
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
curl -fL "https://github.com/maxberggren/blue/releases/latest/download/blue-$(uname -m).flatpak" -o /tmp/blue.flatpak
flatpak install --user -y /tmp/blue.flatpak
```

Blue then appears in your app launcher. To use the command line, add
`alias blue='flatpak run io.github.maxberggren.Blue'` to your shell config. Updating is the same
three commands.

**Arch, Omarchy, Manjaro, EndeavourOS: native package**

```bash
URL=$(curl -fsSL https://api.github.com/repos/maxberggren/blue/releases/latest \
  | grep -oE "https://[^\"]+blue-[^\"]+$(uname -m)\.pkg\.tar\.zst" | head -n1)
curl -fL "$URL" -o /tmp/blue.pkg.tar.zst
sudo pacman -U /tmp/blue.pkg.tar.zst
```

**Any distribution: build from source**

```bash
git clone https://github.com/maxberggren/blue.git && cd blue
./bin/install   # installs build dependencies, builds, and installs
```

On Arch this installs a pacman package; elsewhere it installs to `/usr/local`. It needs Qt 6.4 or
newer, which every current distribution ships.

### 3. Pair your iPhone

1. Open Blue, press `S` (or `Ctrl+S`), click **Scan** and pick your iPhone. Confirm the code on both devices.
2. On the iPhone open **Settings → Bluetooth → (i)** next to this computer and turn on
   **Show Notifications** and **Sync Contacts**.

If something isn't working, the setup sheet (`S`) shows what is missing on this computer with a
copy button for each fix, and `blue doctor` prints the same in a terminal.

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
blue doctor [--json]                                # check this computer's Bluetooth setup, with fix commands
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

With the Flatpak, use `"command": "flatpak"` and `"args": ["run", "io.github.maxberggren.Blue", "mcp"]`
(or `claude mcp add blue -- flatpak run io.github.maxberggren.Blue mcp`).

> **Tip:** Keep the `blue` desktop window open so `blue mcp` and `blue send` reuse its active Bluetooth MAP session over `$XDG_RUNTIME_DIR/blue-ipc.sock` (`0600`) without triggering iOS "MAP busy" conflicts. If the window is closed, `blue` falls back to connecting to BlueZ MAP directly.

## Development

```bash
./bin/build    # compile build/blue with qmake6 + make
./bin/test     # run the offscreen Qt Test suite
./bin/install  # install build deps, build, and install (pacman package on Arch, /usr/local elsewhere)
flatpak-builder --user --install --force-clean build-flatpak packaging/flatpak/io.github.maxberggren.Blue.yml
```

CI builds and tests on Arch, Ubuntu 24.04, Debian and Fedora, and builds the Flatpak. Tagged releases
publish the Arch packages and Flatpak bundles for `x86_64` and `aarch64`.

```bash
bin/aur-update 0.2.0   # pin packaging/aur to a release for the AUR (blue-messages)
```

## License

MIT — see [LICENSE](LICENSE).
