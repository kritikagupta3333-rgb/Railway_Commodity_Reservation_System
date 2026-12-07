# Railway Commodity Reservation System

## Project Overview

The Railway Commodity Reservation System is a web-based mini project developed using C, MySQL, HTML, CSS and JavaScript.

It lets users register, log in, view commodities and trains, check availability and fare, reserve cargo space, pay, cancel and track their bookings.

**Project tagline:** A Simple and Efficient Railway Commodity Reservation Platform

## Technologies Used

- Frontend: HTML5, CSS3, JavaScript (popup-based login UI)
- Backend: C
- Server communication: Winsock on Windows, POSIX sockets on Linux
- Database: MySQL 8.0
- Database connectivity: MariaDB C Connector
- Compiler: GCC (MSYS2 UCRT64)
- Development environment: Visual Studio Code

## Main Features

1. User registration and login (popup window)
2. Password hashing (PBKDF2-SHA256)
3. Session-based authentication
4. Change password (logged-in users)
5. Forgot password (email + registered phone verification)
6. Account deletion
7. Commodity listing
8. Train, route and station information
9. Availability checking
10. Reservation creation with capacity locking
11. Fare calculation
12. Simulated payment with receipt
13. Booking cancellation with refund details (10% cancellation fee)
14. Booking status and "My Reservations" view

## Project Structure

```text
Railway_Commodity_Reservation_System/
│
├── database/
│   └── db.sql
│
├── static/
│   ├── script.js
│   ├── auth.js
│   ├── status.js
│   └── style.css
│
├── templates/
│   ├── index.html
│   ├── commodity.html
│   ├── availability.html
│   ├── booking.html
│   └── status.html
│
├── main.c
├── database.c
├── database.h
├── db_test.c
├── auth.c
├── auth.h
├── booking.c
├── booking.h
├── commodity.c
├── commodity.h
├── train.c
├── train.h
├── platform.h
├── Dockerfile
├── docker-compose.yml
├── railway.json
├── .gitignore
└── README.md
```

## Database Setup

1. Start MySQL Server 8.0.
2. Open MySQL Workbench.
3. Open the `database/db.sql` file and execute it.
4. Confirm that the `railway_commodity_db` database and its tables exist.

If you already have an older copy of the database, run this once instead:

```sql
USE railway_commodity_db;

DELETE c1 FROM capacity c1
JOIN capacity c2
  ON c1.train_id = c2.train_id
 AND c1.travel_date = c2.travel_date
 AND c1.capacity_id > c2.capacity_id;

ALTER TABLE capacity ADD UNIQUE KEY uq_train_date (train_id, travel_date);
ALTER TABLE payments ADD UNIQUE KEY uq_payment_booking (booking_id);
```

Tables used: users, commodities, trains, train_routes, route_stations, capacity, fare_rates, reservations, payments, user_sessions.

## Requirements

Run it locally on Windows (below), or with Docker on any OS (see **Deployment**).

- Windows 10 or Windows 11
- GCC compiler (MSYS2 UCRT64)
- MySQL Server 8.0
- MariaDB C Connector
- Modern web browser

## Configuration

Set the database credentials in PowerShell before running the backend:

```powershell
$env:RAILWAY_DB_USER = "root"
$env:RAILWAY_DB_PASSWORD = Read-Host "Enter your MySQL password"
```

## Compilation

Open PowerShell in the project directory (the server reads `templates/` and `static/` using relative paths, so it must run from this folder).

```powershell
gcc main.c database.c auth.c booking.c commodity.c train.c -o main.exe -I"C:/msys64/ucrt64/include/mariadb" -L"C:/msys64/ucrt64/lib" -lmariadb -lws2_32 -lbcrypt
```

Optional database connection test:

```powershell
gcc db_test.c database.c -o db_test.exe -I"C:/msys64/ucrt64/include/mariadb" -L"C:/msys64/ucrt64/lib" -lmariadb
```

## Running the Project

1. Ensure MySQL Server is running.
2. Set the database environment variables.
3. Compile the backend.
4. Start the server:

```powershell
.\main.exe
```

5. Open the browser and visit `http://localhost:8080`

## API Endpoints

| Method | Endpoint | Purpose |
|---|---|---|
| POST | /api/register | Create account |
| POST | /api/login | Log in |
| POST | /api/logout | Log out |
| GET | /api/me | Current user |
| POST | /api/change-password | Change password |
| POST | /api/forgot-password | Reset password |
| POST | /api/delete-account | Delete account |
| GET | /api/commodities | List commodities |
| GET | /api/trains | List trains and stations |
| GET | /api/availability | Check capacity and fare |
| POST | /api/book | Create reservation |
| GET | /api/status | Booking by ID |
| GET | /api/mybookings | All bookings of the user |
| POST | /api/pay | Pay for a booking |
| POST | /api/cancel | Cancel a booking |

## Fare Calculation

**Fare = Quantity × Journey Distance × Rate**

The sample rate is ₹0.05 per kg-km. Journey distance is the difference between the source and destination station distances.

## Cancellation and Refund

A confirmed booking can be cancelled before its travel date. The reserved capacity is returned to the train. If the booking was paid, 90% of the amount is refunded and 10% is kept as a cancellation fee.

## Important Notes

- Train, route and capacity records are sample project data.
- Payment is simulated for demonstration; no real payment gateway is connected.
- Forgot password verifies the registered email and phone number because the project has no email server. A production system would send an emailed reset link.
- The backend builds on Windows (Winsock + BCrypt) and on Linux (POSIX sockets + OpenSSL), so it can be deployed with Docker.
- On startup the server runs `database/db.sql` automatically (safe to re-run), so tables and sample data are created without MySQL Workbench. Set `DB_AUTO_INIT=0` to turn this off.
- The project is intended for academic demonstration and learning.

## Deployment

### Run with Docker (any OS)

```bash
docker compose up --build
```

Open `http://localhost:8080`. MySQL runs in a container and the schema is created automatically.

### Deploy on Railway.app

1. Install the CLI and log in: `npm i -g @railway/cli`, then `railway login`.
2. In this folder: `railway init` (create a new project).
3. Add MySQL: `railway add -d mysql`.
4. Add the app service linked to MySQL: `railway add -s web -v 'MYSQL_URL=${{MySQL.MYSQL_URL}}'`.
5. Deploy the code: `railway up -s web`.
6. Make it public: `railway domain -s web`, then open the URL it prints.

Railway builds the `Dockerfile`, sets `PORT`, and checks `/healthz`. No other variables are needed.

### Environment variables

| Variable | Purpose | Default |
|---|---|---|
| `PORT` | HTTP port | `8080` |
| `MYSQL_URL` | `mysql://user:pass@host:port/db` (Railway sets this on its MySQL service) | - |
| `RAILWAY_DB_HOST`, `RAILWAY_DB_PORT`, `RAILWAY_DB_USER`, `RAILWAY_DB_PASSWORD` | Separate settings (take priority over `MYSQL_URL`) | `127.0.0.1`, `3306`, `root`, empty |
| `RAILWAY_DB_SSL` | `1` to require TLS to MySQL (Aiven, TiDB Cloud) | off |
| `DB_AUTO_INIT` | `0` to skip running `database/db.sql` at startup | on |

The database name is always `railway_commodity_db`.

## Future Enhancements

- Real payment gateway integration
- Email and SMS notifications and emailed password reset
- Administrator dashboard (trains, routes, rates, capacity)
- Search trains by source, destination and date
- Reporting and live railway data integration

## Project Purpose

This mini project demonstrates database connectivity, client-server communication, authentication, transaction handling, reservation processing and web interface development using C and MySQL.