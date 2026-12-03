
#include <stdio.h>
#include <stdlib.h>
#include <mysql.h>

#include "database.h"

MYSQL *database_connect(void)
{
    const char *host = getenv("RAILWAY_DB_HOST");
    const char *user = getenv("RAILWAY_DB_USER");
    const char *password = getenv("RAILWAY_DB_PASSWORD");

    MYSQL *connection;

    if (host == NULL || host[0] == '\0')
        host = "127.0.0.1";

    if (user == NULL || user[0] == '\0')
        user = "root";

    if (password == NULL)
        password = "";

    connection = mysql_init(NULL);

    if (connection == NULL)
    {
        fprintf(stderr, "MySQL initialization failed.\n");
        return NULL;
    }

    mysql_options(connection, MYSQL_SET_CHARSET_NAME, "utf8mb4");

    if (mysql_real_connect(
            connection,
            host,
            user,
            password,
            "railway_commodity_db",
            3306,
            NULL,
            0) == NULL)
    {
        fprintf(stderr, "Database connection failed: %s\n",
                mysql_error(connection));

        mysql_close(connection);
        return NULL;
    }

    return connection;
}

void database_close(MYSQL *connection)
{
    if (connection != NULL)
        mysql_close(connection);
}
