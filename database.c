#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <mysql.h>

#include "database.h"

#define DATABASE_NAME "railway_commodity_db"
#define SCHEMA_FILE   "database/db.sql"

typedef struct {
    char host[256];
    char user[128];
    char password[256];
    unsigned int port;
} db_config;

static const char *env_or_null(const char *name)
{
    const char *value = getenv(name);
    return (value != NULL && value[0] != '\0') ? value : NULL;
}

static void copy_text(char *dest, size_t size, const char *src)
{
    snprintf(dest, size, "%s", src ? src : "");
}

/* Decode %XX sequences in a URL part. */
static void url_decode(char *text)
{
    char *read = text;
    char *write = text;

    while (*read) {
        if (read[0] == '%' && isxdigit((unsigned char)read[1]) &&
            isxdigit((unsigned char)read[2])) {
            char hex[3] = {read[1], read[2], '\0'};
            *write++ = (char)strtol(hex, NULL, 16);
            read += 3;
        } else {
            *write++ = *read++;
        }
    }

    *write = '\0';
}

/* Parse mysql://user:password@host:port/anything */
static int parse_mysql_url(const char *url, db_config *config)
{
    const char *prefix = "mysql://";

    if (strncmp(url, prefix, strlen(prefix)) != 0)
        return 0;

    char buffer[1024];
    copy_text(buffer, sizeof(buffer), url + strlen(prefix));

    char *at = strrchr(buffer, '@');
    if (!at)
        return 0;

    *at = '\0';
    char *credentials = buffer;
    char *location = at + 1;

    char *colon = strchr(credentials, ':');
    if (colon) {
        *colon = '\0';
        copy_text(config->password, sizeof(config->password), colon + 1);
        url_decode(config->password);
    }
    copy_text(config->user, sizeof(config->user), credentials);
    url_decode(config->user);

    char *slash = strchr(location, '/');
    if (slash)
        *slash = '\0';

    char *port = strrchr(location, ':');
    if (port) {
        *port = '\0';
        config->port = (unsigned int)atoi(port + 1);
    }
    copy_text(config->host, sizeof(config->host), location);

    return 1;
}

/*
 * Connection settings, first match wins:
 *   1. RAILWAY_DB_HOST / _PORT / _USER / _PASSWORD  (project's own names)
 *   2. MYSQL_URL                                    (Railway.app MySQL)
 *   3. MYSQLHOST / MYSQLPORT / MYSQLUSER / MYSQLPASSWORD
 *   4. 127.0.0.1:3306 as root with an empty password
 */
static void load_config(db_config *config)
{
    copy_text(config->host, sizeof(config->host), "127.0.0.1");
    copy_text(config->user, sizeof(config->user), "root");
    copy_text(config->password, sizeof(config->password), "");
    config->port = 3306;

    const char *url = env_or_null("MYSQL_URL");

    if (!env_or_null("RAILWAY_DB_HOST") && url) {
        parse_mysql_url(url, config);
        return;
    }

    const char *host = env_or_null("RAILWAY_DB_HOST");
    const char *port = env_or_null("RAILWAY_DB_PORT");
    const char *user = env_or_null("RAILWAY_DB_USER");
    const char *password = getenv("RAILWAY_DB_PASSWORD");

    if (!host) host = env_or_null("MYSQLHOST");
    if (!port) port = env_or_null("MYSQLPORT");
    if (!user) user = env_or_null("MYSQLUSER");
    if (!password) password = getenv("MYSQLPASSWORD");

    if (host) copy_text(config->host, sizeof(config->host), host);
    if (user) copy_text(config->user, sizeof(config->user), user);
    if (password)
        copy_text(config->password, sizeof(config->password), password);
    if (port && atoi(port) > 0)
        config->port = (unsigned int)atoi(port);
}

static MYSQL *open_connection(const char *database,
                              unsigned long flags)
{
    db_config config;
    load_config(&config);

    MYSQL *connection = mysql_init(NULL);

    if (connection == NULL) {
        fprintf(stderr, "MySQL initialization failed.\n");
        return NULL;
    }

    unsigned int timeout = 10;
    mysql_options(connection, MYSQL_SET_CHARSET_NAME, "utf8mb4");
    mysql_options(connection, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);

    const char *ssl = env_or_null("RAILWAY_DB_SSL");
    if (ssl && strcmp(ssl, "1") == 0) {
        char enforce = 1;
        mysql_options(connection, MYSQL_OPT_SSL_ENFORCE, &enforce);
    }

    if (mysql_real_connect(connection, config.host, config.user,
                           config.password, database, config.port,
                           NULL, flags) == NULL) {
        fprintf(stderr, "Database connection to %s:%u failed: %s\n",
                config.host, config.port, mysql_error(connection));
        mysql_close(connection);
        return NULL;
    }

    return connection;
}

MYSQL *database_connect(void)
{
    return open_connection(DATABASE_NAME, 0);
}

void database_close(MYSQL *connection)
{
    if (connection != NULL)
        mysql_close(connection);
}

int database_ensure(MYSQL **connection)
{
    if (*connection != NULL && mysql_ping(*connection) == 0)
        return 1;

    fprintf(stderr, "Database connection lost, reconnecting...\n");

    database_close(*connection);
    *connection = database_connect();

    return *connection != NULL;
}

int database_init_schema(void)
{
    FILE *file = fopen(SCHEMA_FILE, "rb");

    if (!file) {
        fprintf(stderr, "Schema file %s not found.\n", SCHEMA_FILE);
        return 0;
    }

    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    rewind(file);

    if (size <= 0) {
        fclose(file);
        return 0;
    }

    char *sql = (char *)malloc((size_t)size + 1);

    if (!sql) {
        fclose(file);
        return 0;
    }

    size_t length = fread(sql, 1, (size_t)size, file);
    sql[length] = '\0';
    fclose(file);

    MYSQL *connection = open_connection(NULL, CLIENT_MULTI_STATEMENTS);

    if (!connection) {
        free(sql);
        return 0;
    }

    int ok = mysql_real_query(connection, sql, (unsigned long)length) == 0;

    /* Drain every statement's result; stop on the first error. */
    while (ok) {
        MYSQL_RES *result = mysql_store_result(connection);
        if (result)
            mysql_free_result(result);

        int status = mysql_next_result(connection);
        if (status > 0)
            ok = 0;
        else if (status < 0)
            break;
    }

    if (!ok)
        fprintf(stderr, "Schema setup failed: %s\n",
                mysql_error(connection));

    mysql_close(connection);
    free(sql);

    return ok;
}
