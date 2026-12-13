## Purpose

**Nwipe Manager Monitor** is a desktop monitoring utility built with Qt6 and C++ for tracking multiple systems running the **ShredOS Parallel Nwipe Manager** (`hotplug.c`) over HTTP (`/api/status`)[cite: 1, 2]. When managing a bank of erasure nodes or hotplug drive enclosures, operators need an immediate, at-a-glance view of which machines are actively wiping drives, which are idle, and which have completed drives ready to swap.

### Key Capabilities

* **At-a-glance status grid:** Displays configured hosts in a colour-coded grid (`Wiping`, `Idle`, and `Swap Ready`) with live summary counts for each state and optional pulsing on swap-ready nodes.
* **Per-host and per-bay inspection:** Shows host details (hostname, port, UUID, chassis serial, and wipe/ready/failed drive counts) in the selection bar, and displays a callout tooltip with per-bay drive size, model, serial number, and status on hover or pin.
* **Background polling:** Runs HTTP status polling on a worker thread every 2 seconds by default when hosts are configured, with manual toggle and immediate poll controls.
* **Server management and subnet discovery:** Lets operators add or remove hosts manually, load or save `servers.json` configuration files, and scan an IPv4 range on a chosen port to discover Nwipe Manager instances.
* **Persistent settings:** Remembers user preferences across sessions, including polling state, swap-alert flashing, and the active server configuration file path[cite: 2].

---

### Usage Notes

* **No built-in dummy hosts:** The monitor starts empty unless a server configuration is loaded, hosts are added manually, or a subnet scan populates the list.
* **Tooltip focus handling:** Pinned tooltips remain visible while working inside the monitor window and hide automatically if the window is minimised or loses application focus[cite: 2].

### Build
```
cmake --build build -j
```
[ShredOS-Nwipe-HotPlug-Monitor.webm-reduced.webm](https://github.com/user-attachments/assets/d12c81d5-78f4-4f8c-a76b-1f10435709e9)
