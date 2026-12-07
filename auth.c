#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include "platform.h"
#ifdef _WIN32
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif
#include <mysql.h>

#include "auth.h"

#define HASH_ITERATIONS 100000
#define SALT_SIZE 16
#define HASH_SIZE 32
#define SESSION_HOURS 8

static void send_auth_response(SOCKET client, int status,
                               const char *body,
                               const char *extra_header)
{
    char header[2048];

    const char *status_text =
        status == 200 ? "OK" :
        status == 400 ? "Bad Request" :
        status == 401 ? "Unauthorized" :
        status == 409 ? "Conflict" :
        "Internal Server Error";

    snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "%s"
        "\r\n",
        status, status_text, strlen(body),
        extra_header ? extra_header : "");

    send(client, header, (int)strlen(header), 0);
    send(client, body, (int)strlen(body), 0);
}

static void json_message(SOCKET client, int status,
                         const char *message)
{
    char body[512];

    snprintf(body, sizeof(body),
        "{\"success\":%s,\"message\":\"%s\"}",
        status == 200 ? "true" : "false", message);

    send_auth_response(client, status, body, NULL);
}

static int hex_encode(const unsigned char *input, size_t length,
                      char *output, size_t output_size)
{
    static const char hex[] = "0123456789abcdef";

    if (output_size < length * 2 + 1)
        return 0;

    for (size_t i = 0; i < length; i++) {
        output[i * 2] = hex[input[i] >> 4];
        output[i * 2 + 1] = hex[input[i] & 0x0F];
    }

    output[length * 2] = '\0';
    return 1;
}

static int hex_decode(const char *input, unsigned char *output,
                      size_t output_length)
{
    for (size_t i = 0; i < output_length; i++) {
        unsigned int value;

        if (sscanf(input + i * 2, "%2x", &value) != 1)
            return 0;

        output[i] = (unsigned char)value;
    }

    return 1;
}

/* Fill a buffer with cryptographically secure random bytes. */
static int secure_random(unsigned char *buffer, size_t length)
{
#ifdef _WIN32
    return BCryptGenRandom(
        NULL, buffer, (ULONG)length,
        BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    return RAND_bytes(buffer, (int)length) == 1;
#endif
}

static int derive_password_hash(const char *password,
                                const unsigned char *salt,
                                int iterations,
                                unsigned char *output)
{
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm = NULL;

    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm,
        BCRYPT_SHA256_ALGORITHM,
        NULL,
        BCRYPT_ALG_HANDLE_HMAC_FLAG
    );

    if (status != 0)
        return 0;

    status = BCryptDeriveKeyPBKDF2(
        algorithm,
        (PUCHAR)password,
        (ULONG)strlen(password),
        (PUCHAR)salt,
        SALT_SIZE,
        (ULONGLONG)iterations,
        output,
        HASH_SIZE,
        0
    );

    BCryptCloseAlgorithmProvider(algorithm, 0);

    return status == 0;
#else
    return PKCS5_PBKDF2_HMAC(
        password, (int)strlen(password),
        salt, SALT_SIZE,
        iterations, EVP_sha256(),
        HASH_SIZE, output) == 1;
#endif
}

int hash_password(const char *password, char *output,
                  size_t output_size)
{
    unsigned char salt[SALT_SIZE];
    unsigned char hash[HASH_SIZE];

    if (!password || !output || output_size < 128)
        return 0;

    if (!secure_random(salt, SALT_SIZE))
        return 0;

    if (!derive_password_hash(
        password, salt, HASH_ITERATIONS, hash))
        return 0;

    char salt_hex[SALT_SIZE * 2 + 1];
    char hash_hex[HASH_SIZE * 2 + 1];

    if (!hex_encode(salt, SALT_SIZE, salt_hex, sizeof(salt_hex)) ||
        !hex_encode(hash, HASH_SIZE, hash_hex, sizeof(hash_hex)))
        return 0;

    snprintf(output, output_size,
        "pbkdf2_sha256$%d$%s$%s",
        HASH_ITERATIONS, salt_hex, hash_hex);

    return 1;
}

