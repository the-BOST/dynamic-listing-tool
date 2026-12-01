# dynamic-listing-tool

A terminal command launcher written in C with ncurses. Keep your favourite commands in a plain-text list, search them by name, description or `#hashtag`, and run the selected one directly in your current shell. Add, edit and delete entries from inside the TUI.

![Demo](screenshots/demo.png)

## Installation

Requirements: Linux, `gcc`, `make`, ncurses development headers (`libncurses-dev` on Debian/Ubuntu), bash or zsh.

```bash
git clone https://github.com/the-BOST/dynamic-listing-tool.git
cd dynamic-listing-tool
make                # static binary, no runtime dependency
# make dynamic      # smaller binary, needs libncursesw at runtime
echo "source $PWD/tool.sh" >> ~/.bashrc   # or ~/.zshrc
```

Commands live in `tools.db`, one per line:

```
name | description | #tag1 #tag2 | command to run (optional, defaults to name)
```

The UI text is in French.

## Commands

| Command | Description |
|---|---|
| `tool` | Open the list |
| `tool <words>` | Open the list with the search pre-filled |
| `dynamic-listing-tool --names` | Print all entry names (used for Tab completion) |
| `dynamic-listing-tool --aliases` | Print `alias name='command'` for entries that have a command |
| `dynamic-listing-tool --tags [name]` | Print all tags, or the tags of one entry |
| `dynamic-listing-tool --out <file>` | Write the chosen command to a file instead of running it |
| `Enter` / double-click | Run the selected command |
| `Ctrl-A` / `F2` | Add an entry |
| `Ctrl-E` / `F3` | Edit the selected entry |
| `Ctrl-D` / `F8` | Delete the selected entry |
| `Ctrl-T` / `F4` | Browse and filter by hashtag |
| `Tab` | Complete a name or `#tag` |
| `F1` | Help |

Environment variables: `TOOL_DB` (list file), `TOOL_ART` (header ASCII art), `TOOL_COLOR` (256-colour index, default `196`). `help.sh` shows how to run a second instance (`help`) with its own list and colour.

## Compatibility

| OS / Device | Version | Supported |
|---|---|---|
| Linux (Debian, Ubuntu, Arch…) | any recent, ncurses 6 | ✅ |
| Windows (WSL) | WSL 2 | ✅ |
| macOS | — | ⚠️ `make dynamic` only, `tools.db`/`art.txt` must be set via `TOOL_DB`/`TOOL_ART` (no `/proc`) |
| Windows (native) | — | ❌ |
| Shell | bash, zsh | ✅ |

## License

MIT — see [LICENSE](LICENSE).
