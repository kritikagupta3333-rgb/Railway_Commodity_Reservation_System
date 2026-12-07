#ifndef DATABASE_H
#define DATABASE_H

#include <mysql.h>

MYSQL *database_connect(void);

void database_close(MYSQL *connection);

/* Ping the connection and reconnect if it was dropped. */
int database_ensure(MYSQL **connection);

/* Run database/db.sql (idempotent) to create tables and sample data. */
int database_init_schema(void);

#endif
