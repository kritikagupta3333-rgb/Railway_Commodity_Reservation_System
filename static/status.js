"use strict";

(function () {
    const API = "/api";

    function $(id) {
        return document.getElementById(id);
    }

    async function call(path, options) {
        const response = await fetch(API + path, Object.assign(
            { credentials: "same-origin" }, options || {}
        ));

        const data = await response.json().catch(function () {
            return { success: false, message: "Unexpected server response." };
        });

        if (response.status === 401 && window.RailAuth) {
            window.RailAuth.open("login", "Please log in to continue.");
        }

        if (!response.ok || data.success === false) {
            throw new Error(data.message || "Request failed.");
        }

        return data;
    }

    function postForm(path, fields) {
        return call(path, {
            method: "POST",
            headers: { "Content-Type": "application/x-www-form-urlencoded" },
            body: new URLSearchParams(fields).toString()
        });
    }

    function money(value) {
        return "₹" + Number(value).toFixed(2);
    }

    function formatDate(value) {
        const parts = String(value).split("-");
        return parts.length === 3 ? parts[2] + "-" + parts[1] + "-" + parts[0] : value;
    }

    function msg(id, text, type) {
        const box = $(id);
        if (!box) return;

        box.textContent = text || "";
        box.className = "message " + (type || "error");
    }

    function node(tag, className, text) {
        const n = document.createElement(tag);
        if (className) n.className = className;
        if (text !== undefined) n.textContent = text;
        return n;
    }

    function badge(text) {
        const kinds = {
            Confirmed: "ok", Paid: "ok",
            Cancelled: "bad",
            Refunded: "warn", Unpaid: "warn"
        };

        return node("span", "badge " + (kinds[text] || ""), text);
    }

    function button(text, className, handler) {
        const b = node("button", className, text);
        b.type = "button";
        b.addEventListener("click", handler);
        return b;
    }

    function lineBreak() {
        return document.createElement("br");
    }

    /* ---------- popup ---------- */
    function dialog(title, body) {
        const overlay = node("div", "modal-overlay");
        const card = node("div", "modal-card");
        const close = node("button", "modal-close", "×");
        close.type = "button";

        card.append(close, node("h2", "modal-title small", title), body);
        overlay.appendChild(card);
        document.body.appendChild(overlay);

        function closeFn() {
            overlay.remove();
        }

        close.addEventListener("click", closeFn);
        overlay.addEventListener("mousedown", function (e) {
            if (e.target === overlay) closeFn();
        });

        return closeFn;
    }

    /* ---------- payment ---------- */
    function openPayment(booking) {
        const body = node("div");
        let closeFn = function () {};

        body.appendChild(node("p", "lead",
            "Booking #" + booking.booking_id +
            " — amount payable: " + money(booking.total_fare)));

        const group = node("div");
        group.style.cssText =
            "display:flex;flex-direction:column;gap:10px;margin-bottom:16px";

        [["UPI", "UPI"], ["Card", "Credit / Debit Card"],
         ["NetBanking", "Net Banking"]].forEach(function (item, i) {
            const row = node("label", "radio-row");
            const radio = document.createElement("input");

            radio.type = "radio";
            radio.name = "method";
            radio.value = item[0];
            radio.checked = i === 0;

            row.append(radio, document.createTextNode(item[1]));
            group.appendChild(row);
        });

        const message = node("div", "message");

        const pay = button("Pay " + money(booking.total_fare), "btn-pill full",
            async function () {
                const method = group.querySelector("input:checked").value;

                try {
                    pay.disabled = true;

                    const result = await postForm("/pay", {
                        booking_id: booking.booking_id,
                        method: method
                    });

                    body.replaceChildren();

                    const receipt = node("div", "receipt");
                    receipt.append(
                        node("strong", "", "Payment successful"), lineBreak(),
                        document.createTextNode("Receipt No: " + result.receipt), lineBreak(),
                        document.createTextNode("Booking ID: " + booking.booking_id), lineBreak(),
                        document.createTextNode("Amount: " + money(result.amount)), lineBreak(),
                        document.createTextNode("Method: " + result.method)
                    );

                    const done = button("Done", "btn-pill full", function () {
                        closeFn();
                        refresh();
                    });
                    done.style.marginTop = "16px";

                    body.append(receipt, done);

                } catch (error) {
                    message.textContent = error.message;
                    message.className = "message error";
                    pay.disabled = false;
                }
            });

        body.append(group, pay, message);
        closeFn = dialog("Payment", body);
    }

    /* ---------- cancellation ---------- */
    function openCancel(booking) {
        const body = node("div");
        let closeFn = function () {};

        body.appendChild(node("p", "lead",
            "Cancel booking #" + booking.booking_id +
            "? If it has been paid, a 10% cancellation fee is deducted from the refund."));

        const message = node("div", "message");
        const actions = node("div", "modal-actions");

        const keep = button("Keep booking", "link-btn", function () {
            closeFn();
        });

        const confirmBtn = button("Yes, cancel", "btn-pill danger",
            async function () {
                try {
                    confirmBtn.disabled = true;

                    const result = await postForm("/cancel", {
                        booking_id: booking.booking_id
                    });

                    body.replaceChildren();

                    const receipt = node("div", "receipt");
                    receipt.append(
                        node("strong", "", "Booking cancelled"), lineBreak(),
                        document.createTextNode("Refund: " + money(result.refund_amount)), lineBreak(),
                        document.createTextNode("Cancellation fee: " + money(result.cancellation_fee))
                    );

                    const done = button("Done", "btn-pill full", function () {
                        closeFn();
                        refresh();
                    });
                    done.style.marginTop = "16px";

                    body.append(receipt, done);

                } catch (error) {
                    message.textContent = error.message;
                    message.className = "message error";
                    confirmBtn.disabled = false;
                }
            });

        actions.append(keep, confirmBtn);
        body.append(actions, message);
        closeFn = dialog("Cancel Booking", body);
    }

    /* ---------- table ---------- */
    function renderTable(container, bookings) {
        container.replaceChildren();

        if (!bookings.length) {
            container.appendChild(node("p", "", "No reservations yet."));
            return;
        }

        const wrap = node("div", "table-wrap");
        const table = document.createElement("table");
        const head = table.createTHead().insertRow();

        ["ID", "Commodity", "Train", "Route", "Date", "Qty",
         "Fare", "Status", "Payment", "Actions"].forEach(function (h) {
            head.appendChild(node("th", "", h));
        });

        const tbody = table.createTBody();

        bookings.forEach(function (b) {
            const row = tbody.insertRow();

            [b.booking_id, b.commodity, b.train,
             b.source + " → " + b.destination,
             formatDate(b.travel_date), b.quantity_kg + " kg",
             money(b.total_fare)].forEach(function (value) {
                row.insertCell().textContent = value;
            });

            row.insertCell().appendChild(badge(b.booking_status));
            row.insertCell().appendChild(badge(b.payment_status));

            const actions = row.insertCell();

            if (b.booking_status === "Confirmed") {
                if (b.payment_status === "Unpaid") {
                    actions.appendChild(button("Pay", "btn-sm", function () {
                        openPayment(b);
                    }));
                }

                actions.appendChild(button("Cancel", "btn-sm btn-danger", function () {
                    openCancel(b);
                }));
            }
            else {
                actions.textContent = "—";
            }
        });

        wrap.appendChild(table);
        container.appendChild(wrap);
    }

    /* ---------- loading ---------- */
    async function loadMine() {
        try {
            const data = await call("/mybookings");
            msg("mineMessage", "");
            renderTable($("mineTable"), data.bookings || []);
        } catch (error) {
            $("mineTable").replaceChildren();
            msg("mineMessage", error.message);
        }
    }

    function refresh() {
        $("lookupResult").replaceChildren();
        msg("lookupMessage", "");
        loadMine();
    }

    async function lookup(event) {
        event.preventDefault();

        const id = $("bookingId").value.trim();

        try {
            const data = await call("/status?" + new URLSearchParams({ id: id }));

            if (!data.found) {
                $("lookupResult").replaceChildren();
                msg("lookupMessage", data.message || "Booking ID not found.");
                return;
            }

            msg("lookupMessage", "");
            renderTable($("lookupResult"), [data.booking]);

        } catch (error) {
            $("lookupResult").replaceChildren();
            msg("lookupMessage", error.message);
        }
    }

    document.addEventListener("DOMContentLoaded", function () {
        const form = $("lookupForm");
        if (form) form.addEventListener("submit", lookup);

        loadMine();
    });
})();