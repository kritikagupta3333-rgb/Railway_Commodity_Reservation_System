#define _CRT_SECURE_NO_WARNINGS

#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <signal.h>
#include <stdint.h>
#ifdef _WIN32
#include <process.h>
#endif

#include "database.h"
#include "auth.h"
#include "booking.h"

#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#endif

#define DEFAULT_PORT 8080
#define RECV_TIMEOUT_SECONDS 15
#define BUFFER_SIZE 32768

void api_commodities(SOCKET client, MYSQL *db);
void api_trains(SOCKET client, MYSQL *db);
void api_availability(SOCKET client, MYSQL *db, const char *query);

static int send_all(SOCKET client, const char *data, int length)
{
    int sent = 0;

    while (sent < length) {
        int result = send(client, data + sent, length - sent, 0);

        if (result == SOCKET_ERROR || result == 0)
            return 0;

        sent += result;
    }

    return 1;
}

static void send_response(SOCKET client, int status,
                          const char *content_type, const char *body)
{
    char header[1024];
    const char *status_text = "OK";

    if (status == 400) status_text = "Bad Request";
    if (status == 401) status_text = "Unauthorized";
    if (status == 404) status_text = "Not Found";
    if (status == 500) status_text = "Internal Server Error";

    int body_length = (int)strlen(body);

    snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %d\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Headers: Content-Type\r\n"
        "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
        "Connection: close\r\n\r\n",
        status, status_text, content_type, body_length);

    send_all(client, header, (int)strlen(header));
    send_all(client, body, body_length);
}

static void send_json_error(SOCKET client, int status, const char *message)
{
    char body[512];

    snprintf(body, sizeof(body),
        "{\"success\":false,\"message\":\"%s\"}", message);

    send_response(client, status, "application/json", body);
}

static void get_mime_type(const char *path, char *mime, size_t size)
{
    const char *extension = strrchr(path, '.');

    if (!extension) {
        snprintf(mime, size, "application/octet-stream");
        return;
    }

    if (_stricmp(extension, ".html") == 0)
        snprintf(mime, size, "text/html; charset=utf-8");
    else if (_stricmp(extension, ".css") == 0)
        snprintf(mime, size, "text/css; charset=utf-8");
    else if (_stricmp(extension, ".js") == 0)
        snprintf(mime, size, "application/javascript; charset=utf-8");
    else if (_stricmp(extension, ".json") == 0)
        snprintf(mime, size, "application/json");
    else if (_stricmp(extension, ".png") == 0)
        snprintf(mime, size, "image/png");
    else if (_stricmp(extension, ".jpg") == 0 ||
             _stricmp(extension, ".jpeg") == 0)
        snprintf(mime, size, "image/jpeg");
    else if (_stricmp(extension, ".ico") == 0)
        snprintf(mime, size, "image/x-icon");
    else
        snprintf(mime, size, "application/octet-stream");
}

static void serve_file(SOCKET client, const char *path)
{
    FILE *file = fopen(path, "rb");

    if (!file) {
        send_json_error(client, 404, "Requested page was not found.");
        return;
    }

    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    rewind(file);

    if (file_size < 0 || file_size > 10 * 1024 * 1024) {
        fclose(file);
        send_json_error(client, 500, "Unable to read requested file.");
        return;
    }

    char *content = (char *)malloc((size_t)file_size + 1);

    if (!content) {
        fclose(file);
        send_json_error(client, 500, "Server memory error.");
        return;
    }

    size_t bytes_read = fread(content, 1, (size_t)file_size, file);
    fclose(file);

    char mime[128];
    get_mime_type(path, mime, sizeof(mime));

    char header[1024];

    snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Cache-Control: no-cache\r\n"
        "Connection: close\r\n\r\n",
        mime, bytes_read);

    send_all(client, header, (int)strlen(header));
    send_all(client, content, (int)bytes_read);

    free(content);
}

