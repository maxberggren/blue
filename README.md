# blue

![Blue messaging window on Omarchy](docs/screenshot.png)

**blue** brings iMessage, SMS, and RCS from your paired iPhone straight to your Linux desktop over Bluetooth—no Mac server, no Apple ID login, and no cloud relay required. It runs on any distribution, natively or as a Flatpak.

## Features

- **Real-time iMessage, SMS, and RCS** via BlueZ **MAP** (`org.bluez.obex.MessageAccess1`) with inbox backfill on reconnect, read-status sync, and MAP 1.4 `bMessage` sending.
- **Contact sync & unification** via **PBAP** (`org.bluez.obex.PhonebookAccess1`, `vcard30`), merging phone numbers and Apple ID emails for the same contact into one conversation.
- **Group chat names & participants** via BLE **ANCS** (`com.apple.MobileSMS` notifications).
- **Native Qt 6 Quick / C++20 desktop UI**: follows your desktop's light/dark mode, accent colour and language (and the live Omarchy theme & Hyprland rounding on Omarchy), collapsible & resizable sidebar, `Ctrl++`/`Ctrl+-` UI zoom, deterministic frozen-smoke avatars with custom circular photo cropping & randomization, and 0 Hz idle CPU.
- **Remix**: select text and press `Ctrl+E` for 10 Unicode styles (𝗕𝗼𝗹𝗱, 𝓢𝓬𝓻𝓲𝓹𝓽, 𝕲𝖔𝖙𝖍𝖎𝖈, Gl̷itch, ʇxǝʇ uʍop ǝpᴉsdn, Ｖａｐｏｒ, Ⓑⓤⓑⓑⓛⓔⓢ…) or big letters drawn in emoji and Braille, sized for an iPhone bubble, with a live preview of how it looks in iPhone Messages. Start with an emoji ("🎉 GRATTIS") to paint the letters with it.
- **Local, owner-only history**: stored in `~/.local/share/blue/blue.db` (`0600`, SQLite WAL); the Flatpak keeps it in `~/.var/app/io.github.maxberggren.Blue/`.

> **Note:** Bluetooth MAP only exposes messages received while connected and recent inbox listings; iOS does not expose full iCloud Messages history archives, media attachments, tapbacks, or typing indicators over Bluetooth.

## Install

Paste this into a terminal on any Linux distribution:

```bash
curl -fsSL https://raw.githubusercontent.com/maxberggren/blue/master/install.sh | sh
```

It figures out your system and does everything: installs Bluetooth support, configures it for
the iPhone, installs Blue (the native package on Arch-based systems, the Flatpak everywhere
else), and checks the result. It asks for your password once. Run the same command again to
update. To see what it would do first, add `-s -- --dry-run` after `sh`.

On Arch you can install from the AUR instead, then let the script set up Bluetooth only:

```bash
yay -S blue-messages
curl -fsSL https://raw.githubusercontent.com/maxberggren/blue/master/install.sh | sh -s -- --bluetooth-only
```

On NixOS you can try it directly with `nix run github:maxberggren/blue`, or add the flake and enable the included NixOS module (which installs `blue-messages` and configures Bluetooth for iPhone MAP/PBAP/ANCS declaratively):

```nix
# flake.nix
inputs.blue.url = "github:maxberggren/blue";

# configuration.nix (with inputs.blue.nixosModules.default imported)
services.blue-messages.enable = true;
```

Then open Blue from your app launcher. On first launch it opens **Set up your iPhone**, which
walks you through four steps and ticks each one off the moment the iPhone has done its part:

1. **Pair**: open **Settings → Bluetooth** on the iPhone, then click **Connect** next to it in Blue.
2. **Messages**: on the iPhone tap **(i)** next to this computer and turn on **Show Notifications**.
3. **Contacts**: on the same screen turn on **Sync Contacts**.
4. **Group chats** (optional): a *second* entry with this computer's name shows up at the bottom of
   the iPhone's Bluetooth list, under **Other Devices** (it can take a minute or two). Tap it, pair,
   and allow notifications. iOS only says which group a message is in
   through its notifications; without this step, group messages land in the sender's own chat.

If something breaks later (the iPhone forgot this computer, Focus mode is hiding notifications,
another computer holds the Messages connection), Blue says so in the sidebar and Setup shows what to do.

Something not working? Press `S` in Blue or run `blue-messages doctor`; both show what's missing with
the command to fix it.

The package and terminal command are called `blue-messages` (before 0.2.3 they were `blue`,
which clashed with an unrelated AUR package). Running the install command again switches you over
and keeps your messages.

<details>
<summary>Build from source instead</summary>

```bash
git clone https://github.com/maxberggren/blue.git && cd blue
./bin/setup-bluetooth   # Bluetooth part of install.sh
./bin/install           # build dependencies, build, install (pacman package on Arch, /usr/local elsewhere)
```

Needs Qt 6.4 or newer, which every current distribution ships.
</details>

## Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Enter` | Send message |
| `Shift+Enter` | Insert new line |
| `Ctrl+E` | Remix the selected text (1–0 apply, `Shift+Enter` apply and send) |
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
blue-messages [open] [--demo]                       # open the messaging window (or demo mode)
blue-messages status [--json]                       # Bluetooth, OBEX, MAP, PBAP, ANCS & unread count
blue-messages doctor [--json]                       # check this computer's Bluetooth setup, with fix commands
blue-messages threads [--json] [--search Q] [--unread] # list conversations
blue-messages messages <target> [--json] [--limit N] # show recent messages in a conversation
blue-messages send <target> <message...> [--stdin] [--json] # send a message via your paired iPhone
blue-messages draft <target> <message...>           # pre-fill a draft in the open Blue window
blue-messages read <target>                         # mark a conversation as read
blue-messages search <query> [--json] [--limit N]   # search across all stored message bodies
blue-messages contacts [--json] [--search Q] [--limit N] # list or search synced iPhone contacts
blue-messages sync [--contacts] [--inbox] [--json]  # sync inbox and/or contacts over Bluetooth
blue-messages watch [--json]                        # stream incoming messages live (NDJSON with --json)
blue-messages mcp [--allow-send]                    # run an MCP stdio server for local AI agents
blue-messages remix <text...> [--banner STYLE]      # print the text effects, or big letters
blue-messages iphone-preview <out.png> <text...> [--effect ID] [--banner STYLE] [--dark]
                                                    # render text as iPhone Messages would show it
blue-messages screenshot <out.png>                  # render the window offscreen with demo data
blue-messages skill install                         # install the agent skill to ~/.agents/skills/blue-messages/
```

`<target>` can be a thread key (`addr:+46...`), a phone number or Apple ID email, or a contact/conversation name (case-insensitive substring match; refuses to guess if ambiguous). When the Blue desktop window is open, `blue-messages send`, `blue-messages draft`, `blue-messages status`, and `blue-messages mcp` automatically route through its active Bluetooth MAP session (as does `blue-messages sync`, which asks the open window to re-list the inbox) over an owner-only local Unix socket (`$XDG_RUNTIME_DIR/blue-ipc.sock`).

## MCP Server (for Claude, Cursor, Antigravity, etc.)

`blue-messages mcp` runs a local Model Context Protocol (MCP `2024-11-05`, JSON-RPC 2.0 over stdio) server so local AI agents can inspect conversations, search messages, stage drafts in the open Blue window, and optionally send replies.

It is **read-only + safe drafts by default**. Pass `--allow-send` to opt in to `blue_send_message`.

### Exposed tools

| Tool | Mode | Description |
|---|---|---|
| `blue_status` | Default | Bluetooth, OBEX, MAP, PBAP, ANCS state + unread/contact counts |
| `blue_list_threads` | Default | List or filter conversations (`search`, `unread_only`, `limit`) |
| `blue_read_messages` | Default | Read recent messages in a conversation (`target`, `limit`) |
| `blue_search_messages` | Default | Full-text search across all stored message bodies (`query`, `limit`) |
| `blue_list_contacts` | Default | List or search synced iPhone contacts (`search`, `limit`) |
| `blue_draft_message` | Default | Pre-fill a draft in the open Blue window for manual review (`target`, `message`) |
| `blue_send_message` | `--allow-send` | Send an iMessage/SMS/RCS via the paired iPhone (`target`, `message`) |

### Connecting a client

**Claude Code:**
```bash
# Read-only + drafts (recommended default)
claude mcp add blue -- blue-messages mcp

# Or with sending enabled
claude mcp add blue -- blue-messages mcp --allow-send
```

**Claude Desktop / Cursor / Antigravity / generic `mcp.json`:**
```json
{
  "mcpServers": {
    "blue": {
      "command": "blue-messages",
      "args": ["mcp"]
    }
  }
}
```
Change `"args": ["mcp"]` to `["mcp", "--allow-send"]` if you want agents to be able to call `blue_send_message`.

With the Flatpak, use `"command": "flatpak"` and `"args": ["run", "io.github.maxberggren.Blue", "mcp"]`
(or `claude mcp add blue -- flatpak run io.github.maxberggren.Blue mcp`).

> **Tip:** Keep the Blue desktop window open so `blue-messages mcp` and `blue-messages send` reuse its active Bluetooth MAP session over `$XDG_RUNTIME_DIR/blue-ipc.sock` (`0600`) without triggering iOS "MAP busy" conflicts. If the window is closed, `blue-messages` falls back to connecting to BlueZ MAP directly.

## Syncing between computers (Syncthing)

Because iOS Bluetooth MAP does not expose your sent messages or full message history, you can keep your local history, sent replies, local renames, pins, and custom avatars in sync between two Linux machines (e.g. work and home) by syncing `~/.local/share/blue/` with [Syncthing](https://syncthing.net/):

1. Share `~/.local/share/blue` between your machines in Syncthing.
2. Enable **Simple File Versioning** (e.g. keep 10 versions) on the folder.
3. Add a `.stignore` in `~/.local/share/blue/.stignore`:
   ```gitignore
   *.db-shm
   *.corrupt-*
   ```

Blue flushes its SQLite WAL cleanly into `blue.db` on exit. If a mid-write sync or WAL mismatch ever corrupts the database, Blue automatically saves the damaged copy aside (`blue.db.corrupt-*`), recovers from the newest healthy `.sync-conflict-*` or `.stversions/` backup (or drops a bad WAL), and shows a heads-up notice on startup. *(Tip: quit Blue before switching machines, or restart it after syncing so it picks up the updated `blue.db`.)*

## Development

```bash
./bin/build    # compile build/blue-messages with qmake6 + make
./bin/test     # run the offscreen Qt Test suite
./bin/install  # install build deps, build, and install (pacman package on Arch, /usr/local elsewhere)
flatpak-builder --user --install --force-clean build-flatpak packaging/flatpak/io.github.maxberggren.Blue.yml
```

CI builds and tests on Arch, Ubuntu 24.04, Debian and Fedora, and builds the Flatpak. Tagged releases
publish the Arch packages and Flatpak bundles for `x86_64` and `aarch64`.

```bash
bin/aur-update 0.2.6 --push   # pin packaging/aur to a release and publish it to the AUR (blue-messages)
```

## License

MIT — see [LICENSE](LICENSE).
