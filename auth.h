#ifndef AUTH_H
#define AUTH_H

#include "platform.h"
#include <stddef.h>
#include <mysql.h>

int hash_password(const char *password, char *output, size_t output_size);
int verify_password(const char *password, const char *stored_hash);

void api_register(SOCKET client, MYSQL *db, const char *body);
void api_login(SOCKET client, MYSQL *db, const char *body);
void api_logout(SOCKET client, MYSQL *db, const char *headers);
void api_me(SOCKET client, MYSQL *db, const char *headers);

void api_change_password(SOCKET client, MYSQL *db,
                         const char *body, const char *headers);
void api_forgot_password(SOCKET client, MYSQL *db, const char *body);
void api_delete_account(SOCKET client, MYSQL *db,
                        const char *body, const char *headers);

#endif