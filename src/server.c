/*
 * server.c
 * =============================================================================
 * SINGLE-THREADED, CROSS-PLATFORM TCP CHAT SERVER (macOS, Linux, Windows).
 *
 * Uses BSD sockets + select() for I/O multiplexing. Builds and runs natively on
 * POSIX systems and on Windows (Winsock2) thanks to the thin shim in
 * include/netcompat.h — the logic below is written ONCE for all platforms.
 *
 * WHAT IT DOES
 *   - Listens on a TCP port.
 *   - Accepts MANY clients at once WITHOUT using threads or fork().
 *   - The first line a client sends becomes its nickname.
 *   - Any later line is broadcast to every OTHER connected client.
 *   - Handles clients joining and leaving cleanly.
 *
 * THE BIG IDEA: select()
 *   A normal recv() BLOCKS — it freezes the program until data arrives. With
 *   one thread and many clients, that would be a disaster: while we wait on
 *   client A, clients B and C are ignored.
 *
 *   select() solves this. We hand the kernel a SET of socket handles and ask:
 *   "Tell me which of these are ready to read RIGHT NOW." select() blocks once
 *   for ALL of them together, then returns the ready ones. We only recv() from
 *   sockets guaranteed to have data, so we never freeze. This is "I/O
 *   multiplexing": one thread juggling many connections.
 * =============================================================================
 */

/* ------------------------------- Headers ---------------------------------- */
#include <stdio.h>        /* printf, fprintf                                   */
#include <stdlib.h>       /* exit, atoi, EXIT_FAILURE                          */
#include <string.h>       /* memset, strlen, strncpy, strcspn, snprintf        */
#include <errno.h>        /* errno, EINTR (POSIX only; guarded below)          */
#include <time.h>         /* time(), used for join_time                        */

#include "netcompat.h"    /* cross-platform socket layer (sock_t, send, etc.)  */
#include "server.h"       /* OUR shared definitions (client_t, limits, etc.)   */

/* =============================================================================
 * SECTION 1: Small networking helpers
 * ========================================================================== */

/*
 * create_listening_socket()
 * Builds the "listening" socket: the one that accepts NEW connections.
 * Returns the socket handle, or exits the program on fatal error.
 */
sock_t create_listening_socket(int port)
{
    sock_t listen_fd;              /* the socket handle we will return         */
    int    opt = 1;               /* used to turn a socket option ON          */
    struct sockaddr_in addr;      /* holds the IP address + port to bind to   */

    /* 1) Create the socket.
     *    AF_INET     = IPv4 address family.
     *    SOCK_STREAM = stream socket => TCP (reliable, ordered, connection).
     *    0           = let the system pick the default protocol (TCP here). */
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (!SOCK_VALID(listen_fd)) {        /* portable "did it fail?" check     */
        net_perror("socket");            /* prints the OS-specific reason     */
        exit(EXIT_FAILURE);
    }

    /* 2) Allow quick restart of the server.
     *    Without SO_REUSEADDR, after you stop the server the port lingers in a
     *    "TIME_WAIT" state and bind() would fail with "Address already in use".
     *    The option value is passed as a char* for Windows compatibility. */
    if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR,
                   (const char *)&opt, sizeof(opt)) < 0) {
        net_perror("setsockopt");
        exit(EXIT_FAILURE);
    }

    /* 3) Describe the local address we want to bind to.
     *    memset zeroes the whole struct first so no stray bytes remain. */
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;            /* IPv4 again                   */
    addr.sin_addr.s_addr = htonl(INADDR_ANY);  /* accept on ANY local NIC     */
    addr.sin_port        = htons((unsigned short)port);
    /* htons = host-to-network short: networks use big-endian byte order, so we
     * convert the port number into that order. */

    /* 4) bind(): attach the socket to that address+port on this machine. */
    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        net_perror("bind");
        exit(EXIT_FAILURE);
    }

    /* 5) listen(): mark the socket as PASSIVE, i.e. ready to accept().
     *    BACKLOG is how many not-yet-accepted connections may queue up. */
    if (listen(listen_fd, BACKLOG) < 0) {
        net_perror("listen");
        exit(EXIT_FAILURE);
    }

    return listen_fd;             /* hand the ready listening socket back      */
}

/*
 * send_to_client()
 * Write one text message to a single client's socket.
 * send() may transmit fewer bytes than asked ("short write"), so we loop until
 * the whole message is delivered or an error happens.
 */