int verify_password(const char *password, const char *stored_hash)
{
    if (!password || !stored_hash)
        return 0;

    char algorithm[32];
    char salt_hex[33];
    char hash_hex[65];
    int iterations = 0;

    if (sscanf(stored_hash, "%31[^$]$%d$%32[^$]$%64s",
               algorithm, &iterations, salt_hex, hash_hex) != 4)
        return 0;

    if (strcmp(algorithm, "pbkdf2_sha256") != 0 ||
        iterations < 1 || iterations > 1000000 ||
        strlen(salt_hex) != 32 ||
        strlen(hash_hex) != 64)
        return 0;

    unsigned char salt[SALT_SIZE];
    unsigned char expected[HASH_SIZE];
    unsigned char actual[HASH_SIZE];

    if (!hex_decode(salt_hex, salt, SALT_SIZE) ||
        !hex_decode(hash_hex, expected, HASH_SIZE))
        return 0;

    if (!derive_password_hash(password, salt, iterations, actual))
        return 0;

    unsigned char difference = 0;

    for (int i = 0; i < HASH_SIZE; i++)
        difference |= actual[i] ^ expected[i];

    return difference == 0;
}

static int form_value(const char *body, const char *key,
                      char *output, size_t output_size)
{
    if (!body || !key || !output || output_size == 0)
        return 0;

    output[0] = '\0';

    size_t key_length = strlen(key);
    const char *position = body;

    while (*position) {
        const char *end = strchr(position, '&');

        size_t part_length = end ?
            (size_t)(end - position) : strlen(position);

        const char *equals = memchr(position, '=', part_length);

        if (equals) {
            size_t name_length = (size_t)(equals - position);

            if (name_length == key_length &&
                strncmp(position, key, key_length) == 0) {

                const char *value = equals + 1;
                size_t value_length =
                    part_length - name_length - 1;

                size_t out = 0;

                for (size_t i = 0;
                     i < value_length && out + 1 < output_size;
                     i++) {

                    if (value[i] == '+') {
                        output[out++] = ' ';
                    }
                    else if (value[i] == '%' &&
                             i + 2 < value_length) {

                        unsigned int decoded;

                        if (sscanf(value + i + 1, "%2x",
                                   &decoded) == 1) {
                            output[out++] = (char)decoded;
                            i += 2;
                        }
                        else {
                            output[out++] = value[i];
                        }
                    }
                    else {
                        output[out++] = value[i];
                    }
                }

                output[out] = '\0';
                return 1;
            }
        }

        if (!end)
            break;

        position = end + 1;
    }

    return 0;
}

static int get_session_token(const char *headers,
                             char *token, size_t token_size)
{
    if (!headers || !token || token_size == 0)
        return 0;

    const char *cookie = strstr(headers, "Cookie:");

    if (!cookie)
        return 0;

    cookie += 7;

    while (*cookie == ' ')
        cookie++;

    const char *session = strstr(cookie, "railway_session=");

    if (!session)
        return 0;

    session += strlen("railway_session=");

    size_t length = 0;

    while (session[length] &&
           session[length] != ';' &&
           session[length] != '\r' &&
           session[length] != '\n' &&
           length + 1 < token_size) {

        token[length] = session[length];
        length++;
    }

    token[length] = '\0';

    return length > 0;
}

/* ---------------- helpers used by the new features ---------------- */

static void json_escape(const char *in, char *out, size_t size)
{
    size_t o = 0;

    for (; in && *in && o + 3 < size; in++) {
        unsigned char c = (unsigned char)*in;

        if (c == '"' || c == '\\') {
            out[o++] = '\\';
            out[o++] = (char)c;
        }
        else if (c < 32) {
            out[o++] = ' ';
        }
        else {
            out[o++] = (char)c;
        }
    }

    out[o] = '\0';
}

static int exec_fmt(MYSQL *db, const char *format, ...)
{
    char query[1024];
    va_list args;

    va_start(args, format);
    vsnprintf(query, sizeof(query), format, args);
    va_end(args);

    return mysql_query(db, query) == 0;
}

static int current_user(MYSQL *db, const char *headers,
                        int *user_id, char *token, size_t token_size)
{
    char escaped[256];
    char query[512];

    if (!get_session_token(headers, token, token_size))
        return 0;

    mysql_real_escape_string(db, escaped, token,
                             (unsigned long)strlen(token));

    snprintf(query, sizeof(query),
        "SELECT user_id FROM user_sessions "
        "WHERE session_token='%s' AND expires_at > NOW() LIMIT 1",
        escaped);

    if (mysql_query(db, query) != 0)
        return 0;

    MYSQL_RES *result = mysql_store_result(db);

    if (!result)
        return 0;

    MYSQL_ROW row = mysql_fetch_row(result);
    int ok = 0;

    if (row && row[0]) {
        *user_id = atoi(row[0]);
        ok = 1;
    }

    mysql_free_result(result);
    return ok;
}