static void handle_request(SOCKET client, MYSQL *db, char *request)
{
    char method[16] = {0};
    char path[2048] = {0};
    char query[2048] = {0};

    char *headers_end = strstr(request, "\r\n\r\n");

    if (!headers_end) {
        send_json_error(client, 400, "Invalid HTTP request.");
        return;
    }

    char *body = headers_end + 4;
    *headers_end = '\0';

    if (sscanf(request, "%15s %2047s", method, path) != 2) {
        send_json_error(client, 400, "Invalid request line.");
        return;
    }

    if (strcmp(method, "OPTIONS") == 0) {
        send_response(client, 200, "text/plain", "");
        return;
    }

    if (strcmp(method, "GET") == 0) {

        /* Ignore ?query on page URLs (e.g. /booking?x=1). */
        if (strncmp(path, "/api/", 5) != 0) {
            char *question = strchr(path, '?');
            if (question)
                *question = '\0';
        }

        if (strcmp(path, "/healthz") == 0) {
            send_response(client, 200, "text/plain", "ok");
            return;
        }

        if (strcmp(path, "/") == 0 ||
            strcmp(path, "/index.html") == 0) {
            serve_file(client, "templates/index.html");
            return;
        }

        if (strcmp(path, "/availability") == 0) {
            serve_file(client, "templates/availability.html");
            return;
        }

        if (strcmp(path, "/booking") == 0) {
            serve_file(client, "templates/booking.html");
            return;
        }

        if (strcmp(path, "/commodity") == 0) {
            serve_file(client, "templates/commodity.html");
            return;
        }

        if (strcmp(path, "/status") == 0) {
            serve_file(client, "templates/status.html");
            return;
        }

        if (strncmp(path, "/static/", 8) == 0) {
            if (strstr(path, "..")) {
                send_json_error(client, 400, "Invalid file path.");
                return;
            }

            char file_path[2200];
            snprintf(file_path, sizeof(file_path), ".%s", path);
            serve_file(client, file_path);
            return;
        }

        if (strcmp(path, "/api/commodities") == 0) {
            api_commodities(client, db);
            return;
        }

        if (strcmp(path, "/api/trains") == 0) {
            api_trains(client, db);
            return;
        }

        if (strncmp(path, "/api/availability", 17) == 0) {
            char *question = strchr(path, '?');

            if (question != NULL) {
                snprintf(query, sizeof(query), "%s", question + 1);
            }

            api_availability(client, db, query);
            return;
        }

        if (strncmp(path, "/api/status", 11) == 0) {
            char *question = strchr(path, '?');

            if (question != NULL) {
                snprintf(query, sizeof(query), "%s", question + 1);
            }

            api_booking_status(client, db, query, request);
            return;
        }

        if (strcmp(path, "/api/mybookings") == 0) {
            api_my_bookings(client, db, request);
            return;
        }

        if (strcmp(path, "/api/me") == 0) {
            api_me(client, db, request);
            return;
        }

        send_json_error(client, 404, "Endpoint not found.");
        return;
    }

    if (strcmp(method, "POST") == 0) {

        if (strcmp(path, "/api/register") == 0) {
            api_register(client, db, body);
            return;
        }

        if (strcmp(path, "/api/login") == 0) {
            api_login(client, db, body);
            return;
        }

        if (strcmp(path, "/api/logout") == 0) {
            api_logout(client, db, request);
            return;
        }

        if (strcmp(path, "/api/change-password") == 0) {
            api_change_password(client, db, body, request);
            return;
        }

        if (strcmp(path, "/api/forgot-password") == 0) {
            api_forgot_password(client, db, body);
            return;
        }

        if (strcmp(path, "/api/delete-account") == 0) {
            api_delete_account(client, db, body, request);
            return;
        }

        if (strcmp(path, "/api/book") == 0) {
            api_book(client, db, body, request);
            return;
        }

        if (strcmp(path, "/api/cancel") == 0) {
            api_cancel(client, db, body, request);
            return;
        }

        if (strcmp(path, "/api/pay") == 0) {
            api_pay(client, db, body, request);
            return;
        }

        send_json_error(client, 404, "Endpoint not found.");
        return;
    }

    send_json_error(client, 400, "Unsupported request method.");
}

/* One database connection shared by all requests, used one at a time. */
static MYSQL *g_db = NULL;
static platform_mutex g_db_lock;

static void set_recv_timeout(SOCKET client)
{
#ifdef _WIN32
    DWORD timeout = RECV_TIMEOUT_SECONDS * 1000;
#else
    struct timeval timeout;
    timeout.tv_sec = RECV_TIMEOUT_SECONDS;
    timeout.tv_usec = 0;
#endif
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO,
               (const char *)&timeout, sizeof(timeout));
}

/* Proxies may lowercase header names; the handlers expect canonical case. */
static void normalize_headers(char *request)
{
    static const char *names[] = {"Cookie:", "Content-Length:", "Content-Type:"};
    char *header_end = strstr(request, "\r\n\r\n");
    char *line = strstr(request, "\r\n");

    while (line && header_end && line < header_end) {
        line += 2;

        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
            size_t length = strlen(names[i]);

            if (_strnicmp(line, names[i], length) == 0)
                memcpy(line, names[i], length);
        }

        line = strstr(line, "\r\n");
    }
}

