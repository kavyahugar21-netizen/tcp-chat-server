/*
 * client.c
 * =============================================================================
 * A minimal, CROSS-PLATFORM command-line CHAT CLIENT for testing the server.
 *
 * You don't strictly need this — on POSIX `telnet`/`nc` also work — but having
 * our own client makes the project complete and dependency-free on Windows too.
 *
 * THE CHALLENGE: a chat client must do TWO things at once:
 *   (1) watch the KEYBOARD for text you type, and
 *   (2) watch the SOCKET for messages other people send.
 *
 * HOW WE DO IT (and why it differs per OS):
 *   - POSIX (macOS/Linux): select() can watch the keyboard (fd 0) AND the
 *     socket at the same time, so we use one clean single-threaded loop.
 *   - Windows: select() works ONLY on sockets, not on console input. So there
 *     we run a tiny background thread that receives from the socket, while the
 *     main thread reads the keyboard. (The server still stays single-threaded;
 *     this thread is only in the helper client.)
 * =============================================================================
 */

#include <stdio.h>        /* printf, fgets, fflush                            */
#include <stdlib.h>       /* exit, atoi, EXIT_FAILURE                          */
#include <string.h>       /* memset, strlen                                   */

#include "netcompat.h"    /* cross-platform sockets (sock_t, send, recv, ...) */

#ifdef _WIN32
#include <process.h>      /* _beginthreadex() for the receive thread          */
#endif

#define BUF_SIZE 1024     /* read/write buffer size                           */

/* ============================ WINDOWS RECEIVER =========================== */
#ifdef _WIN32

static sock_t g_sock;     /* the connected socket, shared with the thread     */

/*
 * recv_thread()
 * Runs on its own thread on Windows. It just loops forever printing whatever
 * the server sends, until the connection closes. _beginthreadex requires this
 * exact signature: `unsigned __stdcall fn(void *)`.
 */
static unsigned __stdcall recv_thread(void *arg)
{
    (void)arg;            /* we use the global g_sock instead of arg          */
    char buf[BUF_SIZE];
    int  n;

    while ((n = recv(g_sock, buf, sizeof(buf) - 1, 0)) > 0) {
        buf[n] = '\0';            /* NUL-terminate so we can print it          */
        printf("%s", buf);        /* show the incoming message                 */
        fflush(stdout);           /* force it to appear immediately            */
    }

    printf("\nServer closed the connection.\n");
    exit(0);                      /* end the whole program                     */
    return 0;                     /* (never reached, keeps compiler happy)     */
}
#endif /* _WIN32 */

int main(int argc, char *argv[])
{
    /* Usage: ./client [server_ip] [port].  Defaults to localhost:8080. */
    const char *ip   = (argc > 1) ? argv[1] : "127.0.0.1";
    int         port = (argc > 2) ? atoi(argv[2]) : 8080;

    /* Start the network library (WSAStartup on Windows; no-op on POSIX). */
    if (net_init() != 0) {
        fprintf(stderr, "Failed to initialize networking.\n");
        return EXIT_FAILURE;
    }

    /* 1) Create a TCP socket (same family/type as the server). */
    sock_t sock = socket(AF_INET, SOCK_STREAM, 0);
    if (!SOCK_VALID(sock)) { net_perror("socket"); exit(EXIT_FAILURE); }

    /* 2) Fill in the SERVER's address we want to connect to. */
    struct sockaddr_in srv;
    memset(&srv, 0, sizeof(srv));
    srv.sin_family = AF_INET;
    srv.sin_port   = htons((unsigned short)port);   /* port -> network order   */

    /* inet_pton: turn the text IP ("127.0.0.1") into the binary form the
     * kernel needs. Returns 1 on success. */
    if (inet_pton(AF_INET, ip, &srv.sin_addr) != 1) {
        fprintf(stderr, "Invalid IP address: %s\n", ip);
        exit(EXIT_FAILURE);
    }

    /* 3) connect(): perform the TCP three-way handshake with the server. */
    if (connect(sock, (struct sockaddr *)&srv, sizeof(srv)) < 0) {
        net_perror("connect");
        exit(EXIT_FAILURE);
    }

    printf("Connected to %s:%d. Type messages and press Enter. Ctrl+C to quit.\n",
           ip, port);

/* ============================ WINDOWS PATH =============================== */
#ifdef _WIN32
    /* Hand the socket to the background receive thread, then read the keyboard
     * here in the main thread and send each line. */
    g_sock = sock;
    _beginthreadex(NULL, 0, recv_thread, NULL, 0, NULL);

    char buf[BUF_SIZE];
    while (fgets(buf, sizeof(buf), stdin) != NULL) {   /* read one typed line  */
        if (send(sock, buf, (int)strlen(buf), 0) <= 0) {
            printf("Failed to send. Connection lost.\n");
            break;
        }
    }

/* ============================ POSIX PATH ================================= */
#else
    fd_set set;                 /* the fd set we hand to select()              */
    char   buf[BUF_SIZE];       /* shared text buffer                          */

    for (;;) {
        FD_ZERO(&set);                    /* clear the set each iteration      */
        FD_SET(STDIN_FILENO, &set);       /* watch fd 0  = the keyboard        */
        FD_SET(sock, &set);               /* watch the server socket           */

        /* The highest fd is whichever of stdin(0) or sock is larger, +1. */
        int maxfd = (sock > STDIN_FILENO ? sock : STDIN_FILENO) + 1;

        /* Block until the keyboard OR the socket has something for us. */
        if (select(maxfd, &set, NULL, NULL, NULL) < 0) {
            net_perror("select");
            break;
        }

        /* --- Did the SERVER send us something? --- */
        if (FD_ISSET(sock, &set)) {
            int n = recv(sock, buf, sizeof(buf) - 1, 0);
            if (n <= 0) {                 /* 0 = server closed the connection   */
                printf("\nServer closed the connection.\n");
                break;
            }
            buf[n] = '\0';                /* NUL-terminate so we can print it   */
            printf("%s", buf);            /* show the incoming message          */
            fflush(stdout);               /* force it to appear immediately     */
        }

        /* --- Did WE type a line? --- */
        if (FD_ISSET(STDIN_FILENO, &set)) {
            /* fgets reads one line (including the '\n') from the keyboard. */
            if (fgets(buf, sizeof(buf), stdin) == NULL) {
                break;                    /* Ctrl+D / end of input              */
            }
            /* Send exactly what we typed to the server. */
            if (send(sock, buf, (int)strlen(buf), 0) <= 0) {
                printf("Failed to send. Connection lost.\n");
                break;
            }
        }
    }
#endif /* _WIN32 */

    CLOSESOCK(sock);                      /* tidy up the socket                 */
    net_cleanup();                        /* WSACleanup() on Windows           */
    return 0;
}
