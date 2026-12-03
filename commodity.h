
#ifndef COMMODITY_H
#define COMMODITY_H

#include <winsock2.h>
#include <mysql.h>

void api_commodities(SOCKET client, MYSQL *db);

void api_trains(SOCKET client, MYSQL *db);

void api_availability(SOCKET client, MYSQL *db,
                      const char *query);

#endif
