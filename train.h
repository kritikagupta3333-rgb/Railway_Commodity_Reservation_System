
#ifndef TRAIN_H
#define TRAIN_H

#include <winsock2.h>
#include <mysql.h>

void api_availability(SOCKET client, MYSQL *db,
                      const char *query);

#endif