static int check_user_password(MYSQL *db, int user_id,
                               const char *password)
{
    char query[128];

    snprintf(query, sizeof(query),
        "SELECT password_hash FROM users WHERE user_id=%d", user_id);

    if (mysql_query(db, query) != 0)
        return 0;

    MYSQL_RES *result = mysql_store_result(db);

    if (!result)
        return 0;

    MYSQL_ROW row = mysql_fetch_row(result);
    int ok = row && row[0] && verify_password(password, row[0]);

    mysql_free_result(result);
    return ok;
}

static int set_user_password(MYSQL *db, int user_id,
                             const char *password)
{
    char hash[160];
    char escaped[320];
    char query[512];

    if (!hash_password(password, hash, sizeof(hash)))
        return 0;

    mysql_real_escape_string(db, escaped, hash,
                             (unsigned long)strlen(hash));

    snprintf(query, sizeof(query),
        "UPDATE users SET password_hash='%s' WHERE user_id=%d",
        escaped, user_id);

    return mysql_query(db, query) == 0;
}

/* ---------------- sessions ---------------- */

static int create_session(MYSQL *db, int user_id,
                          char *token, size_t token_size)
{
    unsigned char random_bytes[32];
    char token_hex[65];

    if (!secure_random(random_bytes, sizeof(random_bytes)))
        return 0;

    if (!hex_encode(random_bytes, sizeof(random_bytes),
                    token_hex, sizeof(token_hex)))
        return 0;

    snprintf(token, token_size, "%s", token_hex);

    char escaped_token[256];

    mysql_real_escape_string(
        db, escaped_token, token,
        (unsigned long)strlen(token));

    char query[1024];

    snprintf(query, sizeof(query),
        "INSERT INTO user_sessions "
        "(user_id, session_token, expires_at) "
        "VALUES (%d, '%s', DATE_ADD(NOW(), INTERVAL %d HOUR))",
        user_id, escaped_token, SESSION_HOURS);

    return mysql_query(db, query) == 0;
}

/* ---------------- register / login / logout / me ---------------- */

void api_register(SOCKET client, MYSQL *db, const char *body)
{
    char name[128] = "";
    char email[160] = "";
    char phone[32] = "";
    char password[128] = "";
    char password_hash[160];

    if (!form_value(body, "name", name, sizeof(name)) ||
        !form_value(body, "email", email, sizeof(email)) ||
        !form_value(body, "password", password, sizeof(password))) {

        json_message(client, 400,
                     "Please complete all required fields.");
        return;
    }

    form_value(body, "phone", phone, sizeof(phone));

    if (strlen(name) < 2 ||
        strlen(email) < 5 ||
        !strchr(email, '@') ||
        strlen(password) < 6) {

        json_message(client, 400,
            "Enter valid details. Password must contain at least 6 characters.");
        return;
    }

    if (strlen(phone) < 7) {
        json_message(client, 400,
            "A valid phone number is required (it is used for password recovery).");
        return;
    }

    if (!hash_password(password, password_hash,
                       sizeof(password_hash))) {

        json_message(client, 500, "Password processing failed.");
        return;
    }

    char escaped_name[256];
    char escaped_email[320];
    char escaped_phone[80];
    char escaped_hash[320];

    mysql_real_escape_string(db, escaped_name, name,
                             (unsigned long)strlen(name));

    mysql_real_escape_string(db, escaped_email, email,
                             (unsigned long)strlen(email));

    mysql_real_escape_string(db, escaped_phone, phone,
                             (unsigned long)strlen(phone));

    mysql_real_escape_string(db, escaped_hash, password_hash,
                             (unsigned long)strlen(password_hash));

    char query[1400];

    snprintf(query, sizeof(query),
        "INSERT INTO users "
        "(full_name, email, phone, password_hash) "
        "VALUES ('%s', '%s', '%s', '%s')",
        escaped_name, escaped_email,
        escaped_phone, escaped_hash);

    if (mysql_query(db, query) != 0) {
        if (mysql_errno(db) == 1062) {
            json_message(client, 409,
                "An account with this email already exists.");
        }
        else {
            json_message(client, 500, "Registration failed.");
        }
        return;
    }

    json_message(client, 200,
                 "Registration successful. Please log in.");
}

