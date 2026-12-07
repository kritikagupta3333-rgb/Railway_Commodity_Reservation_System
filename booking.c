#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include "platform.h"
#include <mysql.h>

#include "booking.h"
#include "auth.h"

#define BUFFER_SIZE 32768

static void send_booking_json(SOCKET client, int status,
                              const char *json)
{
    char response[BUFFER_SIZE];

    const char *status_text =
        status == 200 ? "OK" :
        status == 400 ? "Bad Request" :
        status == 401 ? "Unauthorized" :
        status == 409 ? "Conflict" : "Internal Server Error";

    snprintf(response, sizeof(response),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n%s",
        status, status_text, strlen(json), json);

    send(client, response, (int)strlen(response), 0);
}

static int get_form_value(const char *body, const char *key,
                          char *output, size_t output_size)
{
    char search[100];
    const char *start;
    size_t i = 0;

    if (!body || !key || !output || output_size == 0)
        return 0;

    output[0] = '\0';

    snprintf(search, sizeof(search), "%s=", key);
    start = strstr(body, search);

    if (!start)
        return 0;

    if (start != body && *(start - 1) != '&')
        return 0;

    start += strlen(search);

    while (*start && *start != '&' && i + 1 < output_size) {
        if (*start == '+') {
            output[i++] = ' ';
        } else if (*start == '%' &&
                   isxdigit((unsigned char)start[1]) &&
                   isxdigit((unsigned char)start[2])) {
            char hex[3] = { start[1], start[2], '\0' };
            output[i++] = (char)strtol(hex, NULL, 16);
            start += 2;
        } else {
            output[i++] = *start;
        }

        start++;
    }

    output[i] = '\0';
    return 1;
}

static int get_cookie_value(const char *headers,
                            const char *cookie_name,
                            char *output, size_t output_size)
{
    char search[100];
    const char *start;
    size_t i = 0;

    if (!headers || !cookie_name || !output || output_size == 0)
        return 0;

    snprintf(search, sizeof(search), "%s=", cookie_name);
    start = strstr(headers, search);

    if (!start)
        return 0;

    if (start != headers && *(start - 1) != ' ' &&
        *(start - 1) != ';' && *(start - 1) != '\n')
        return 0;

    start += strlen(search);

    while (*start && *start != ';' &&
           *start != '\r' && *start != '\n' &&
           i + 1 < output_size) {
        output[i++] = *start++;
    }

    output[i] = '\0';
    return i > 0;
}

static int get_logged_in_user(MYSQL *db, const char *headers,
                              int *user_id)
{
    char token[256];
    int found_id = 0;
    my_bool is_null = 0;

    MYSQL_STMT *stmt;
    MYSQL_BIND params[1], results[1];

    if (!get_cookie_value(headers, "railway_session",
                          token, sizeof(token)))
        return 0;

    stmt = mysql_stmt_init(db);

    if (!stmt)
        return 0;

    const char *sql =
        "SELECT user_id FROM user_sessions "
        "WHERE session_token = ? AND expires_at > NOW() LIMIT 1";

    if (mysql_stmt_prepare(stmt, sql,
            (unsigned long)strlen(sql)) != 0) {
        mysql_stmt_close(stmt);
        return 0;
    }

    memset(params, 0, sizeof(params));

    params[0].buffer_type = MYSQL_TYPE_STRING;
    params[0].buffer = token;
    params[0].buffer_length = (unsigned long)strlen(token);

    if (mysql_stmt_bind_param(stmt, params) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        mysql_stmt_close(stmt);
        return 0;
    }

    memset(results, 0, sizeof(results));

    results[0].buffer_type = MYSQL_TYPE_LONG;
    results[0].buffer = &found_id;
    results[0].is_null = &is_null;

    if (mysql_stmt_bind_result(stmt, results) != 0 ||
        mysql_stmt_fetch(stmt) != 0 || is_null) {
        mysql_stmt_close(stmt);
        return 0;
    }

    *user_id = found_id;

    mysql_stmt_close(stmt);
    return 1;
}

static void rollback_booking(MYSQL *db)
{
    mysql_rollback(db);
    mysql_autocommit(db, 1);
}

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

static void booking_error(SOCKET client, int status, const char *message)
{
    char json[512];

    snprintf(json, sizeof(json),
        "{\"success\":false,\"message\":\"%s\"}", message);

    send_booking_json(client, status, json);
}

