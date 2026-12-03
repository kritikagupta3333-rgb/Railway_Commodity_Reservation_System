CREATE DATABASE IF NOT EXISTS railway_commodity_db;
USE railway_commodity_db;

-- 1. USER RECORDS
CREATE TABLE IF NOT EXISTS users (
    user_id INT AUTO_INCREMENT PRIMARY KEY,
    full_name VARCHAR(100) NOT NULL,
    email VARCHAR(100) NOT NULL UNIQUE,
    phone VARCHAR(15),
    password_hash VARCHAR(255) NULL,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

-- 2. COMMODITY DATABASE
CREATE TABLE IF NOT EXISTS commodities (
    commodity_id INT AUTO_INCREMENT PRIMARY KEY,
    commodity_name VARCHAR(100) NOT NULL,
    description VARCHAR(255),
    weight_per_unit DECIMAL(10,2) DEFAULT 1.00
);

-- 3. TRAIN DATABASE
CREATE TABLE IF NOT EXISTS trains (
    train_id INT AUTO_INCREMENT PRIMARY KEY,
    train_number VARCHAR(20) NOT NULL UNIQUE,
    train_name VARCHAR(100) NOT NULL
);

-- 4. TRAIN ROUTES
CREATE TABLE IF NOT EXISTS train_routes (
    route_id INT AUTO_INCREMENT PRIMARY KEY,
    train_id INT NOT NULL,
    source_station VARCHAR(100) NOT NULL,
    destination_station VARCHAR(100) NOT NULL,
    distance_km DECIMAL(10,2) NOT NULL,
    FOREIGN KEY (train_id) REFERENCES trains(train_id)
);

-- 5. INTERMEDIATE STATIONS
CREATE TABLE IF NOT EXISTS route_stations (
    station_id INT AUTO_INCREMENT PRIMARY KEY,
    train_id INT NOT NULL,
    station_name VARCHAR(100) NOT NULL,
    stop_order INT NOT NULL,
    distance_from_source_km DECIMAL(10,2) NOT NULL,
    FOREIGN KEY (train_id) REFERENCES trains(train_id),
    UNIQUE (train_id, stop_order)
);

-- 6. CAPACITY DATABASE (one row per train per date)
CREATE TABLE IF NOT EXISTS capacity (
    capacity_id INT AUTO_INCREMENT PRIMARY KEY,
    train_id INT NOT NULL,
    travel_date DATE NOT NULL,
    total_capacity_kg DECIMAL(10,2) NOT NULL,
    available_capacity_kg DECIMAL(10,2) NOT NULL,
    FOREIGN KEY (train_id) REFERENCES trains(train_id),
    UNIQUE KEY uq_train_date (train_id, travel_date)
);

-- 7. FARE DATABASE
CREATE TABLE IF NOT EXISTS fare_rates (
    rate_id INT AUTO_INCREMENT PRIMARY KEY,
    rate_per_kg_km DECIMAL(10,2) NOT NULL
);

-- 8. RESERVATION DATABASE
CREATE TABLE IF NOT EXISTS reservations (
    booking_id INT AUTO_INCREMENT PRIMARY KEY,
    user_id INT NOT NULL,
    commodity_id INT NOT NULL,
    train_id INT NOT NULL,
    quantity_kg DECIMAL(10,2) NOT NULL,
    booking_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    travel_date DATE NOT NULL,
    source_station VARCHAR(100) NOT NULL,
    destination_station VARCHAR(100) NOT NULL,
    total_fare DECIMAL(10,2) NOT NULL,
    booking_status VARCHAR(30) DEFAULT 'Confirmed',
    FOREIGN KEY (user_id) REFERENCES users(user_id),
    FOREIGN KEY (commodity_id) REFERENCES commodities(commodity_id),
    FOREIGN KEY (train_id) REFERENCES trains(train_id),
    INDEX idx_user_booking (user_id, booking_id)
);

-- 9. PAYMENT DATABASE (one payment per booking)
CREATE TABLE IF NOT EXISTS payments (
    payment_id INT AUTO_INCREMENT PRIMARY KEY,
    booking_id INT NOT NULL,
    amount DECIMAL(10,2) NOT NULL,
    payment_method VARCHAR(50),
    payment_status VARCHAR(30) DEFAULT 'Pending',
    payment_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (booking_id) REFERENCES reservations(booking_id),
    UNIQUE KEY uq_payment_booking (booking_id)
);

-- 10. USER SESSION MANAGEMENT
CREATE TABLE IF NOT EXISTS user_sessions (
    session_id INT AUTO_INCREMENT PRIMARY KEY,
    user_id INT NOT NULL,
    session_token CHAR(64) NOT NULL UNIQUE,
    expires_at DATETIME NOT NULL,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (user_id)
        REFERENCES users(user_id)
        ON DELETE CASCADE
);

-- SAMPLE COMMODITIES
INSERT IGNORE INTO commodities
(commodity_id, commodity_name, description, weight_per_unit)
VALUES
(1, 'Food Grains', 'Packaged food grains', 1.00),
(2, 'Textiles', 'Packed textile materials', 1.00),
(3, 'Machinery Parts', 'Industrial machinery parts', 1.00);

-- SAMPLE TRAINS
INSERT IGNORE INTO trains
(train_id, train_number, train_name)
VALUES
(1, 'RC101', 'Railway Express'),
(2, 'RC202', 'National Transport Express');

-- SAMPLE ROUTES
INSERT INTO train_routes
(route_id, train_id, source_station, destination_station, distance_km)
SELECT 1, 1, 'Howrah', 'Delhi', 1530.00
WHERE NOT EXISTS (SELECT 1 FROM train_routes WHERE train_id = 1);

INSERT INTO train_routes
(route_id, train_id, source_station, destination_station, distance_km)
SELECT 2, 2, 'Kolkata', 'Mumbai', 1960.00
WHERE NOT EXISTS (SELECT 1 FROM train_routes WHERE train_id = 2);

-- INTERMEDIATE STATIONS FOR RC101
INSERT IGNORE INTO route_stations
(train_id, station_name, stop_order, distance_from_source_km)
VALUES
(1, 'Howrah', 1, 0.00),
(1, 'Asansol', 2, 200.00),
(1, 'Dhanbad', 3, 260.00),
(1, 'Gaya', 4, 450.00),
(1, 'Delhi', 5, 1530.00);

-- INTERMEDIATE STATIONS FOR RC202
INSERT IGNORE INTO route_stations
(train_id, station_name, stop_order, distance_from_source_km)
VALUES
(2, 'Kolkata', 1, 0.00),
(2, 'Asansol', 2, 200.00),
(2, 'Nagpur', 3, 1100.00),
(2, 'Bhusawal', 4, 1450.00),
(2, 'Mumbai', 5, 1960.00);

-- SAMPLE CAPACITY
INSERT IGNORE INTO capacity
(train_id, travel_date, total_capacity_kg, available_capacity_kg)
SELECT t.train_id, d.travel_date,
       CASE WHEN t.train_id = 1 THEN 10000.00 ELSE 12000.00 END,
       CASE WHEN t.train_id = 1 THEN 8000.00 ELSE 9500.00 END
FROM trains t
CROSS JOIN (
    SELECT DATE('2026-12-05') AS travel_date
    UNION ALL SELECT DATE('2026-12-06')
    UNION ALL SELECT DATE('2026-12-07')
    UNION ALL SELECT DATE('2026-12-08')
    UNION ALL SELECT DATE('2026-12-09')
    UNION ALL SELECT DATE('2026-12-10')
    UNION ALL SELECT DATE('2027-01-15')
) d;

-- SAMPLE FARE RATE
INSERT IGNORE INTO fare_rates (rate_id, rate_per_kg_km)
VALUES (1, 0.05);

SELECT 'Database setup completed successfully' AS Result;
SHOW TABLES;