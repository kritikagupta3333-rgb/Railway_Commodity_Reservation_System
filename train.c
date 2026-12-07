
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <mysql.h>
#include "database.h"

#define QUERY_SIZE 2048

static void url_decode(const char *src, char *dest, size_t size)
{
    size_t i = 0;

    while (*src && i + 1 < size) {
        if (*src == '+') {
            dest[i++] = ' ';
            src++;
        }
        else if (*src == '%' &&
                 isxdigit((unsigned char)src[1]) &&
                 isxdigit((unsigned char)src[2])) {
            char hex[3] = { src[1], src[2], '\0' };
            dest[i++] = (char)strtol(hex, NULL, 16);
            src += 3;
        }
        else {
            dest[i++] = *src++;
        }
    }

    dest[i] = '\0';
}

static void get_query_value(
    const char *query,
    const char *key,
    char *output,
    size_t output_size)
{
    char copy[QUERY_SIZE];
    char *part;
    char *question;

    output[0] = '\0';

    if (query == NULL || output_size == 0)
        return;

    snprintf(copy, sizeof(copy), "%s", query);

    question = strchr(copy, '?');

    if (question != NULL)
        memmove(copy, question + 1, strlen(question + 1) + 1);

    part = strtok(copy, "&");

    while (part != NULL) {
        char *equals = strchr(part, '=');

        if (equals != NULL) {
            *equals = '\0';

            if (strcmp(part, key) == 0) {
                url_decode(equals + 1, output, output_size);
                return;
            }
        }

        part = strtok(NULL, "&");
    }
}

static void send_availability_response(
    SOCKET client,
    int status,
    const char *json)
{
    char response[4096];

    const char *status_text =
        status == 200 ? "OK" :
        status == 400 ? "Bad Request" :
        status == 404 ? "Not Found" :
        "Internal Server Error";

    int length = snprintf(
        response,
        sizeof(response),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: application/json; charset=utf-8\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: close\r\n"
        "Content-Length: %d\r\n\r\n%s",
        status,
        status_text,
        (int)strlen(json),
        json
    );

    if (length > 0 && length < (int)sizeof(response)) {
        int sent = 0;

        while (sent < length) {
            int result = send(
                client,
                response + sent,
                length - sent,
                0
            );

            if (result <= 0)
                break;

            sent += result;
        }
    }
}

/* Validate the date and make sure the train exists. */
static int validate_date_and_train(
    MYSQL *db,
    int train_id,
    const char *date)
{
    MYSQL_STMT *stmt = mysql_stmt_init(db);

    if (stmt == NULL)
        return -1;

    const char *sql =
        "SELECT EXISTS(SELECT 1 FROM trains WHERE train_id = ?) "
        "AND STR_TO_DATE(?, '%Y-%m-%d') IS NOT NULL "
        "AND DATE_FORMAT(STR_TO_DATE(?, '%Y-%m-%d'), '%Y-%m-%d') = ? "
        "AND STR_TO_DATE(?, '%Y-%m-%d') > CURDATE()";

    if (mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql)) != 0) {
        mysql_stmt_close(stmt);
        return -1;
    }

    MYSQL_BIND params[5];
    MYSQL_BIND result;
    unsigned long date_length = (unsigned long)strlen(date);
    long valid = 0;

    memset(params, 0, sizeof(params));
    memset(&result, 0, sizeof(result));

    params[0].buffer_type = MYSQL_TYPE_LONG;
    params[0].buffer = &train_id;

    for (int i = 1; i < 5; i++) {
        params[i].buffer_type = MYSQL_TYPE_STRING;
        params[i].buffer = (void *)date;
        params[i].buffer_length = (unsigned long)strlen(date);
        params[i].length = &date_length;
    }

    if (mysql_stmt_bind_param(stmt, params) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        mysql_stmt_close(stmt);
        return -1;
    }

    result.buffer_type = MYSQL_TYPE_LONG;
    result.buffer = &valid;

    if (mysql_stmt_bind_result(stmt, &result) != 0 ||
        mysql_stmt_fetch(stmt) != 0) {
        mysql_stmt_close(stmt);
        return -1;
    }

    mysql_stmt_close(stmt);
    return (int)valid;
}

