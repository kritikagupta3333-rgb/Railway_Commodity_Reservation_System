
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <winsock2.h>
#include <mysql.h>
#include "database.h"

#define JSON_SIZE 32768

static void append_text(char *buffer, size_t size,
                        size_t *position, const char *format, ...)
{
    if (*position >= size - 1)
        return;

    va_list args;
    va_start(args, format);

    int written = vsnprintf(
        buffer + *position,
        size - *position,
        format,
        args
    );

    va_end(args);

    if (written > 0) {
        if ((size_t)written >= size - *position)
            *position = size - 1;
        else
            *position += (size_t)written;
    }
}

static void append_json_string(char *buffer, size_t size,
                               size_t *position, const char *value)
{
    append_text(buffer, size, position, "\"");

    if (value != NULL) {
        for (const unsigned char *p =
                 (const unsigned char *)value; *p; p++) {

            if (*p == '"' || *p == '\\') {
                append_text(buffer, size, position, "\\%c", *p);
            }
            else if (*p == '\n') {
                append_text(buffer, size, position, "\\n");
            }
            else if (*p == '\r') {
                append_text(buffer, size, position, "\\r");
            }
            else if (*p == '\t') {
                append_text(buffer, size, position, "\\t");
            }
            else if (*p < 32) {
                append_text(buffer, size, position, " ");
            }
            else {
                char character[2] = {(char)*p, '\0'};
                append_text(buffer, size, position, "%s", character);
            }
        }
    }

    append_text(buffer, size, position, "\"");
}

static void send_json(SOCKET client, const char *json)
{
    char response[JSON_SIZE + 512];

    int length = snprintf(
        response,
        sizeof(response),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json; charset=utf-8\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n%s",
        strlen(json),
        json
    );

    if (length > 0 && (size_t)length < sizeof(response)) {
        size_t sent = 0;

        while (sent < (size_t)length) {
            int result = send(
                client,
                response + sent,
                length - (int)sent,
                0
            );

            if (result <= 0)
                break;

            sent += (size_t)result;
        }
    }
}

/* ---------------- COMMODITY API ---------------- */

void api_commodities(SOCKET client, MYSQL *db)
{
    MYSQL_RES *result;
    MYSQL_ROW row;

    char json[JSON_SIZE];
    size_t position = 0;
    int first = 1;

    if (mysql_query(
        db,
        "SELECT commodity_id, commodity_name, description "
        "FROM commodities ORDER BY commodity_name"
    ) != 0) {

        fprintf(stderr, "Commodity query error: %s\n",
                mysql_error(db));

        send_json(client,
            "{\"success\":false,\"message\":\"Could not load commodities.\"}");
        return;
    }

    result = mysql_store_result(db);

    if (result == NULL) {
        fprintf(stderr, "Commodity result error: %s\n",
                mysql_error(db));

        send_json(client,
            "{\"success\":false,\"message\":\"Could not load commodities.\"}");
        return;
    }

    append_text(json, sizeof(json), &position,
                "{\"success\":true,\"commodities\":[");

    while ((row = mysql_fetch_row(result)) != NULL) {

        if (!first)
            append_text(json, sizeof(json), &position, ",");

        append_text(json, sizeof(json), &position,
                    "{\"id\":%s,\"name\":",
                    row[0] ? row[0] : "0");

        append_json_string(
            json, sizeof(json), &position,
            row[1] ? row[1] : ""
        );

        append_text(json, sizeof(json), &position,
                    ",\"description\":");

        append_json_string(
            json, sizeof(json), &position,
            row[2] ? row[2] : ""
        );

        append_text(json, sizeof(json), &position, "}");

        first = 0;
    }

    append_text(json, sizeof(json), &position, "]}");

    mysql_free_result(result);
    send_json(client, json);
}

/* ---------------- TRAIN API ---------------- */

void api_trains(SOCKET client, MYSQL *db)
{
    MYSQL_RES *train_result;
    MYSQL_ROW train_row;

    char json[JSON_SIZE];
    size_t position = 0;
    int first_train = 1;

    if (mysql_query(
        db,
        "SELECT train_id, train_number, train_name "
        "FROM trains ORDER BY train_number"
    ) != 0) {

        fprintf(stderr, "Train query error: %s\n",
                mysql_error(db));

        send_json(client,
            "{\"success\":false,\"message\":\"Could not load trains.\"}");
        return;
    }

    train_result = mysql_store_result(db);

    if (train_result == NULL) {
        fprintf(stderr, "Train result error: %s\n",
                mysql_error(db));

        send_json(client,
            "{\"success\":false,\"message\":\"Could not load trains.\"}");
        return;
    }

    append_text(json, sizeof(json), &position,
                "{\"success\":true,\"trains\":[");

    while ((train_row = mysql_fetch_row(train_result)) != NULL) {

        if (!first_train)
            append_text(json, sizeof(json), &position, ",");

        append_text(json, sizeof(json), &position,
                    "{\"id\":%s,\"number\":",
                    train_row[0] ? train_row[0] : "0");

        append_json_string(
            json, sizeof(json), &position,
            train_row[1] ? train_row[1] : ""
        );

        append_text(json, sizeof(json), &position,
                    ",\"name\":");

        append_json_string(
            json, sizeof(json), &position,
            train_row[2] ? train_row[2] : ""
        );

        append_text(json, sizeof(json), &position,
                    ",\"source\":\"\",\"destination\":\"\","
                    "\"distance\":0,\"stations\":[");

        char station_query[256];

        snprintf(
            station_query,
            sizeof(station_query),
            "SELECT station_name, distance_from_source_km "
            "FROM route_stations "
            "WHERE train_id = %s ORDER BY stop_order",
            train_row[0]
        );

        if (mysql_query(db, station_query) != 0) {

            fprintf(stderr, "Station query error: %s\n",
                    mysql_error(db));

            mysql_free_result(train_result);

            send_json(client,
                "{\"success\":false,\"message\":\"Could not load train stations.\"}");
            return;
        }

        MYSQL_RES *station_result = mysql_store_result(db);

        if (station_result == NULL) {
            mysql_free_result(train_result);

            send_json(client,
                "{\"success\":false,\"message\":\"Could not load train stations.\"}");
            return;
        }

        MYSQL_ROW station_row;
        int first_station = 1;

        while ((station_row = mysql_fetch_row(station_result)) != NULL) {

            if (!first_station)
                append_text(json, sizeof(json), &position, ",");

            append_text(json, sizeof(json), &position,
                        "{\"name\":");

            append_json_string(
                json, sizeof(json), &position,
                station_row[0] ? station_row[0] : ""
            );

            append_text(json, sizeof(json), &position,
                        ",\"distance\":%s}",
                        station_row[1] ? station_row[1] : "0");

            first_station = 0;
        }

        mysql_free_result(station_result);

        append_text(json, sizeof(json), &position, "]}");

        first_train = 0;
    }

    append_text(json, sizeof(json), &position, "]}");

    mysql_free_result(train_result);

    send_json(client, json);
}