void send_to_client(sock_t fd, const char *msg)
{
    size_t len  = strlen(msg);     /* total bytes we want to send              */
    size_t sent = 0;               /* bytes successfully sent so far           */

    while (sent < len) {           /* keep going until everything is out       */
        /* send() works on every platform; the final 0 means "no flags". */
        int n = send(fd, msg + sent, (int)(len - sent), 0);
        if (n <= 0) {              /* <=0 means the connection broke           */
            return;                /* give up; the main loop will clean it up  */
        }
        sent += (size_t)n;         /* advance past the bytes we just sent      */
    }
}

/*
 * broadcast()
 * Send `msg` to every REGISTERED client, skipping the one whose fd == except_fd.
 * (We skip the sender so they don't see an echo of their own message.)
 * Pass except_fd = INVALID_SOCK to send to everybody (server announcements).
 */
void broadcast(client_t *clients, const char *msg, sock_t except_fd)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        /* Only message slots that are: in use, fully joined, not the sender. */
        if (SOCK_VALID(clients[i].fd) &&
            clients[i].registered &&
            clients[i].fd != except_fd) {
            send_to_client(clients[i].fd, msg);
        }
    }
}

/* =============================================================================
 * SECTION 2: Client-array bookkeeping helpers
 * ========================================================================== */

/*
 * init_clients()
 * Mark every slot in the array as EMPTY. We use INVALID_SOCK as the "free"
 * sentinel because a valid socket handle is never equal to it.
 */
static void init_clients(client_t *clients)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd         = INVALID_SOCK; /* empty slot                    */
        clients[i].registered = 0;            /* not joined                    */
        clients[i].nick[0]    = '\0';         /* empty nickname string         */
        clients[i].join_time  = 0;            /* no join time yet              */
    }
}

/*
 * add_client()
 * Find the first free slot and store the new client's fd + join time there.
 * Returns the slot index on success, or -1 if the server is full.
 */
static int add_client(client_t *clients, sock_t fd)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!SOCK_VALID(clients[i].fd)) {     /* found an empty slot           */
            clients[i].fd         = fd;
            clients[i].registered = 0;        /* must send a nickname first    */
            clients[i].join_time  = time(NULL); /* record the join moment      */
            clients[i].nick[0]    = '\0';
            return i;
        }
    }
    return -1;                                /* no room left                  */
}

/*
 * remove_client()
 * Close the socket and free the slot so it can be reused by someone else.
 */
static void remove_client(client_t *clients, int slot)
{
    CLOSESOCK(clients[slot].fd);    /* tell the OS we're done with this socket  */
    clients[slot].fd         = INVALID_SOCK; /* mark the slot free again        */
    clients[slot].registered = 0;
    clients[slot].nick[0]    = '\0';
    clients[slot].join_time  = 0;
}

/* =============================================================================
 * SECTION 3: Per-client message handling
 * ========================================================================== */

/*
 * trim_newline()
 * Telnet / terminals end a line with "\n" or "\r\n". We chop the first
 * carriage-return or newline so nicknames and messages stay clean.
 */
static void trim_newline(char *s)
{
    /* strcspn returns the length of the part of `s` BEFORE the first char that
     * appears in "\r\n". Writing '\0' there cuts the string off at that point. */
    s[strcspn(s, "\r\n")] = '\0';
}

/*
 * handle_registration()
 * The client's FIRST line is treated as their nickname. We store it, mark them
 * registered, greet them, and announce their arrival to everyone else.
 */
static void handle_registration(client_t *clients, int slot, char *line)
{
    char msg[BUF_SIZE + NICK_LEN]; /* scratch buffer for the messages we build */

    /* If the user just pressed Enter with no name, give them a default that
     * includes the slot number so it stays unique. */
    if (line[0] == '\0') {
        snprintf(clients[slot].nick, NICK_LEN, "guest%d", slot);
    } else {
        /* Copy at most NICK_LEN-1 chars so there's always room for the '\0'. */
        strncpy(clients[slot].nick, line, NICK_LEN - 1);
        clients[slot].nick[NICK_LEN - 1] = '\0'; /* guarantee termination     */
    }

    clients[slot].registered = 1;  /* from now on, lines are chat messages     */

    /* Private welcome to the new user. */
    snprintf(msg, sizeof(msg),
             "*** Welcome, %s! You are now connected. ***\n",
             clients[slot].nick);
    send_to_client(clients[slot].fd, msg);

    /* Public announcement to everybody else. */
    snprintf(msg, sizeof(msg),
             "*** %s has joined the chat ***\n", clients[slot].nick);
    broadcast(clients, msg, clients[slot].fd);

    /* Mirror it in the server's own console log. */
    printf("[+] %s registered (slot %d)\n", clients[slot].nick, slot);
}