/*
   Create simulated capacity only when no record exists.
   The unique train/date key prevents duplicate records.
   Existing capacity is never reset.
*/
static int create_simulated_capacity(
    MYSQL *db,
    int train_id,
    const char *date)
{
    MYSQL_STMT *stmt = mysql_stmt_init(db);

    if (stmt == NULL)
        return 0;

    const char *sql =
        "INSERT INTO capacity "
        "(train_id, travel_date, total_capacity_kg, available_capacity_kg) "
        "SELECT train_id, ?, "
        "CASE "
        "WHEN train_id = 1 THEN 10000.00 "
        "WHEN train_id = 2 THEN 12000.00 "
        "ELSE 0.00 END, "
        "CASE "
        "WHEN train_id = 1 THEN 10000.00 "
        "WHEN train_id = 2 THEN 12000.00 "
        "ELSE 0.00 END "
        "FROM trains "
        "WHERE train_id = ? "
        "AND train_id IN (1, 2) "
        "ON DUPLICATE KEY UPDATE capacity_id = capacity_id";

    if (mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql)) != 0) {
        mysql_stmt_close(stmt);
        return 0;
    }

    MYSQL_BIND params[2];
    unsigned long date_length = (unsigned long)strlen(date);

    memset(params, 0, sizeof(params));

    params[0].buffer_type = MYSQL_TYPE_STRING;
    params[0].buffer = (void *)date;
    params[0].buffer_length = date_length;
    params[0].length = &date_length;

    params[1].buffer_type = MYSQL_TYPE_LONG;
    params[1].buffer = &train_id;

    int success =
        mysql_stmt_bind_param(stmt, params) == 0 &&
        mysql_stmt_execute(stmt) == 0;

    mysql_stmt_close(stmt);
    return success;
}

