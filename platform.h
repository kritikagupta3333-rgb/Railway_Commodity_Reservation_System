#ifndef PLATFORM_H
#define PLATFORM_H

/*
 * Small portability layer so the same code builds on Windows
 * (Winsock + BCrypt) and on Linux (POSIX sockets + OpenSSL).
 */

#ifdef _WIN32

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

typedef CRITICAL_SECTION platform_mutex;
#define platform_mutex_init(m)   InitializeCriticalSection(m)
#define platform_mutex_lock(m)   EnterCriticalSection(m)
#define platform_mutex_unlock(m) LeaveCriticalSection(m)

#else /* POSIX */

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <strings.h>
#include <pthread.h>

typedef int SOCKET;

#define INVALID_SOCKET (-1)
#define SOCKET_ERROR   (-1)
#define SD_SEND        SHUT_WR
#define closesocket(s) close(s)
#define _stricmp       strcasecmp
#define _strnicmp      strncasecmp

typedef pthread_mutex_t platform_mutex;
#define platform_mutex_init(m)   pthread_mutex_init((m), NULL)
#define platform_mutex_lock(m)   pthread_mutex_lock(m)
#define platform_mutex_unlock(m) pthread_mutex_unlock(m)

#endif

#endif
