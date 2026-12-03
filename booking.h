#ifndef BOOKING_H
#define BOOKING_H

#include <winsock2.h>
#include <mysql.h>

void api_book(SOCKET client, MYSQL *db,
              const char *body, const char *headers);

void api_booking_status(SOCKET client, MYSQL *db,
                        const char *query, const char *headers);

void api_cancel(SOCKET client, MYSQL *db,
                const char *body, const char *headers);

void api_pay(SOCKET client, MYSQL *db,
             const char *body, const char *headers);

void api_my_bookings(SOCKET client, MYSQL *db, const char *headers);

#endif