# TCP Chat Server (Single-Threaded, C)

A real, working multi-client chat server written in C using **BSD sockets** and
**`select()`** for I/O multiplexing. One process, one thread, many clients —
the same core pattern that powers IRC, early web servers, and Redis.

When a client sends a line, the server **broadcasts** it to every *other*
connected client. Connected users are tracked in a **fixed array of structs**
holding each client's socket fd, nickname, and join time.

**Runs natively on macOS, Linux, and Windows** — the same source files compile
on all three. A thin compatibility header (`include/netcompat.h`) hides the
differences between POSIX sockets and Windows Winsock2.

---

## 1. File Tree

```
TCP Chat Server/
├── run.bat             # ► Double-click on Windows   (build + run)
├── run.command         # ► Double-click on macOS     (build + run)
├── run.sh              # ► Click/run on Linux & macOS (build + run)
├── Makefile            # Build automation: `make`, `make run`, `make clean`
├── README.md           # This document
├── include/
│   ├── netcompat.h     # Cross-platform socket shim (POSIX vs Windows Winsock2)
│   └── server.h        # Shared constants, the client_t struct, prototypes
├── src/
│   ├── server.c        # THE server: sockets + select() event loop + broadcast
│   └── client.c        # A small test client (so you don't need telnet/nc)
└── build/              # Compiled binaries appear here (created by `make`)
    ├── server          # (server.exe on Windows)
    └── client          # (client.exe on Windows)
```

**Why this layout?**
- `include/` — public declarations shared between files, in one place so they
  never drift out of sync.
- `src/` — the actual implementation (`.c` files).
- `build/` — generated output, kept separate from source so `make clean` can
  wipe it safely. Nothing here is hand-written.

---

## 2. Architecture

### The core problem
A chat server must watch **many** sockets at once. A plain `read()` *blocks* —
it freezes the whole program until that one socket has data. With a single
thread that would mean ignoring every other client while waiting on one.

### The solution: `select()` (I/O multiplexing)
`select()` lets one thread wait on **all** sockets simultaneously. You hand the
kernel a set of file descriptors and it returns only the ones that are *ready*
to read right now. We then `read()` only from those — so we never block on a
socket that has nothing to say.

```
                       ┌────────────────────────────┐
   new clients  ─────► │     listening socket       │
   (TCP connect)       │        (listen_fd)         │
                       └─────────────┬──────────────┘
                                     │ accept()
        ┌────────────────────────────┼────────────────────────────┐
        ▼                            ▼                            ▼
   ┌─────────┐                  ┌─────────┐                  ┌─────────┐
   │ client  │                  │ client  │                  │ client  │
   │  fd 4   │                  │  fd 5   │                  │  fd 6   │
   └────┬────┘                  └────┬────┘                  └────┬────┘
        │                            │                            │
        └──────────────┬─────────────┴──────────────┬─────────────┘
                       ▼                             ▼
                ┌──────────────────────────────────────────┐
                │   select(master_set)  ── one thread       │
                │   "which fds are ready to read?"          │
                └───────────────────┬──────────────────────┘
                                    │
                 ready = listen_fd? ──► accept() a NEW client
                 ready = client fd? ──► read(); register OR broadcast
                 read() == 0?       ──► client left; close + free slot
```

### Data model — the fixed array of structs
```c
typedef struct {
    int    fd;          // socket fd; -1 means this slot is EMPTY
    char   nick[32];    // chosen nickname
    time_t join_time;   // when they connected
    int    registered;  // 0 = no nickname yet, 1 = fully joined
} client_t;

client_t clients[MAX_CLIENTS];   // 30 slots, no malloc — simple & predictable
```
- `fd == -1` is the sentinel for a free slot (a valid socket fd is always ≥ 0).
- No dynamic memory: capacity is fixed and bounded, which is exactly what the
  task asks for and avoids a whole class of memory bugs.

---

## 3. Workflow / Lifecycle

**Startup**
1. `create_listening_socket()` → `socket()` → `setsockopt(SO_REUSEADDR)` →
   `bind()` → `listen()`.
2. Add `listen_fd` to the `master_set` watched by `select()`.

