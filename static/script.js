"use strict";

const API = "/api";
let availableTrains = [];

async function apiRequest(url, options = {}) {
    const response = await fetch(url, {
        credentials: "same-origin",
        ...options
    });

    const data = await response.json();

    if (!response.ok || data.success === false) {
        throw new Error(data.message || "Request failed.");
    }

    return data;
}

function showMessage(elementId, message, success = false) {
    const element = document.getElementById(elementId);
    if (!element) return;

    element.textContent = message;
    element.className = success ? "message success" : "message error";
}

function formDataToUrlEncoded(form) {
    return new URLSearchParams(new FormData(form)).toString();
}

/* FORM BUTTON VALIDATION */

function updateFormButton(form, button) {
    if (!form || !button) return;

    button.disabled = !form.checkValidity();
}

function setupFormButton(formId, buttonId) {
    const form = document.getElementById(formId);
    const button = document.getElementById(buttonId);

    if (!form || !button) return;

    updateFormButton(form, button);

    form.addEventListener("input", () => {
        updateFormButton(form, button);
    });

    form.addEventListener("change", () => {
        updateFormButton(form, button);
    });
}

/* LOGIN CHECK */

async function checkLogin() {
    try {
        await apiRequest(`${API}/me`);
        return true;
    } catch {
        return false;
    }
}

/* COMMODITIES */

async function loadCommodities() {
    const list = document.getElementById("commodityList");
    const select = document.getElementById("commodity");

    if (!list && !select) return;

    try {
        const data = await apiRequest(`${API}/commodities`);
        const commodities = data.commodities || [];

        if (list) {
            list.replaceChildren();

            commodities.forEach(item => {
                const card = document.createElement("div");
                card.className = "commodity-card";

                const title = document.createElement("h3");
                title.textContent = item.name;

                const description = document.createElement("p");
                description.textContent = item.description || "Commodity";

                card.append(title, description);
                list.appendChild(card);
            });
        }

        if (select) {
            select.replaceChildren();

            const placeholder = document.createElement("option");
            placeholder.value = "";
            placeholder.textContent = "Select commodity";
            select.appendChild(placeholder);

            commodities.forEach(item => {
                const option = document.createElement("option");
                option.value = item.id;
                option.textContent = item.name;
                select.appendChild(option);
            });

            select.dispatchEvent(new Event("change", {
                bubbles: true
            }));
        }

    } catch (error) {
        showMessage("commodityMessage", error.message);
    }
}

/* STATIONS */

function populateStationOptions(trainId) {
    const source = document.getElementById("sourceStation");
    const destination = document.getElementById("destinationStation");

    if (!source || !destination) return;

    source.replaceChildren();
    destination.replaceChildren();

    const sourcePlaceholder = document.createElement("option");
    sourcePlaceholder.value = "";
    sourcePlaceholder.textContent = "Select source station";

    const destinationPlaceholder = document.createElement("option");
    destinationPlaceholder.value = "";
    destinationPlaceholder.textContent = "Select destination station";

    source.appendChild(sourcePlaceholder);
    destination.appendChild(destinationPlaceholder);

    const train = availableTrains.find(
        item => String(item.id) === String(trainId)
    );

    if (!train || !Array.isArray(train.stations)) return;

    train.stations.forEach(station => {
        const sourceOption = document.createElement("option");
        sourceOption.value = station.name;
        sourceOption.textContent = station.name;

        const destinationOption = document.createElement("option");
        destinationOption.value = station.name;
        destinationOption.textContent = station.name;

        source.appendChild(sourceOption);
        destination.appendChild(destinationOption);
    });

    source.dispatchEvent(new Event("change", {
        bubbles: true
    }));

    destination.dispatchEvent(new Event("change", {
        bubbles: true
    }));
}

/* TRAINS */

async function loadTrains() {
    const list = document.getElementById("trainList");
    const select = document.getElementById("train");

    if (!list && !select) return;

    try {
        const data = await apiRequest(`${API}/trains`);
        const trains = data.trains || [];

        availableTrains = trains;

        if (list) {
            list.replaceChildren();

            trains.forEach(train => {
                const card = document.createElement("div");
                card.className = "train-card";

                const title = document.createElement("h3");
                title.textContent = `${train.number} - ${train.name}`;

                const route = document.createElement("p");
                route.textContent = (train.stations || [])
                    .map(station => station.name)
                    .join(" → ");

                card.append(title, route);
                list.appendChild(card);
            });
        }

        if (select) {
            select.replaceChildren();

            const placeholder = document.createElement("option");
            placeholder.value = "";
            placeholder.textContent = "Select train";
            select.appendChild(placeholder);

            trains.forEach(train => {
                const option = document.createElement("option");
                option.value = train.id;
                option.textContent = `${train.number} - ${train.name}`;
                select.appendChild(option);
            });

            select.addEventListener("change", () => {
                populateStationOptions(select.value);

                showMessage("availabilityMessage", "");

                const fare = document.getElementById("farePreview");
                if (fare) fare.textContent = "";
            });

            select.dispatchEvent(new Event("change", {
                bubbles: true
            }));
        }

    } catch (error) {
        showMessage("trainMessage", error.message);
    }
}

