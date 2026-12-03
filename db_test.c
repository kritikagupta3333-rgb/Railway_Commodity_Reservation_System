
#include <stdio.h>
#include "database.h"

int main(void)
{
    MYSQL *db = database_connect();

    if (db == NULL)
    {
        fprintf(stderr, "Database connection failed.\n");
        return 1;
    }

    printf("Database connected successfully!\n");
    printf("MySQL Server Version: %s\n", mysql_get_server_info(db));

    database_close(db);

    return 0;
}