/*
 * handle_chat_message()
 * For an already-registered client, format "nick: message" and broadcast it to
 * all the OTHER clients.
 */
static void handle_chat_message(client_t *clients, int slot, char *line)
{
    char msg[BUF_SIZE + NICK_LEN];

    if (line[0] == '\0') {
        return;   /* ignore empty lines (user pressed Enter on nothing)        */
    }

    snprintf(msg, sizeof(msg), "%s: %s\n", clients[slot].nick, line);
    broadcast(clients, msg, clients[slot].fd);   /* everyone but the sender    */

    printf("[msg] %s", msg);   /* server-side log (msg already ends in '\n')   */
}

/* =============================================================================
 * SECTION 4: main() — the program entry point and the select() event loop
 * ========================================================================== */

int main(int argc, char *argv[])
{
    /* Choose the port: use the command-line argument if given, else default.
     * argv[1] is the first user-supplied word, e.g. ./server 9000.           */
    int port = (argc > 1) ? atoi(argv[1]) : DEFAULT_PORT;

    /* Make stdout LINE-buffered: each "\n" we print is flushed immediately, so
     * logs appear in real time even when redirected to a file. */
    setvbuf(stdout, NULL, _IOLBF, 0);

    /* Start the network library. On Windows this is WSAStartup(); on POSIX it
     * does nothing. MUST happen before any socket call. */
    if (net_init() != 0) {
        fprintf(stderr, "Failed to initialize networking.\n");
        return EXIT_FAILURE;
    }

    client_t clients[MAX_CLIENTS]; /* THE fixed array of client structs        */
    init_clients(clients);         /* start with every slot empty              */

    /* Build the listening socket (Section 1). */
    sock_t listen_fd = create_listening_socket(port);
    printf("TCP Chat Server listening on port %d (max %d clients)\n",
           port, MAX_CLIENTS);

    /*
     * fd_set is a structure the kernel uses to track which sockets we care
     * about.
     *   master_set  = the long-lived set of ALL sockets we want to watch.
     *   working_set = a throwaway copy we hand to select() each loop, because
     *                 select() MODIFIES the set it's given (leaving only the
     *                 ready ones). So we re-copy master into working every loop.
     */
    fd_set master_set, working_set;

    FD_ZERO(&master_set);              /* empty the set                        */
    FD_SET(listen_fd, &master_set);    /* watch the listening socket           */

    /* select() on POSIX needs the highest socket value, plus one (it scans
     * 0..max_fd). On Windows this argument is ignored, but tracking it is
     * harmless and keeps ONE code path for both platforms. */
    sock_t max_fd = listen_fd;

    /* ----------------------------- The event loop ------------------------- */
    for (;;) {                         /* run forever (until killed)           */

        working_set = master_set;      /* fresh copy for this iteration        */

        /*
         * select() blocks until at least one watched socket is readable.
         *   arg1: max_fd + 1   -> how many fds to scan (ignored on Windows)
         *   arg2: &working_set -> sockets to check for READ readiness
         *   arg3: NULL         -> we don't watch for write readiness
         *   arg4: NULL         -> nor for exceptional conditions
         *   arg5: NULL         -> NULL timeout => wait indefinitely
         * Return value = number of ready sockets (or -1 on error).
         */
        int ready = select((int)(max_fd + 1), &working_set, NULL, NULL, NULL);
        if (ready < 0) {
#ifndef _WIN32
            if (errno == EINTR) {
                continue;  /* a signal interrupted select(); just loop again   */
            }
#endif
            net_perror("select");
            break;          /* a real error: leave the loop and shut down      */
        }

        /*
         * Walk through every possible socket value. If it is set in
         * working_set, the kernel told us it's ready to read. We then figure
         * out whether that socket is the listening one (=> a NEW client) or an
         * existing client (=> incoming data or a disconnect).
         */
        for (sock_t fd = 0; fd <= max_fd; fd++) {

            if (!FD_ISSET(fd, &working_set)) {
                continue;   /* this socket isn't ready; skip it                */
            }

            /* ---------- CASE A: activity on the LISTENING socket ---------- */
            if (fd == listen_fd) {
                struct sockaddr_in cli_addr;            /* client's address    */
                socklen_t          cli_len = sizeof(cli_addr);

                /* accept() pulls the next pending connection off the queue and
                 * returns a BRAND NEW socket dedicated to that one client.
                 * The listening socket itself keeps listening. */
                sock_t new_fd = accept(listen_fd,
                                       (struct sockaddr *)&cli_addr, &cli_len);
                if (!SOCK_VALID(new_fd)) {
                    net_perror("accept");
                    continue;                 /* skip this failed accept       */
                }

                /* Try to file the newcomer into our client array. */
                int slot = add_client(clients, new_fd);
                if (slot < 0) {
                    /* Server is full: politely refuse and close the socket.   */
                    const char *full = "Server full. Try again later.\n";
                    send_to_client(new_fd, full);
                    CLOSESOCK(new_fd);
                    printf("[!] Rejected a client: server full\n");
                    continue;
                }

                /* Start watching this new client's socket with select(). */
                FD_SET(new_fd, &master_set);
                if (new_fd > max_fd) {
                    max_fd = new_fd;          /* track the new highest socket   */
                }

                /* Convert the numeric IP to readable text for the log. */
                char ipstr[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &cli_addr.sin_addr, ipstr, sizeof(ipstr));
                printf("[*] New connection from %s:%d (slot %d)\n",
                       ipstr, ntohs(cli_addr.sin_port), slot);

                /* Prompt the client to pick a nickname. */
                send_to_client(new_fd, "Enter your nickname: ");

            /* ---------- CASE B: activity on an EXISTING client ------------ */
            } else {
                char buf[BUF_SIZE];           /* temporary read buffer         */

                /* recv() pulls bytes the client sent. Returns:
                 *   > 0  : that many bytes were read
                 *   == 0 : the client closed the connection (EOF)
                 *   < 0  : an error occurred                                  */
                int nbytes = recv(fd, buf, sizeof(buf) - 1, 0);

                if (nbytes <= 0) {
                    /* ---- The client disconnected (or errored) ---- */

                    /* Find which slot owns this fd so we can announce + free.  */
                    int slot = -1;
                    for (int i = 0; i < MAX_CLIENTS; i++) {
                        if (clients[i].fd == fd) { slot = i; break; }
                    }

                    if (slot != -1) {
                        /* If they had a name, tell everyone they left. */
                        if (clients[slot].registered) {
                            char msg[BUF_SIZE + NICK_LEN];
                            snprintf(msg, sizeof(msg),
                                     "*** %s has left the chat ***\n",
                                     clients[slot].nick);
                            broadcast(clients, msg, fd);
                        }
                        printf("[-] slot %d (%s) disconnected\n",
                               slot, clients[slot].nick[0] ? clients[slot].nick
                                                           : "unregistered");
                        remove_client(clients, slot);   /* close + free slot   */
                    } else {
                        CLOSESOCK(fd);  /* unknown fd: close it defensively     */
                    }

                    /* Stop select() from watching this now-dead socket. */
                    FD_CLR(fd, &master_set);

                } else {
                    /* ---- We received real data ---- */
                    buf[nbytes] = '\0';     /* turn raw bytes into a C string   */
                    trim_newline(buf);      /* strip trailing \r and \n         */

                    /* Locate this fd's slot in the array. */
                    int slot = -1;
                    for (int i = 0; i < MAX_CLIENTS; i++) {
                        if (clients[i].fd == fd) { slot = i; break; }
                    }
                    if (slot == -1) {
                        continue;           /* shouldn't happen, but be safe    */
                    }

                    /* First line => nickname; later lines => chat messages. */
                    if (!clients[slot].registered) {
                        handle_registration(clients, slot, buf);
                    } else {
                        handle_chat_message(clients, slot, buf);
                    }
                }
            }
        } /* end for(fd) */
    } /* end for(;;) event loop */

    /* If we ever break out of the loop, clean up. */
    CLOSESOCK(listen_fd);
    net_cleanup();          /* WSACleanup() on Windows; no-op on POSIX         */
    return 0;
}