/* ======================= BOOK ======================= */

void api_book(SOCKET client, MYSQL *db,
              const char *body, const char *headers)
{
    char commodity_text[32], train_text[32];
    char quantity_text[32], date_text[32];
    char source[100], destination[100];

    int user_id, commodity_id, train_id;

    double quantity;
    double available_capacity = 0.0;
    double distance = 0.0;
    double fare = 0.0;

    unsigned long long booking_id = 0;

    MYSQL_STMT *stmt = NULL;
    MYSQL_BIND params[8], results[1];

    if (!get_logged_in_user(db, headers, &user_id)) {
        send_booking_json(client, 401,
            "{\"success\":false,\"message\":\"Please log in first.\"}");
        return;
    }

    if (!get_form_value(body, "commodity_id",
                        commodity_text, sizeof(commodity_text)) ||
        !get_form_value(body, "train_id",
                        train_text, sizeof(train_text)) ||
        !get_form_value(body, "quantity_kg",
                        quantity_text, sizeof(quantity_text)) ||
        !get_form_value(body, "travel_date",
                        date_text, sizeof(date_text)) ||
        !get_form_value(body, "source_station",
                        source, sizeof(source)) ||
        !get_form_value(body, "destination_station",
                        destination, sizeof(destination))) {
        send_booking_json(client, 400,
            "{\"success\":false,\"message\":\"Missing booking details.\"}");
        return;
    }

    commodity_id = atoi(commodity_text);
    train_id = atoi(train_text);
    quantity = atof(quantity_text);

    if (commodity_id <= 0 || train_id <= 0 ||
        quantity <= 0 || quantity > 100000 ||
        strlen(date_text) != 10 ||
        date_text[4] != '-' || date_text[7] != '-' ||
        source[0] == '\0' || destination[0] == '\0' ||
        strcmp(source, destination) == 0) {
        send_booking_json(client, 400,
            "{\"success\":false,\"message\":\"Invalid booking details.\"}");
        return;
    }

    if (mysql_autocommit(db, 0) != 0) {
        send_booking_json(client, 500,
            "{\"success\":false,\"message\":\"Could not start booking transaction.\"}");
        return;
    }

    /* 1. Validate the route and calculate its distance. */
    {
        const char *sql =
            "SELECT dest.distance_from_source_km - src.distance_from_source_km "
            "FROM route_stations src "
            "JOIN route_stations dest ON dest.train_id = src.train_id "
            "WHERE src.train_id = ? "
            "AND LOWER(src.station_name) = LOWER(?) "
            "AND LOWER(dest.station_name) = LOWER(?) "
            "AND src.stop_order < dest.stop_order "
            "LIMIT 1";

        stmt = mysql_stmt_init(db);

        if (!stmt || mysql_stmt_prepare(stmt, sql,
                (unsigned long)strlen(sql)) != 0) {
            if (stmt) mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 500,
                "{\"success\":false,\"message\":\"Could not prepare route query.\"}");
            return;
        }

        memset(params, 0, sizeof(params));

        params[0].buffer_type = MYSQL_TYPE_LONG;
        params[0].buffer = &train_id;

        params[1].buffer_type = MYSQL_TYPE_STRING;
        params[1].buffer = source;
        params[1].buffer_length = (unsigned long)strlen(source);

        params[2].buffer_type = MYSQL_TYPE_STRING;
        params[2].buffer = destination;
        params[2].buffer_length = (unsigned long)strlen(destination);

        if (mysql_stmt_bind_param(stmt, params) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 500,
                "{\"success\":false,\"message\":\"Could not check route.\"}");
            return;
        }

        memset(results, 0, sizeof(results));

        results[0].buffer_type = MYSQL_TYPE_DOUBLE;
        results[0].buffer = &distance;

        if (mysql_stmt_bind_result(stmt, results) != 0 ||
            mysql_stmt_fetch(stmt) != 0 || distance <= 0) {
            mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 400,
                "{\"success\":false,\"message\":\"Invalid route or direction. Check the selected stations.\"}");
            return;
        }

        mysql_stmt_close(stmt);
        stmt = NULL;
    }

    /* 2. Lock the capacity record (future dates only). */
    {
        const char *sql =
            "SELECT available_capacity_kg FROM capacity "
            "WHERE train_id = ? AND travel_date = ? "
            "AND travel_date > CURDATE() FOR UPDATE";

        stmt = mysql_stmt_init(db);

        if (!stmt || mysql_stmt_prepare(stmt, sql,
                (unsigned long)strlen(sql)) != 0) {
            if (stmt) mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 500,
                "{\"success\":false,\"message\":\"Could not prepare capacity query.\"}");
            return;
        }

        memset(params, 0, sizeof(params));

        params[0].buffer_type = MYSQL_TYPE_LONG;
        params[0].buffer = &train_id;

        params[1].buffer_type = MYSQL_TYPE_STRING;
        params[1].buffer = date_text;
        params[1].buffer_length = (unsigned long)strlen(date_text);

        if (mysql_stmt_bind_param(stmt, params) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 500,
                "{\"success\":false,\"message\":\"Could not check capacity.\"}");
            return;
        }

        memset(results, 0, sizeof(results));

        results[0].buffer_type = MYSQL_TYPE_DOUBLE;
        results[0].buffer = &available_capacity;

        if (mysql_stmt_bind_result(stmt, results) != 0 ||
            mysql_stmt_fetch(stmt) != 0) {
            mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 400,
                "{\"success\":false,\"message\":\"No capacity record exists for this train and a future date. Check availability first.\"}");
            return;
        }

        mysql_stmt_close(stmt);
        stmt = NULL;
    }

    if (available_capacity < quantity) {
        rollback_booking(db);

        send_booking_json(client, 400,
            "{\"success\":false,\"message\":\"Insufficient available capacity.\"}");
        return;
    }

    /* 3. Calculate the fare (0.05 per kg per km). */
    fare = quantity * distance * 0.05;

    /* 4. Insert the reservation. */
    {
        const char *sql =
            "INSERT INTO reservations "
            "(user_id, commodity_id, train_id, quantity_kg, "
            "travel_date, source_station, destination_station, "
            "total_fare, booking_status) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?, 'Confirmed')";

        stmt = mysql_stmt_init(db);

        if (!stmt || mysql_stmt_prepare(stmt, sql,
                (unsigned long)strlen(sql)) != 0) {
            if (stmt) mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 500,
                "{\"success\":false,\"message\":\"Could not prepare booking.\"}");
            return;
        }

        memset(params, 0, sizeof(params));

        params[0].buffer_type = MYSQL_TYPE_LONG;
        params[0].buffer = &user_id;

        params[1].buffer_type = MYSQL_TYPE_LONG;
        params[1].buffer = &commodity_id;

        params[2].buffer_type = MYSQL_TYPE_LONG;
        params[2].buffer = &train_id;

        params[3].buffer_type = MYSQL_TYPE_DOUBLE;
        params[3].buffer = &quantity;

        params[4].buffer_type = MYSQL_TYPE_STRING;
        params[4].buffer = date_text;
        params[4].buffer_length = (unsigned long)strlen(date_text);

        params[5].buffer_type = MYSQL_TYPE_STRING;
        params[5].buffer = source;
        params[5].buffer_length = (unsigned long)strlen(source);

        params[6].buffer_type = MYSQL_TYPE_STRING;
        params[6].buffer = destination;
        params[6].buffer_length = (unsigned long)strlen(destination);

        params[7].buffer_type = MYSQL_TYPE_DOUBLE;
        params[7].buffer = &fare;

        if (mysql_stmt_bind_param(stmt, params) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 500,
                "{\"success\":false,\"message\":\"Booking could not be saved. Check the selected commodity and details.\"}");
            return;
        }

        booking_id = (unsigned long long)mysql_stmt_insert_id(stmt);

        mysql_stmt_close(stmt);
        stmt = NULL;

        if (booking_id == 0) {
            rollback_booking(db);

            send_booking_json(client, 500,
                "{\"success\":false,\"message\":\"The reservation was inserted but the database did not return a valid Booking ID.\"}");
            return;
        }
    }

    /* 5. Deduct the booked quantity from available capacity. */
    {
        const char *sql =
            "UPDATE capacity "
            "SET available_capacity_kg = available_capacity_kg - ? "
            "WHERE train_id = ? AND travel_date = ? "
            "AND available_capacity_kg >= ?";

        int update_result = 0;

        stmt = mysql_stmt_init(db);

        if (!stmt || mysql_stmt_prepare(stmt, sql,
                (unsigned long)strlen(sql)) != 0) {
            if (stmt) mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 500,
                "{\"success\":false,\"message\":\"Could not prepare capacity update.\"}");
            return;
        }

        memset(params, 0, sizeof(params));

        params[0].buffer_type = MYSQL_TYPE_DOUBLE;
        params[0].buffer = &quantity;

        params[1].buffer_type = MYSQL_TYPE_LONG;
        params[1].buffer = &train_id;

        params[2].buffer_type = MYSQL_TYPE_STRING;
        params[2].buffer = date_text;
        params[2].buffer_length = (unsigned long)strlen(date_text);

        params[3].buffer_type = MYSQL_TYPE_DOUBLE;
        params[3].buffer = &quantity;

        if (mysql_stmt_bind_param(stmt, params) != 0 ||
            mysql_stmt_execute(stmt) != 0) {
            mysql_stmt_close(stmt);
            rollback_booking(db);

            send_booking_json(client, 500,
                "{\"success\":false,\"message\":\"Could not update available capacity.\"}");
            return;
        }

        update_result = (int)mysql_stmt_affected_rows(stmt);

        mysql_stmt_close(stmt);
        stmt = NULL;

        if (update_result != 1) {
            rollback_booking(db);

            send_booking_json(client, 400,
                "{\"success\":false,\"message\":\"Capacity changed or is insufficient. Please check availability again.\"}");
            return;
        }
    }

    /* 6. Commit. */
    if (mysql_commit(db) != 0) {
        rollback_booking(db);

        send_booking_json(client, 500,
            "{\"success\":false,\"message\":\"Could not confirm booking.\"}");
        return;
    }

    mysql_autocommit(db, 1);

    {
        char response[256];

        snprintf(response, sizeof(response),
            "{\"success\":true,\"message\":\"Booking confirmed.\","
            "\"booking_id\":%llu,\"total_fare\":%.2f}",
            booking_id, fare);

        send_booking_json(client, 200, response);
    }
}

