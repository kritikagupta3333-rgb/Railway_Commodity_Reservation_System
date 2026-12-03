
#ifndef DATABASE_H
#define DATABASE_H

#include <mysql.h>

MYSQL *database_connect(void);

void database_close(MYSQL *connection);

#endif