/* AVAILABILITY */

async function checkAvailability(event) {
    event.preventDefault();

    const form = event.currentTarget;
    const button = document.getElementById("availabilityButton");

    const train = document.getElementById("train");
    const source = document.getElementById("sourceStation");
    const destination = document.getElementById("destinationStation");
    const date = document.getElementById("travelDate");
    const quantity = document.getElementById("quantity");
    const farePreview = document.getElementById("farePreview");

    if (!train || !source || !destination || !date || !quantity) return;

    if (!form.checkValidity()) {
        form.reportValidity();
        updateFormButton(form, button);
        return;
    }

    if (source.value === destination.value) {
        showMessage(
            "availabilityMessage",
            "Source and destination cannot be the same."
        );
        updateFormButton(form, button);
        return;
    }

    const params = new URLSearchParams({
        train_id: train.value,
        date: date.value,
        quantity_kg: quantity.value,
        source_station: source.value,
        destination_station: destination.value
    });

    try {
        if (button) button.disabled = true;
        if (farePreview) farePreview.textContent = "";

        const data = await apiRequest(`${API}/availability?${params}`);

        showMessage(
            "availabilityMessage",
            data.message || "Availability checked.",
            data.available === true
        );

        if (farePreview && data.fare !== undefined) {
            farePreview.textContent =
                `Estimated fare: ₹${Number(data.fare).toFixed(2)}`;
        }

    } catch (error) {
        showMessage("availabilityMessage", error.message);

    } finally {
        updateFormButton(form, button);
    }
}

/* BOOKING */

async function submitBooking(event) {
    event.preventDefault();

    const form = event.currentTarget;
    const button = document.getElementById("bookingButton");

    if (!form.checkValidity()) {
        form.reportValidity();
        updateFormButton(form, button);
        return;
    }

    const loggedIn = await checkLogin();

    if (!loggedIn) {
        showMessage(
            "bookingMessage",
            "Please log in before making a reservation."
        );

        if (window.RailAuth) {
            window.RailAuth.open("login", "Please log in to reserve.");
        }

        updateFormButton(form, button);
        return;
    }

    try {
        if (button) button.disabled = true;

        showMessage("bookingMessage", "");

        const result = document.getElementById("bookingResult");
        if (result) result.textContent = "";

        /* Availability check first (it also prepares the capacity record). */
        const els = form.elements;

        const check = new URLSearchParams({
            train_id: els.train_id.value,
            date: els.travel_date.value,
            quantity_kg: els.quantity_kg.value,
            source_station: els.source_station.value,
            destination_station: els.destination_station.value
        });

        const availability = await apiRequest(`${API}/availability?${check}`);

        if (availability.available !== true) {
            throw new Error(
                availability.message || "Capacity is not available."
            );
        }

        const data = await apiRequest(`${API}/book`, {
            method: "POST",
            headers: {
                "Content-Type": "application/x-www-form-urlencoded"
            },
            body: formDataToUrlEncoded(form)
        });

        if (data.booking_id !== undefined && data.booking_id !== null) {
            const message =
                `Booking confirmed! Booking ID: ${data.booking_id}. ` +
                `Fare: ₹${Number(data.total_fare).toFixed(2)}. ` +
                `You can pay from the Booking Status page.`;

            showMessage("bookingMessage", message, true);

            if (result) {
                result.textContent = message;
            }

            form.reset();
            populateStationOptions("");

        } else {
            showMessage(
                "bookingMessage",
                "The server did not return a booking ID. Please check the booking status."
            );
        }

    } catch (error) {
        showMessage("bookingMessage", error.message);

    } finally {
        updateFormButton(form, button);
    }
}

/* EVENT SETUP */

document.addEventListener("DOMContentLoaded", () => {
    const availabilityForm = document.getElementById("availabilityForm");
    const bookingForm = document.getElementById("bookingForm");

    if (availabilityForm) {
        availabilityForm.addEventListener("submit", checkAvailability);
        setupFormButton("availabilityForm", "availabilityButton");
    }

    if (bookingForm) {
        bookingForm.addEventListener("submit", submitBooking);
        setupFormButton("bookingForm", "bookingButton");
    }

    loadCommodities();
    loadTrains();
});