/* ======================= BOOKING LIST / STATUS ======================= */

#define BOOKING_SELECT \
    "SELECT r.booking_id, r.booking_status, " \
    "DATE_FORMAT(r.travel_date,'%%Y-%%m-%%d'), r.quantity_kg, " \
    "r.source_station, r.destination_station, r.total_fare, " \
    "IFNULL(p.payment_status,'Unpaid'), c.commodity_name, " \
    "CONCAT(t.train_number,' - ',t.train_name) " \
    "FROM reservations r " \
    "JOIN commodities c ON c.commodity_id=r.commodity_id " \
    "JOIN trains t ON t.train_id=r.train_id " \
    "LEFT JOIN payments p ON p.booking_id=r.booking_id "

static int booking_json(char *out, size_t size, MYSQL_ROW row)
{
    char status[64], src[256], dst[256], com[256], trn[256], pay[64];

    json_escape(row[1], status, sizeof(status));
    json_escape(row[4], src, sizeof(src));
    json_escape(row[5], dst, sizeof(dst));
    json_escape(row[7], pay, sizeof(pay));
    json_escape(row[8], com, sizeof(com));
    json_escape(row[9], trn, sizeof(trn));

    return snprintf(out, size,
        "{\"booking_id\":%s,\"booking_status\":\"%s\","
        "\"travel_date\":\"%s\",\"quantity_kg\":%s,"
        "\"source\":\"%s\",\"destination\":\"%s\","
        "\"total_fare\":%s,\"payment_status\":\"%s\","
        "\"commodity\":\"%s\",\"train\":\"%s\"}",
        row[0], status, row[2], row[3],
        src, dst, row[6], pay, com, trn);
}