/* Read one request (headers + declared body), then answer it. */
static void handle_client(SOCKET client)
{
    char *request = (char *)calloc(1, BUFFER_SIZE);

    if (!request) {
        closesocket(client);
        return;
    }

    set_recv_timeout(client);

    int received = 0;
    int total_received = 0;

    while (total_received < BUFFER_SIZE - 1) {
        received = recv(
            client,
            request + total_received,
            BUFFER_SIZE - 1 - total_received,
            0
        );

        if (received <= 0)
            break;

        total_received += received;
        request[total_received] = '\0';

        char *header_end = strstr(request, "\r\n\r\n");

        if (header_end != NULL) {
            int header_length = (int)(header_end - request) + 4;
            int content_length = 0;

            normalize_headers(request);
            char *length_header = strstr(request, "Content-Length:");

            if (length_header != NULL && length_header < header_end)
                content_length = atoi(length_header + 15);

            if (total_received >= header_length + content_length)
                break;
        }
    }

    if (total_received > 0) {
        request[total_received] = '\0';

        platform_mutex_lock(&g_db_lock);

        if (database_ensure(&g_db))
            handle_request(client, g_db, request);
        else
            send_json_error(client, 500, "Database is unavailable. Please try again.");

        platform_mutex_unlock(&g_db_lock);
    }

    shutdown(client, SD_SEND);
    closesocket(client);
    free(request);
}

#ifdef _WIN32
static unsigned __stdcall client_thread(void *arg)
{
    handle_client((SOCKET)(uintptr_t)arg);
    return 0;
}
#else
static void *client_thread(void *arg)
{
    handle_client((SOCKET)(intptr_t)arg);
    return NULL;
}
#endif

static void start_client_thread(SOCKET client)
{
#ifdef _WIN32
    uintptr_t handle = _beginthreadex(NULL, 0, client_thread,
                                      (void *)(uintptr_t)client, 0, NULL);
    if (handle == 0)
        handle_client(client);
    else
        CloseHandle((HANDLE)handle);
#else
    pthread_t thread;
    pthread_attr_t attr;

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    if (pthread_create(&thread, &attr, client_thread,
                       (void *)(intptr_t)client) != 0)
        handle_client(client);

    pthread_attr_destroy(&attr);
#endif
}

int main(void)
{
    SOCKET server_socket;
    struct sockaddr_in server_address;

    setvbuf(stdout, NULL, _IONBF, 0);

    int port = DEFAULT_PORT;
    const char *port_env = getenv("PORT");
    if (port_env && atoi(port_env) > 0)
        port = atoi(port_env);

    printf("============================================\n");
    printf(" Railway Commodity Reservation System\n");
    printf("============================================\n");

#ifdef _WIN32
    WSADATA wsa;

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        printf("Winsock initialization failed.\n");
        return 1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    if (mysql_library_init(0, NULL, NULL) != 0) {
        printf("MySQL library initialization failed.\n");
        return 1;
    }

    platform_mutex_init(&g_db_lock);

    /* Create tables + sample data unless DB_AUTO_INIT=0. */
    const char *auto_init = getenv("DB_AUTO_INIT");
    if (!auto_init || strcmp(auto_init, "0") != 0) {
        if (database_init_schema())
            printf("Database schema is ready.\n");
        else
            printf("Warning: automatic schema setup failed.\n");
    }

    g_db = database_connect();

    if (!g_db) {
        printf("Database connection failed.\n");
        return 1;
    }

    printf("Database connected successfully.\n");

    server_socket = socket(AF_INET, SOCK_STREAM, 0);

    if (server_socket == INVALID_SOCKET) {
        printf("Socket creation failed.\n");
        database_close(g_db);
        return 1;
    }

    int reuse = 1;

    setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR,
               (const char *)&reuse, sizeof(reuse));

    memset(&server_address, 0, sizeof(server_address));

    server_address.sin_family = AF_INET;
    server_address.sin_addr.s_addr = INADDR_ANY;
    server_address.sin_port = htons((unsigned short)port);

    if (bind(server_socket, (struct sockaddr *)&server_address,
             sizeof(server_address)) == SOCKET_ERROR) {
        printf("Port binding failed. Port %d may already be in use.\n", port);
        closesocket(server_socket);
        database_close(g_db);
        return 1;
    }

    if (listen(server_socket, 64) == SOCKET_ERROR) {
        printf("Server listening failed.\n");
        closesocket(server_socket);
        database_close(g_db);
        return 1;
    }

    printf("Server started successfully on port %d.\n", port);
    printf("Open http://localhost:%d in your browser.\n", port);
    printf("Press Ctrl+C to stop the server.\n\n");

    while (1) {
        SOCKET client = accept(server_socket, NULL, NULL);

        if (client == INVALID_SOCKET)
            continue;

        start_client_thread(client);
    }

    return 0;
}
