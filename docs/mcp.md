# Remote Control (MCP)

This fork has a built-in [Model Context Protocol](https://modelcontextprotocol.io) server. An AI assistant running on the cabinet PC (Claude Desktop, Cursor, VS Code, or any MCP client) can use it to check and fix the table library directly: list and audit tables, look at downloads and import them, search the VPS catalog, read the log and the recent errors, read and change settings, move, rename or delete tables, launch and exit a table, and take a screenshot. Nobody has to drive the rotated cabinet screen with a mouse.

## Settings

Settings > **Remote Control (MCP)** (on the home page of the in-game / frontend menu; keyboard and cabinet controls both work). In `VPinballX.ini` this is the `[Mcp]` section.

| Setting | Default | |
| --- | --- | --- |
| Enabled (`Mcp.Enabled`) | on | Runs the server. Only programs on this PC can connect. |
| Port (`Mcp.Port`) | 47800 | TCP port. |
| Allow LAN (`Mcp.AllowLan`) | off | Also accept clients from other computers. They must send the bearer token. |
| LAN Token (`Mcp.Token`) | generated | 64 hex characters, generated when Allow LAN is turned on, shown on the settings page. |

Changes apply within a second, without a restart. The settings page shows the server status, the endpoint and, with Allow LAN, the token.

## Endpoint

`http://127.0.0.1:47800/mcp`, MCP Streamable HTTP (JSON-RPC 2.0 over `POST`, JSON responses). Protocol versions 2025-06-18 and 2025-03-26. `GET /health` answers `ok` while the server runs.

The server is available while VPX runs (frontend, Table Browser or a table).

## Client configuration

HTTP (clients that support remote / HTTP servers):

```json
{
  "mcpServers": {
    "vpinball": {
      "type": "http",
      "url": "http://127.0.0.1:47800/mcp"
    }
  }
}
```

stdio (clients that only start a local command): VPX itself is the bridge. `VPinballX_BGFX64.exe -McpBridge` reads JSON-RPC lines on stdin, forwards them to the running VPX and writes the answers on stdout. It opens no window and does not start a second VPX.

```json
{
  "mcpServers": {
    "vpinball": {
      "command": "C:\\Visual Pinball\\VPinballX_BGFX64.exe",
      "args": ["-McpBridge"]
    }
  }
}
```

Use the path of your VPX install. Bridge options: `-port N` (default 47800), `-host H` (default 127.0.0.1), `-token T` (or the `VPX_MCP_TOKEN` environment variable) for a VPX on another computer with Allow LAN. When VPX is not running, the bridge answers each request with an error saying VPX is not reachable.

From another computer (Allow LAN on), add the token as a header:

```json
{
  "mcpServers": {
    "vpinball": {
      "type": "http",
      "url": "http://cabinet-pc:47800/mcp",
      "headers": { "Authorization": "Bearer <token from the settings page>" }
    }
  }
}
```

## Tools

| Tool | What it does |
| --- | --- |
| `get_status` | VPX version, mode (frontend, browser, playing), current table, displays, table folders, Downloads folder, server info. |
| `list_tables` | Installed tables with name, path, manufacturer, year, VPS id, source and audit result. Filters: text, folder, audit (any, ok, warning, broken, unknown, problems). |
| `audit_tables` | Health audit (missing ROM and whether VPS hosts it, scripts, backglass, packs, unreadable files) with a fix hint per finding. |
| `list_downloads` | Download tracking: tables waiting for files, downloads in progress, unrecognized files, the running import and recent results. |
| `check_downloads_for_table` | Files of the Downloads folder that belong to a table (strong and loose matches). |
| `import_download` | Imports a Downloads file, for a given table or matched automatically. |
| `assign_download` | Assigns an unrecognized file to a table and imports it. |
| `rescan_downloads` | Re-checks every file of the Downloads folder. |
| `search_vps` | Searches the VPS catalog. |
| `get_vps_entry` | One VPS game with all its files and download links. |
| `launch_table` | Starts an installed table. |
| `exit_table` | Stops the table and goes back to the frontend. |
| `open_frontend_screen` | Home, Table Browser, Downloads or a settings page. |
| `get_log` | Last lines of vpinball.log (or errors.log), with an optional filter. |
| `get_errors` | Recent errors and failures (the ones Settings > Logging shows). |
| `get_settings` | Reads VPinballX.ini settings with their defaults, ranges and descriptions. |
| `set_setting` | Changes one allow-listed setting and saves the ini. |
| `move_table` | Moves a table folder to another folder group (like the Collections home). |
| `rename_table` | Renames a table file and its companions. |
| `delete_table` | Sends a table to the Recycle Bin (`confirm: true` required). |
| `get_screenshot` | Downscaled PNG of the playfield window. |

Each tool declares an input schema; invalid arguments are refused with a JSON-RPC error. Read-only tools are marked `readOnlyHint`, `delete_table` is marked `destructiveHint`. Results come as text (JSON) and as `structuredContent`.

## Security

- Localhost only by default: connections from other addresses are refused unless Allow LAN is on, and then they need the bearer token (compared in constant time).
- Browser pages cannot drive the server: a request with a non-local `Origin` header is refused unless it carries the token.
- `set_setting` only changes the allow-listed sections (Frontend, TableBrowser, Updates, Global, Player, PlayerVR, Backglass, ScoreView, Topper, DMD, Alpha, Controller, Window, Plugin.*). Input mappings (the Input section, keys and buttons) are refused unless the call sets `allow_input_mappings: true`. The `[Mcp]` section itself, the editor settings and per-table overrides are never changed remotely.
- `delete_table` only uses the Recycle Bin and refuses tables on network folders. Without `confirm: true` it only lists what would be removed.
- Every call is written to `vpinball.log` (tool, result, duration and the arguments, with secrets redacted).
- Work that touches the UI or the table library runs on the main thread between frames, a few milliseconds per frame at most, so a busy client never stalls rendering or the flippers.