void api_booking_status(SOCKET client, MYSQL *db,
                        const char *query, const char *headers)
{
    char id_text[32], sql[1400], item[1024], json[1300];
    int booking_id, user_id = 0;

    if (!get_logged_in_user(db, headers, &user_id)) {
        booking_error(client, 401, "Please log in first.");
        return;
    }

    if (!get_form_value(query, "id", id_text, sizeof(id_text)) ||
        (booking_id = atoi(id_text)) <= 0) {
        booking_error(client, 400, "A valid booking ID is required.");
        return;
    }

    snprintf(sql, sizeof(sql),
        BOOKING_SELECT "WHERE r.booking_id=%d AND r.user_id=%d",
        booking_id, user_id);

    if (mysql_query(db, sql) != 0) {
        booking_error(client, 500, "Database query failed.");
        return;
    }

    MYSQL_RES *result = mysql_store_result(db);
    MYSQL_ROW row = result ? mysql_fetch_row(result) : NULL;

    if (!row) {
        if (result)
            mysql_free_result(result);

        send_booking_json(client, 200,
            "{\"success\":true,\"found\":false,"
            "\"message\":\"Booking ID not found.\"}");
        return;
    }

    int n = booking_json(item, sizeof(item), row);
    mysql_free_result(result);

    if (n <= 0 || (size_t)n >= sizeof(item)) {
        booking_error(client, 500, "Could not read the booking.");
        return;
    }

    snprintf(json, sizeof(json),
        "{\"success\":true,\"found\":true,\"booking\":%s}", item);

    send_booking_json(client, 200, json);
}