void api_availability(SOCKET client, MYSQL *db, const char *query)
{
    char train_text[32];
    char date[32];
    char quantity_text[32];
    char source[128];
    char destination[128];

    int train_id;
    double quantity;
    double available_capacity = 0.0;
    double segment_distance = 0.0;
    double fare;

    MYSQL_STMT *stmt = NULL;
    MYSQL_BIND params[4];
    MYSQL_BIND results[2];

    get_query_value(query, "train_id", train_text, sizeof(train_text));
    get_query_value(query, "date", date, sizeof(date));
    get_query_value(query, "quantity_kg", quantity_text,
                    sizeof(quantity_text));
    get_query_value(query, "source_station", source, sizeof(source));
    get_query_value(query, "destination_station", destination,
                    sizeof(destination));

    train_id = atoi(train_text);
    quantity = atof(quantity_text);

    if (db == NULL || train_id <= 0 || quantity <= 0 ||
        date[0] == '\0' || source[0] == '\0' ||
        destination[0] == '\0') {
        send_availability_response(
            client,
            400,
            "{\"success\":false,\"available\":false,"
            "\"message\":\"Please provide a valid train, date, route and quantity.\"}"
        );
        return;
    }

    if (strlen(date) != 10 ||
        date[4] != '-' || date[7] != '-') {
        send_availability_response(
            client,
            400,
            "{\"success\":false,\"available\":false,"
            "\"message\":\"Enter a valid travel date.\"}"
        );
        return;
    }

    int date_check = validate_date_and_train(db, train_id, date);

    if (date_check < 0) {
        send_availability_response(
            client,
            500,
            "{\"success\":false,\"message\":\"Could not validate the travel date.\"}"
        );
        return;
    }

    if (date_check == 0) {
        send_availability_response(
            client,
            400,
            "{\"success\":false,\"available\":false,"
            "\"message\":\"Select a valid future date and an available train.\"}"
        );
        return;
    }

    if (!create_simulated_capacity(db, train_id, date)) {
        send_availability_response(
            client,
            500,
            "{\"success\":false,\"message\":\"Could not prepare capacity for the selected date.\"}"
        );
        return;
    }

    stmt = mysql_stmt_init(db);

    if (stmt == NULL) {
        send_availability_response(
            client,
            500,
            "{\"success\":false,\"message\":\"Could not initialize database query.\"}"
        );
        return;
    }

    const char *sql =
        "SELECT c.available_capacity_kg, "
        "(dest.distance_from_source_km - src.distance_from_source_km) "
        "AS segment_distance "
        "FROM capacity c "
        "JOIN route_stations src ON src.train_id = c.train_id "
        "JOIN route_stations dest ON dest.train_id = c.train_id "
        "WHERE c.train_id = ? "
        "AND c.travel_date = ? "
        "AND LOWER(src.station_name) = LOWER(?) "
        "AND LOWER(dest.station_name) = LOWER(?) "
        "AND src.stop_order < dest.stop_order "
        "LIMIT 1";

    if (mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql)) != 0) {
        mysql_stmt_close(stmt);

        send_availability_response(
            client,
            500,
            "{\"success\":false,\"message\":\"Could not prepare availability query.\"}"
        );
        return;
    }

    memset(params, 0, sizeof(params));

    unsigned long date_length = (unsigned long)strlen(date);
    unsigned long source_length = (unsigned long)strlen(source);
    unsigned long destination_length = (unsigned long)strlen(destination);

    params[0].buffer_type = MYSQL_TYPE_LONG;
    params[0].buffer = &train_id;

    params[1].buffer_type = MYSQL_TYPE_STRING;
    params[1].buffer = date;
    params[1].buffer_length = sizeof(date);
    params[1].length = &date_length;

    params[2].buffer_type = MYSQL_TYPE_STRING;
    params[2].buffer = source;
    params[2].buffer_length = sizeof(source);
    params[2].length = &source_length;

    params[3].buffer_type = MYSQL_TYPE_STRING;
    params[3].buffer = destination;
    params[3].buffer_length = sizeof(destination);
    params[3].length = &destination_length;

    if (mysql_stmt_bind_param(stmt, params) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        mysql_stmt_close(stmt);

        send_availability_response(
            client,
            500,
            "{\"success\":false,\"message\":\"Availability database query failed.\"}"
        );
        return;
    }

    memset(results, 0, sizeof(results));

    results[0].buffer_type = MYSQL_TYPE_DOUBLE;
    results[0].buffer = &available_capacity;

    results[1].buffer_type = MYSQL_TYPE_DOUBLE;
    results[1].buffer = &segment_distance;

    if (mysql_stmt_bind_result(stmt, results) != 0) {
        mysql_stmt_close(stmt);

        send_availability_response(
            client,
            500,
            "{\"success\":false,\"message\":\"Could not read availability results.\"}"
        );
        return;
    }

    int fetch_result = mysql_stmt_fetch(stmt);

    if (fetch_result == MYSQL_NO_DATA) {
        mysql_stmt_close(stmt);

        send_availability_response(
            client,
            200,
            "{\"success\":true,\"available\":false,"
            "\"message\":\"The selected stations are not a valid forward route for this train.\"}"
        );
        return;
    }

    if (fetch_result != 0 && fetch_result != MYSQL_DATA_TRUNCATED) {
        mysql_stmt_close(stmt);

        send_availability_response(
            client,
            500,
            "{\"success\":false,\"message\":\"Could not retrieve availability.\"}"
        );
        return;
    }

    mysql_stmt_close(stmt);

    if (segment_distance <= 0) {
        send_availability_response(
            client,
            200,
            "{\"success\":true,\"available\":false,"
            "\"message\":\"Invalid route selected.\"}"
        );
        return;
    }

    fare = quantity * segment_distance * 0.05;

    if (quantity <= available_capacity) {
        char json[1024];

        snprintf(
            json,
            sizeof(json),
            "{"
            "\"success\":true,"
            "\"available\":true,"
            "\"available_capacity\":%.2f,"
            "\"segment_distance\":%.2f,"
            "\"quantity_kg\":%.2f,"
            "\"fare\":%.2f,"
            "\"message\":\"Sufficient capacity is available for the selected route.\""
            "}",
            available_capacity,
            segment_distance,
            quantity,
            fare
        );

        send_availability_response(client, 200, json);
    }
    else {
        char json[1024];

        snprintf(
            json,
            sizeof(json),
            "{"
            "\"success\":true,"
            "\"available\":false,"
            "\"available_capacity\":%.2f,"
            "\"segment_distance\":%.2f,"
            "\"quantity_kg\":%.2f,"
            "\"fare\":%.2f,"
            "\"message\":\"Requested quantity exceeds available capacity.\""
            "}",
            available_capacity,
            segment_distance,
            quantity,
            fare
        );

        send_availability_response(client, 200, json);
    }
}
