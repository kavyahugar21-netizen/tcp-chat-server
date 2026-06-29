/*
 * server.h
 * -----------------------------------------------------------------------------
 * This is the shared HEADER file for the TCP Chat Server.
 *
 * A header file (.h) does NOT contain the actual logic. Instead, it contains:
 *   - #define constants (tunable settings used everywhere)
 *   - struct definitions (the shape of our data)
 *   - function "prototypes" (declarations that say "this function exists")
 *
 * Any .c file that wants to use these things just writes:  #include "server.h"
 * This keeps the definitions in ONE place so they never get out of sync.
 * -----------------------------------------------------------------------------
 */

/*
 * "Include guard". The first time this file is included, SERVER_H is not yet
 * defined, so we define it and process the file. If some other file includes
 * server.h a SECOND time, SERVER_H already exists, so everything between
 * #ifndef and #endif is skipped. This prevents "duplicate definition" errors.
 */
#ifndef SERVER_H
#define SERVER_H

/* ------------------------- Standard / project headers --------------------- */
#include <time.h>       /* time_t type, time() function (for join timestamps)  */
#include "netcompat.h"  /* sock_t and the cross-platform socket layer          */

/* ----------------------------- Tunable limits ----------------------------- */

#define DEFAULT_PORT   8080   /* TCP port the server listens on if none given  */
#define MAX_CLIENTS    30     /* Size of our fixed client array (no malloc)    */
#define NICK_LEN       32     /* Max bytes for a nickname (incl. '\0')         */
#define BUF_SIZE       1024   /* Max bytes we read from a socket in one go     */
#define BACKLOG        16     /* Pending-connection queue length for listen()  */

/* -------------------------- The Client structure -------------------------- */
/*
 * Every connected user is described by ONE of these structs. We keep an array
 * of MAX_CLIENTS of them inside the server. This is the "fixed array of structs"
 * required by the task — no dynamic memory, simple and predictable.
 */
typedef struct {
    sock_t fd;                 /* Socket handle for this client. INVALID_SOCK
                                * means "this slot is EMPTY / free".           */
    char   nick[NICK_LEN];     /* The client's chosen display name.            */
    time_t join_time;          /* When the client connected (seconds since
                                * 1970). Used to show uptime / join info.      */
    int    registered;         /* 0 = connected but hasn't sent a nickname yet
                                * 1 = nickname received, fully joined.         */
} client_t;

/* --------------------------- Function prototypes -------------------------- */
/*
 * These tell the compiler the name, return type, and arguments of functions
 * that live in the .c files. They let server.c call helper functions before
 * they are physically defined, and let multiple files share them.
 */

/* Create, bind, and listen on a TCP socket. Returns the listening socket. */
sock_t create_listening_socket(int port);

/* Send a NUL-terminated string to a single client socket. */
void send_to_client(sock_t fd, const char *msg);

/* Send a message to every registered client EXCEPT the one in `except_fd`.
 * Pass except_fd = INVALID_SOCK to send to absolutely everyone. */
void broadcast(client_t *clients, const char *msg, sock_t except_fd);

#endif /* SERVER_H */