void api_my_bookings(SOCKET client, MYSQL *db, const char *headers)
{
    char sql[1400];
    char json[BUFFER_SIZE - 512];
    char item[1024];
    int user_id = 0;
    size_t pos;
    int first = 1;

    if (!get_logged_in_user(db, headers, &user_id)) {
        booking_error(client, 401, "Please log in first.");
        return;
    }

    snprintf(sql, sizeof(sql),
        BOOKING_SELECT "WHERE r.user_id=%d "
        "ORDER BY r.booking_id DESC LIMIT 30", user_id);

    if (mysql_query(db, sql) != 0) {
        booking_error(client, 500, "Could not load reservations.");
        return;
    }

    MYSQL_RES *result = mysql_store_result(db);

    if (!result) {
        booking_error(client, 500, "Could not load reservations.");
        return;
    }

    pos = (size_t)snprintf(json, sizeof(json),
        "{\"success\":true,\"bookings\":[");

    MYSQL_ROW row;

    while ((row = mysql_fetch_row(result)) != NULL) {
        int n = booking_json(item, sizeof(item), row);

        if (n <= 0 || (size_t)n >= sizeof(item))
            continue;

        if (pos + (size_t)n + 4 >= sizeof(json))
            break;

        if (!first)
            json[pos++] = ',';

        memcpy(json + pos, item, (size_t)n);
        pos += (size_t)n;
        first = 0;
    }

    mysql_free_result(result);
    strcpy(json + pos, "]}");

    send_booking_json(client, 200, json);
}

/* ======================= CANCELLATION ======================= */

void api_cancel(SOCKET client, MYSQL *db,
                const char *body, const char *headers)
{
    char id_text[32], sql[1024];
    char train_id[16], travel_date[16], response[256];
    const char *error = "Cancellation failed.";
    int user_id = 0, booking_id = 0, status_code = 500;
    double quantity = 0.0, refund = 0.0, fee = 0.0;
    MYSQL_RES *result = NULL;
    MYSQL_ROW row;

    if (!get_logged_in_user(db, headers, &user_id)) {
        booking_error(client, 401, "Please log in first.");
        return;
    }

    if (!get_form_value(body, "booking_id", id_text, sizeof(id_text)) ||
        (booking_id = atoi(id_text)) <= 0) {
        booking_error(client, 400, "A valid booking ID is required.");
        return;
    }

    if (mysql_autocommit(db, 0) != 0) {
        booking_error(client, 500, "Could not start cancellation.");
        return;
    }

    snprintf(sql, sizeof(sql),
        "SELECT booking_status, train_id, "
        "DATE_FORMAT(travel_date,'%%Y-%%m-%%d'), quantity_kg, total_fare, "
        "travel_date > CURDATE() "
        "FROM reservations WHERE booking_id=%d AND user_id=%d FOR UPDATE",
        booking_id, user_id);

    if (mysql_query(db, sql) != 0 ||
        (result = mysql_store_result(db)) == NULL)
        goto fail;

    row = mysql_fetch_row(result);

    if (!row) {
        error = "Booking not found.";
        status_code = 400;
        goto fail;
    }

    if (strcmp(row[0], "Confirmed") != 0) {
        error = "This booking is already cancelled.";
        status_code = 400;
        goto fail;
    }

    if (strcmp(row[5], "1") != 0) {
        error = "Bookings cannot be cancelled on or after the travel date.";
        status_code = 400;
        goto fail;
    }

    snprintf(train_id, sizeof(train_id), "%s", row[1]);
    snprintf(travel_date, sizeof(travel_date), "%s", row[2]);
    quantity = atof(row[3]);

    mysql_free_result(result);
    result = NULL;

    if (!exec_fmt(db,
            "UPDATE reservations SET booking_status='Cancelled' "
            "WHERE booking_id=%d", booking_id) ||
        !exec_fmt(db,
            "UPDATE capacity SET available_capacity_kg = "
            "LEAST(total_capacity_kg, available_capacity_kg + %.2f) "
            "WHERE train_id=%s AND travel_date='%s'",
            quantity, train_id, travel_date))
        goto fail;

    /* Refund 90% of the amount if the booking was paid. */
    snprintf(sql, sizeof(sql),
        "SELECT amount FROM payments "
        "WHERE booking_id=%d AND payment_status='Paid'", booking_id);

    if (mysql_query(db, sql) != 0 ||
        (result = mysql_store_result(db)) == NULL)
        goto fail;

    row = mysql_fetch_row(result);

    if (row && row[0]) {
        double paid = atof(row[0]);
        refund = paid * 0.90;
        fee = paid - refund;

        mysql_free_result(result);
        result = NULL;

        if (!exec_fmt(db,
                "UPDATE payments SET payment_status='Refunded' "
                "WHERE booking_id=%d", booking_id))
            goto fail;
    }
    else {
        mysql_free_result(result);
        result = NULL;
    }

    if (mysql_commit(db) != 0)
        goto fail;

    mysql_autocommit(db, 1);

    snprintf(response, sizeof(response),
        "{\"success\":true,\"message\":\"Booking cancelled.\","
        "\"refund_amount\":%.2f,\"cancellation_fee\":%.2f}",
        refund, fee);

    send_booking_json(client, 200, response);
    return;

fail:
    if (result)
        mysql_free_result(result);

    mysql_rollback(db);
    mysql_autocommit(db, 1);
    booking_error(client, status_code, error);
}