void api_login(SOCKET client, MYSQL *db, const char *body)
{
    char email[160] = "";
    char password[128] = "";

    if (!form_value(body, "email", email, sizeof(email)) ||
        !form_value(body, "password", password, sizeof(password))) {

        json_message(client, 400,
                     "Email and password are required.");
        return;
    }

    char escaped_email[320];

    mysql_real_escape_string(db, escaped_email, email,
                             (unsigned long)strlen(email));

    char query[600];

    snprintf(query, sizeof(query),
        "SELECT user_id, password_hash "
        "FROM users WHERE email='%s' LIMIT 1",
        escaped_email);

    if (mysql_query(db, query) != 0) {
        json_message(client, 500,
                     "Login could not be completed.");
        return;
    }

    MYSQL_RES *result = mysql_store_result(db);

    if (!result) {
        json_message(client, 500,
                     "Login could not be completed.");
        return;
    }

    MYSQL_ROW row = mysql_fetch_row(result);

    if (!row || !row[0] || !row[1] ||
        !verify_password(password, row[1])) {

        mysql_free_result(result);
        json_message(client, 401, "Invalid email or password.");
        return;
    }

    int user_id = atoi(row[0]);

    mysql_free_result(result);

    char token[128];

    if (!create_session(db, user_id, token, sizeof(token))) {
        json_message(client, 500,
                     "Unable to create login session.");
        return;
    }

    char response[512];
    char extra_header[512];

    snprintf(response, sizeof(response),
        "{\"success\":true,\"message\":\"Login successful.\",\"user_id\":%d}",
        user_id);

    snprintf(extra_header, sizeof(extra_header),
        "Set-Cookie: railway_session=%s; HttpOnly; SameSite=Lax; Path=/; Max-Age=28800\r\n",
        token);

    send_auth_response(client, 200, response, extra_header);
}

void api_logout(SOCKET client, MYSQL *db, const char *headers)
{
    char token[128];

    if (get_session_token(headers, token, sizeof(token))) {
        char escaped_token[256];

        mysql_real_escape_string(db, escaped_token, token,
                                 (unsigned long)strlen(token));

        char query[512];

        snprintf(query, sizeof(query),
            "DELETE FROM user_sessions WHERE session_token='%s'",
            escaped_token);

        mysql_query(db, query);
    }

    send_auth_response(client, 200,
        "{\"success\":true,\"message\":\"Logged out successfully.\"}",
        "Set-Cookie: railway_session=; HttpOnly; SameSite=Lax; Path=/; Max-Age=0\r\n");
}

void api_me(SOCKET client, MYSQL *db, const char *headers)
{
    char token[128];

    if (!get_session_token(headers, token, sizeof(token))) {
        json_message(client, 401, "You are not logged in.");
        return;
    }

    char escaped_token[256];

    mysql_real_escape_string(db, escaped_token, token,
                             (unsigned long)strlen(token));

    char query[700];

    snprintf(query, sizeof(query),
        "SELECT u.user_id, u.full_name, u.email "
        "FROM users u "
        "JOIN user_sessions s ON u.user_id=s.user_id "
        "WHERE s.session_token='%s' "
        "AND s.expires_at > NOW() LIMIT 1",
        escaped_token);

    if (mysql_query(db, query) != 0) {
        json_message(client, 500,
                     "Unable to check login session.");
        return;
    }

    MYSQL_RES *result = mysql_store_result(db);
    MYSQL_ROW row = result ? mysql_fetch_row(result) : NULL;

    if (!row) {
        if (result)
            mysql_free_result(result);

        json_message(client, 401,
            "Your session has expired. Please log in again.");
        return;
    }

    char name_json[300];
    char email_json[360];
    char response[1024];

    json_escape(row[1], name_json, sizeof(name_json));
    json_escape(row[2], email_json, sizeof(email_json));

    snprintf(response, sizeof(response),
        "{\"success\":true,\"user\":{\"id\":%s,\"name\":\"%s\",\"email\":\"%s\"}}",
        row[0], name_json, email_json);

    mysql_free_result(result);

    send_auth_response(client, 200, response, NULL);
}

/* ---------------- change password (logged in) ---------------- */

void api_change_password(SOCKET client, MYSQL *db,
                         const char *body, const char *headers)
{
    char token[128];
    char current[128] = "";
    char fresh[128] = "";
    int user_id = 0;

    if (!current_user(db, headers, &user_id, token, sizeof(token))) {
        json_message(client, 401, "Please log in first.");
        return;
    }

    if (!form_value(body, "current_password", current, sizeof(current)) ||
        !form_value(body, "new_password", fresh, sizeof(fresh))) {
        json_message(client, 400, "Please fill in all fields.");
        return;
    }

    if (strlen(fresh) < 6) {
        json_message(client, 400,
            "New password must contain at least 6 characters.");
        return;
    }

    if (!check_user_password(db, user_id, current)) {
        json_message(client, 401, "Current password is incorrect.");
        return;
    }

    if (strcmp(current, fresh) == 0) {
        json_message(client, 400,
            "New password must be different from the current one.");
        return;
    }

    if (!set_user_password(db, user_id, fresh)) {
        json_message(client, 500, "Could not update the password.");
        return;
    }

    /* Log out every other device, keep this session. */
    char escaped[256];

    mysql_real_escape_string(db, escaped, token,
                             (unsigned long)strlen(token));

    exec_fmt(db,
        "DELETE FROM user_sessions "
        "WHERE user_id=%d AND session_token<>'%s'",
        user_id, escaped);

    json_message(client, 200, "Password changed successfully.");
}

