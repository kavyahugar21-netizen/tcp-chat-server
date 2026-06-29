/*
 * netcompat.h
 * -----------------------------------------------------------------------------
 * CROSS-PLATFORM networking compatibility layer.
 *
 * POSIX systems (macOS, Linux, BSD) and Windows both have BSD-style sockets,
 * but the surrounding details differ:
 *
 *            POSIX (macOS/Linux)        Windows (Winsock2)
 *   header   <sys/socket.h> ...         <winsock2.h>, <ws2tcpip.h>
 *   startup  (nothing needed)           WSAStartup() / WSACleanup()
 *   type     int                        SOCKET (unsigned)
 *   invalid  -1                         INVALID_SOCKET
 *   close    close()                    closesocket()
 *   error    errno / perror()           WSAGetLastError()
 *
 * This header hides ALL of those differences behind a tiny common API so that
 * server.c and client.c can be written ONCE and built on every OS:
 *
 *   sock_t           -> a socket handle type that works everywhere
 *   INVALID_SOCK     -> the "no socket" value
 *   SOCK_VALID(s)    -> true if a socket call succeeded
 *   CLOSESOCK(s)     -> close a socket
 *   net_init()       -> start the network library (no-op on POSIX)
 *   net_cleanup()    -> shut the network library down (no-op on POSIX)
 *   net_perror(msg)  -> print the last socket error in a readable way
 *
 * NOTE: we use send()/recv() (not write()/read()) for socket I/O because
 * read()/write() do NOT work on sockets on Windows, while send()/recv() exist
 * and behave the same on every platform.
 * -----------------------------------------------------------------------------
 */
#ifndef NETCOMPAT_H
#define NETCOMPAT_H

#include <stdio.h>   /* fprintf used by net_perror */

/* ============================ WINDOWS BRANCH ============================== */
#ifdef _WIN32

  /* Trim rarely-used parts of <windows.h> that winsock2 might pull in. */
  #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
  #endif

  #include <winsock2.h>   /* core Winsock 2 API: socket, bind, select, ...   */
  #include <ws2tcpip.h>   /* inet_ntop, inet_pton, socklen_t                 */

  /* When compiling with Microsoft's compiler (MSVC), this line auto-links the
   * Winsock library. With MinGW/gcc it is ignored, and the Makefile adds the
   * equivalent flag (-lws2_32) instead. */
  #ifdef _MSC_VER
    #pragma comment(lib, "ws2_32.lib")
  #endif

  typedef SOCKET sock_t;                  /* Windows socket handle type       */
  #define INVALID_SOCK   INVALID_SOCKET   /* value returned on failure        */
  #define SOCK_VALID(s)  ((s) != INVALID_SOCKET)
  #define CLOSESOCK(s)   closesocket(s)   /* Windows uses closesocket()        */

  /* Start Winsock. MUST be called once before any socket function. Returns 0
   * on success. MAKEWORD(2,2) asks for Winsock version 2.2. */
  static int net_init(void)
  {
      WSADATA wsa;
      return WSAStartup(MAKEWORD(2, 2), &wsa);
  }

  /* Release Winsock resources at program exit. */
  static void net_cleanup(void)
  {
      WSACleanup();
  }

  /* On Windows, socket errors live in WSAGetLastError(), not errno. */
  static void net_perror(const char *msg)
  {
      fprintf(stderr, "%s: Winsock error %d\n", msg, WSAGetLastError());
  }

/* ============================ POSIX BRANCH =============================== */
#else

  #include <unistd.h>      /* close(), STDIN_FILENO, read(), write()         */
  #include <sys/types.h>
  #include <sys/socket.h>  /* socket(), bind(), accept(), send(), recv()     */
  #include <netinet/in.h>  /* struct sockaddr_in, htons, INADDR_ANY          */
  #include <arpa/inet.h>   /* inet_ntop(), inet_pton()                       */
  #include <sys/select.h>  /* select(), fd_set, FD_* macros                  */

  typedef int sock_t;                  /* on POSIX a socket is just an int    */
  #define INVALID_SOCK   (-1)          /* failed calls return -1              */
  #define SOCK_VALID(s)  ((s) >= 0)
  #define CLOSESOCK(s)   close(s)      /* POSIX closes sockets with close()    */

  static int  net_init(void)    { return 0; }  /* nothing to start up         */
  static void net_cleanup(void) { }            /* nothing to clean up         */

  /* perror() already reports errno-based socket errors nicely. */
  #define net_perror(msg) perror(msg)

#endif /* _WIN32 */

#endif /* NETCOMPAT_H */