/* ======================= PAYMENT (simulated) ======================= */

void api_pay(SOCKET client, MYSQL *db,
             const char *body, const char *headers)
{
    char id_text[32], method_text[32], sql[700], response[400];
    char amount[32] = "0.00";
    const char *method = NULL;
    int user_id = 0, booking_id = 0;

    if (!get_logged_in_user(db, headers, &user_id)) {
        booking_error(client, 401, "Please log in first.");
        return;
    }

    if (!get_form_value(body, "booking_id", id_text, sizeof(id_text)) ||
        (booking_id = atoi(id_text)) <= 0 ||
        !get_form_value(body, "method", method_text, sizeof(method_text))) {
        booking_error(client, 400, "Booking ID and payment method are required.");
        return;
    }

    if (strcmp(method_text, "UPI") == 0)
        method = "UPI";
    else if (strcmp(method_text, "Card") == 0)
        method = "Credit/Debit Card";
    else if (strcmp(method_text, "NetBanking") == 0)
        method = "Net Banking";
    else {
        booking_error(client, 400, "Choose a valid payment method.");
        return;
    }

    snprintf(sql, sizeof(sql),
        "INSERT INTO payments (booking_id, amount, payment_method, payment_status) "
        "SELECT booking_id, total_fare, '%s', 'Paid' FROM reservations "
        "WHERE booking_id=%d AND user_id=%d AND booking_status='Confirmed'",
        method, booking_id, user_id);

    if (mysql_query(db, sql) != 0) {
        if (mysql_errno(db) == 1062)
            booking_error(client, 409, "This booking has already been paid.");
        else
            booking_error(client, 500, "Payment failed. Please try again.");
        return;
    }

    if (mysql_affected_rows(db) == 0) {
        booking_error(client, 400, "Booking not found or not payable.");
        return;
    }

    unsigned long long payment_id =
        (unsigned long long)mysql_insert_id(db);

    snprintf(sql, sizeof(sql),
        "SELECT amount FROM payments WHERE payment_id=%llu", payment_id);

    if (mysql_query(db, sql) == 0) {
        MYSQL_RES *result = mysql_store_result(db);
        MYSQL_ROW row = result ? mysql_fetch_row(result) : NULL;

        if (row && row[0])
            snprintf(amount, sizeof(amount), "%s", row[0]);

        if (result)
            mysql_free_result(result);
    }

    snprintf(response, sizeof(response),
        "{\"success\":true,\"message\":\"Payment successful.\","
        "\"payment_id\":%llu,\"receipt\":\"RCPT-%06llu\","
        "\"amount\":%s,\"method\":\"%s\"}",
        payment_id, payment_id, amount, method);

    send_booking_json(client, 200, response);
}