/* ---------------- forgot password (email + registered phone) ---------------- */

void api_forgot_password(SOCKET client, MYSQL *db, const char *body)
{
    char email[160] = "";
    char phone[32] = "";
    char fresh[128] = "";

    if (!form_value(body, "email", email, sizeof(email)) ||
        !form_value(body, "phone", phone, sizeof(phone)) ||
        !form_value(body, "new_password", fresh, sizeof(fresh))) {
        json_message(client, 400, "Please fill in all fields.");
        return;
    }

    if (strlen(phone) < 7 || strlen(fresh) < 6) {
        json_message(client, 400,
            "Enter your registered phone and a password of at least 6 characters.");
        return;
    }

    char escaped_email[320];
    char escaped_phone[80];
    char query[700];

    mysql_real_escape_string(db, escaped_email, email,
                             (unsigned long)strlen(email));
    mysql_real_escape_string(db, escaped_phone, phone,
                             (unsigned long)strlen(phone));

    snprintf(query, sizeof(query),
        "SELECT user_id FROM users "
        "WHERE email='%s' AND phone='%s' AND phone<>'' LIMIT 1",
        escaped_email, escaped_phone);

    if (mysql_query(db, query) != 0) {
        json_message(client, 500, "Password reset failed.");
        return;
    }

    MYSQL_RES *result = mysql_store_result(db);
    MYSQL_ROW row = result ? mysql_fetch_row(result) : NULL;

    if (!row || !row[0]) {
        if (result)
            mysql_free_result(result);

        json_message(client, 400,
            "The email and phone number do not match any account.");
        return;
    }

    int user_id = atoi(row[0]);
    mysql_free_result(result);

    if (!set_user_password(db, user_id, fresh)) {
        json_message(client, 500, "Password reset failed.");
        return;
    }

    exec_fmt(db, "DELETE FROM user_sessions WHERE user_id=%d", user_id);

    json_message(client, 200,
        "Password reset successfully. Please log in.");
}

/* ---------------- delete account ---------------- */

void api_delete_account(SOCKET client, MYSQL *db,
                        const char *body, const char *headers)
{
    char token[128];
    char password[128] = "";
    int user_id = 0;

    if (!current_user(db, headers, &user_id, token, sizeof(token))) {
        json_message(client, 401, "Please log in first.");
        return;
    }

    if (!form_value(body, "password", password, sizeof(password)) ||
        !check_user_password(db, user_id, password)) {
        json_message(client, 401, "Password is incorrect.");
        return;
    }

    if (mysql_autocommit(db, 0) != 0) {
        json_message(client, 500, "Could not start account deletion.");
        return;
    }

    int ok =
        /* give booked capacity back for upcoming trips */
        exec_fmt(db,
            "UPDATE capacity c JOIN ("
            "SELECT train_id, travel_date, SUM(quantity_kg) AS q "
            "FROM reservations "
            "WHERE user_id=%d AND booking_status='Confirmed' "
            "AND travel_date >= CURDATE() "
            "GROUP BY train_id, travel_date) r "
            "ON r.train_id=c.train_id AND r.travel_date=c.travel_date "
            "SET c.available_capacity_kg = "
            "LEAST(c.total_capacity_kg, c.available_capacity_kg + r.q)",
            user_id) &&
        exec_fmt(db,
            "DELETE p FROM payments p "
            "JOIN reservations r ON r.booking_id=p.booking_id "
            "WHERE r.user_id=%d", user_id) &&
        exec_fmt(db, "DELETE FROM reservations WHERE user_id=%d", user_id) &&
        exec_fmt(db, "DELETE FROM user_sessions WHERE user_id=%d", user_id) &&
        exec_fmt(db, "DELETE FROM users WHERE user_id=%d", user_id);

    if (ok)
        ok = (mysql_commit(db) == 0);

    if (!ok) {
        mysql_rollback(db);
        mysql_autocommit(db, 1);
        json_message(client, 500, "Could not delete the account.");
        return;
    }

    mysql_autocommit(db, 1);

    send_auth_response(client, 200,
        "{\"success\":true,\"message\":\"Your account has been deleted.\"}",
        "Set-Cookie: railway_session=; HttpOnly; SameSite=Lax; Path=/; Max-Age=0\r\n");
}