**Event loop (forever)**
3. Copy `master_set` → `working_set` (select destroys the set it's given).
4. `select()` blocks until ≥1 fd is ready.
5. For each ready fd:
   - **Listening fd ready** → `accept()` a new client, store it in a free slot,
     start watching its fd, prompt for a nickname.
   - **Client fd ready, `read() > 0`** → first line becomes the **nickname**
     (registration + join announcement); every later line is **broadcast** to
     all other clients as `nick: message`.
   - **Client fd ready, `read() == 0`** → client disconnected: announce they
     left, `close()` the fd, free the slot, stop watching it.

**Broadcast rule**
A message is sent to every *registered* client **except the sender**, so you
never see an echo of your own message.

---

## 4. Build & Run

### Easiest: one-click launchers (auto-detects your OS)
You cannot double-click a *Makefile* to run it (the OS just opens it in an
editor). So each OS gets a clickable launcher that builds **and** runs:

| Your OS        | Double-click this | What it does |
|----------------|-------------------|--------------|
| **Windows**    | `run.bat`         | Finds make/gcc/MSVC, builds `*.exe`, starts server |
| **macOS**      | `run.command`     | Opens Terminal, builds, starts server |
| **Linux**      | `run.sh`          | Builds, starts server (double-click → "Run in Terminal", or run it) |

Each launcher detects its environment, picks whatever C toolchain is installed,
builds, and launches the server on port 8080 (pass a port to override). You can
also run them from a terminal:
```bash
./run.sh 9000          # macOS / Linux
run.bat 9000           # Windows
```

> First-time setup if needed: `chmod +x run.sh run.command` (POSIX). On macOS,
> if a double-click is blocked, right-click `run.command` → **Open** once.

### Manual build with make
```bash
make            # compiles build/server and build/client (or *.exe on Windows)
```

### Run the server
```bash
./build/server            # listens on default port 8080
./build/server 9000       # or pick a port
```

### Connect clients (open more terminals)
Using the included client:
```bash
./build/client 127.0.0.1 8080
```
Or with standard tools — no client needed:
```bash
nc 127.0.0.1 8080
# or
telnet 127.0.0.1 8080
```

### Try it
1. Start the server.
2. Open 2–3 client terminals and connect.
3. In each, type a nickname and press Enter.
4. Type messages — they appear in all the *other* clients instantly.
5. Close a client (Ctrl+C) — the others see `*** name has left the chat ***`.

### Clean up
```bash
make clean      # removes the build/ directory
```

---

## 4b. Cross-Platform Notes (macOS / Linux / Windows)

The **same source files** compile and run on all three operating systems. The
file `include/netcompat.h` is a thin shim that maps one small API onto each OS:

| Concern        | POSIX (macOS/Linux) | Windows (Winsock2)        |
|----------------|---------------------|---------------------------|
| Headers        | `<sys/socket.h>` …  | `<winsock2.h>`, `<ws2tcpip.h>` |
| Startup        | nothing             | `WSAStartup()` / `WSACleanup()` |
| Socket type    | `int`               | `SOCKET`                  |
| "no socket"    | `-1`                | `INVALID_SOCKET`          |
| Close a socket | `close()`           | `closesocket()`           |
| Errors         | `errno` / `perror`  | `WSAGetLastError()`       |

The server logic — sockets, `select()`, the client array, broadcast — is
identical everywhere. Only two things vary, both isolated behind `#ifdef`:
1. **Startup/teardown**: `net_init()` / `net_cleanup()` (Winsock needs them).
2. **The test client's input loop**: POSIX `select()` can watch the keyboard and
   the socket together; Windows `select()` works only on sockets, so the client
   there uses a tiny background thread to receive while the main thread reads
   the keyboard. **The server itself stays single-threaded on every platform.**

### Building on Windows
Use **MSYS2 / MinGW-w64** (which provide `gcc` and `make`), then just:
```bash
make            # produces build/server.exe and build/client.exe
```
The Makefile auto-detects Windows and links the Winsock library (`-lws2_32`).

Or compile by hand with any MinGW gcc:
```bash
gcc -Iinclude -std=c11 -o server.exe src/server.c -lws2_32
gcc -Iinclude -std=c11 -o client.exe src/client.c -lws2_32
```
With **MSVC** (`cl.exe`) the `#pragma comment(lib, "ws2_32.lib")` in
`netcompat.h` links Winsock automatically — no extra flag needed.

> Verified: both `server.exe` and `client.exe` cross-compile cleanly for
> 64-bit Windows with `-Wall -Wextra` (zero warnings) using MinGW-w64.

---

## 5. Key Concepts Cheat-Sheet

| Concept | Role in this project |
|---|---|
| `socket()` | Create an endpoint for communication |
| `bind()` | Attach the socket to a local port |
| `listen()` | Mark the socket as accepting connections |
| `accept()` | Pull one new client off the queue → new dedicated fd |
| `select()` | Wait on many fds at once (the heart of single-threaded concurrency) |
| `fd_set` / `FD_SET` / `FD_ISSET` | The bitmask of fds and macros to manipulate it |
| `read()` / `write()` | Receive / send bytes over a socket |
| `SO_REUSEADDR` | Restart the server immediately without "Address already in use" |
| fixed `client_t[]` | Track all connected users without dynamic memory |

---

## 6. Possible Extensions
- `/nick`, `/who`, `/quit` commands (the `registered` flag makes this easy).
- Private messages (`/msg bob hi`) — look up the target nick in the array.
- Show uptime using the stored `join_time`.
- Per-client outbound buffers for fully non-blocking writes under load.

---

*Single thread. No locks. Many clients. This is the foundation real messaging
systems are built on.*
