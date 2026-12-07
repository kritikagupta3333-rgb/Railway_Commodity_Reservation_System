# ---- build ----
FROM debian:bookworm-slim AS build

RUN apt-get update \
 && apt-get install -y --no-install-recommends gcc libc6-dev libmariadb-dev libssl-dev \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY *.c *.h ./

RUN gcc -O2 -Wall -o main \
      main.c database.c auth.c booking.c commodity.c train.c \
      $(mariadb_config --cflags --libs) -lssl -lcrypto -lpthread

# ---- run ----
FROM debian:bookworm-slim

RUN apt-get update \
 && apt-get install -y --no-install-recommends libmariadb3 libssl3 ca-certificates \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY --from=build /src/main ./main
COPY templates ./templates
COPY static ./static
COPY database/db.sql ./database/db.sql

USER nobody
ENV PORT=8080
EXPOSE 8080

CMD ["./main"]
