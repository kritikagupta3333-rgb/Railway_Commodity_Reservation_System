"use strict";

(function () {
    const API = "/api";
    let user = null;
    let overlay = null;
    let slot = null;

    /* ---------- icons ---------- */
    const ICONS = {
        user: '<circle cx="12" cy="8" r="4"/><path d="M4 21c0-4 4-6 8-6s8 2 8 6"/>',
        mail: '<rect x="3" y="5" width="18" height="14" rx="2"/><path d="M3 7l9 6 9-6"/>',
        lock: '<rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V8a4 4 0 018 0v3"/>',
        phone: '<path d="M5 4h4l2 5-2.5 1.5a11 11 0 005 5L15 13l5 2v4a2 2 0 01-2 2A16 16 0 013 6a2 2 0 012-2z"/>',
        eye: '<path d="M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/>'
    };

    function svg(name) {
        return '<svg viewBox="0 0 24 24" width="20" height="20" fill="none" ' +
               'stroke="currentColor" stroke-width="2" stroke-linecap="round" ' +
               'stroke-linejoin="round" aria-hidden="true">' + ICONS[name] + '</svg>';
    }

    function field(id, name, type, placeholder, icon, extra) {
        const toggle = type === "password"
            ? '<button type="button" class="toggle" data-toggle="' + id +
              '" aria-label="Show or hide password">' + svg("eye") + '</button>'
            : "";

        return '<div class="field"><span class="icon">' + svg(icon) + '</span>' +
               '<input id="' + id + '" name="' + name + '" type="' + type +
               '" placeholder="' + placeholder + '" ' + (extra || "") + ' required>' +
               toggle + '</div>';
    }

    /* ---------- popup contents ---------- */
    const views = {
        login: function () {
            return '<h2 class="modal-title">Login</h2>' +
                '<form id="authForm" data-action="login">' +
                field("fEmail", "email", "email", "Email address", "mail", 'autocomplete="email"') +
                field("fPass", "password", "password", "Password", "lock", 'autocomplete="current-password"') +
                '<div class="modal-actions">' +
                '<button type="button" class="link-btn" data-view="forgot">Forgot Password?</button>' +
                '<button type="submit" class="btn-pill">Login</button>' +
                '</div></form>' +
                '<div id="modalMsg" class="message" aria-live="polite"></div>' +
                '<p class="modal-foot">Don\'t have an account? ' +
                '<button type="button" class="link-btn" data-view="register">Create one</button></p>';
        },

        register: function () {
            return '<h2 class="modal-title">Create Account</h2>' +
                '<form id="authForm" data-action="register">' +
                field("fName", "name", "text", "Full name", "user", 'autocomplete="name" minlength="2"') +
                field("fEmail", "email", "email", "Email address", "mail", 'autocomplete="email"') +
                field("fPhone", "phone", "tel", "Phone number", "phone", 'autocomplete="tel" pattern="[0-9+ ]{7,15}" title="7 to 15 digits"') +
                field("fPass", "password", "password", "Password (min 6 characters)", "lock", 'autocomplete="new-password" minlength="6"') +
                field("fConfirm", "confirm", "password", "Confirm password", "lock", 'autocomplete="new-password" minlength="6"') +
                '<button type="submit" class="btn-pill full">Register</button></form>' +
                '<div id="modalMsg" class="message" aria-live="polite"></div>' +
                '<p class="modal-foot">Already have an account? ' +
                '<button type="button" class="link-btn" data-view="login">Login</button></p>';
        },

        forgot: function () {
            return '<h2 class="modal-title">Reset Password</h2>' +
                '<p class="lead">Enter your email and the phone number you registered with.</p>' +
                '<form id="authForm" data-action="forgot">' +
                field("fEmail", "email", "email", "Email address", "mail", 'autocomplete="email"') +
                field("fPhone", "phone", "tel", "Registered phone number", "phone", 'pattern="[0-9+ ]{7,15}" title="7 to 15 digits"') +
                field("fPass", "new_password", "password", "New password", "lock", 'autocomplete="new-password" minlength="6"') +
                field("fConfirm", "confirm", "password", "Confirm new password", "lock", 'autocomplete="new-password" minlength="6"') +
                '<button type="submit" class="btn-pill full">Reset Password</button></form>' +
                '<div id="modalMsg" class="message" aria-live="polite"></div>' +
                '<p class="modal-foot"><button type="button" class="link-btn" data-view="login">Back to login</button></p>';
        },

        change: function () {
            return '<h2 class="modal-title">Change Password</h2>' +
                '<form id="authForm" data-action="change">' +
                field("fCurrent", "current_password", "password", "Current password", "lock", 'autocomplete="current-password"') +
                field("fPass", "new_password", "password", "New password", "lock", 'autocomplete="new-password" minlength="6"') +
                field("fConfirm", "confirm", "password", "Confirm new password", "lock", 'autocomplete="new-password" minlength="6"') +
                '<button type="submit" class="btn-pill full">Update Password</button></form>' +
                '<div id="modalMsg" class="message" aria-live="polite"></div>';
        },

        delete: function () {
            return '<h2 class="modal-title">Delete Account</h2>' +
                '<p class="lead">This permanently removes your account, reservations and payment records. ' +
                'Capacity held by upcoming bookings is released. This cannot be undone.</p>' +
                '<form id="authForm" data-action="delete">' +
                field("fPass", "password", "password", "Enter your password to confirm", "lock", 'autocomplete="current-password"') +
                '<button type="submit" class="btn-pill danger full">Delete My Account</button></form>' +
                '<div id="modalMsg" class="message" aria-live="polite"></div>';
        }
    };

    const ENDPOINTS = {
        login: "/login",
        register: "/register",
        forgot: "/forgot-password",
        change: "/change-password",
        delete: "/delete-account"
    };

    /* ---------- network ---------- */
    async function post(path, data) {
        const response = await fetch(API + path, {
            method: "POST",
            credentials: "same-origin",
            headers: { "Content-Type": "application/x-www-form-urlencoded" },
            body: new URLSearchParams(data).toString()
        });

        const json = await response.json().catch(function () {
            return { success: false, message: "Unexpected server response." };
        });

        if (!response.ok || json.success === false) {
            throw new Error(json.message || "Request failed.");
        }

        return json;
    }

    /* ---------- popup ---------- */
    function setMsg(text, type) {
        const box = document.getElementById("modalMsg");
        if (!box) return;

        box.textContent = text || "";
        box.className = "message " + (type || "error");
    }

    function ensureOverlay() {
        if (overlay) return;

        overlay = document.createElement("div");
        overlay.className = "modal-overlay";
        overlay.hidden = true;
        overlay.innerHTML =
            '<div class="modal-card" role="dialog" aria-modal="true">' +
            '<button type="button" class="modal-close" aria-label="Close">&times;</button>' +
            '<div id="modalBody"></div></div>';

        document.body.appendChild(overlay);

        overlay.addEventListener("mousedown", function (event) {
            if (event.target === overlay) closeModal();
        });

        overlay.querySelector(".modal-close").addEventListener("click", closeModal);
        overlay.addEventListener("submit", onSubmit);

        overlay.addEventListener("click", function (event) {
            const viewBtn = event.target.closest("[data-view]");

            if (viewBtn) {
                render(viewBtn.dataset.view);
                return;
            }

            const toggle = event.target.closest("[data-toggle]");

            if (toggle) {
                const input = document.getElementById(toggle.dataset.toggle);
                if (input) {
                    input.type = input.type === "password" ? "text" : "password";
                }
            }
        });

        document.addEventListener("keydown", function (event) {
            if (event.key === "Escape" && !overlay.hidden) closeModal();
        });
    }

    function render(view, note) {
        ensureOverlay();

        document.getElementById("modalBody").innerHTML = views[view]();
        overlay.hidden = false;

        if (note) setMsg(note, "info");

        const first = overlay.querySelector("input");
        if (first) setTimeout(function () { first.focus(); }, 50);
    }

    function openModal(view, note) {
        render(view || "login", note);
    }

    function closeModal() {
        if (overlay) overlay.hidden = true;
    }

    async function onSubmit(event) {
        event.preventDefault();

        const form = event.target;
        const action = form.dataset.action;
        const button = form.querySelector("button[type=submit]");
        const data = new FormData(form);

        const password = data.get("password") || data.get("new_password");

        if (data.has("confirm")) {
            if (data.get("confirm") !== password) {
                setMsg("Passwords do not match.", "error");
                return;
            }

            data.delete("confirm");
        }

        try {
            button.disabled = true;
            setMsg("");

            const result = await post(ENDPOINTS[action], data);

            if (action === "login") {
                closeModal();
                window.location.reload();
            }
            else if (action === "register") {
                render("login", "Account created. Please log in.");
            }
            else if (action === "forgot") {
                render("login", result.message);
            }
            else if (action === "change") {
                form.reset();
                setMsg(result.message, "success");
                setTimeout(closeModal, 1600);
            }
            else if (action === "delete") {
                window.location.href = "/";
            }

        } catch (error) {
            setMsg(error.message, "error");
        } finally {
            button.disabled = false;
        }
    }

    /* ---------- header account area ---------- */
    function el(tag, className, text) {
        const node = document.createElement(tag);
        if (className) node.className = className;
        if (text) node.textContent = text;
        return node;
    }

    function renderSlot() {
        if (!slot) return;

        slot.replaceChildren();

        document.querySelectorAll("[data-guest-only]").forEach(function (n) {
            n.hidden = !!user;
        });

        document.querySelectorAll("[data-user-only]").forEach(function (n) {
            n.hidden = !user;
        });

        if (!user) {
            const login = el("button", "auth-btn", "Login");
            login.type = "button";
            login.addEventListener("click", function () { openModal("login"); });

            const signup = el("button", "auth-btn ghost", "Sign up");
            signup.type = "button";
            signup.addEventListener("click", function () { openModal("register"); });

            slot.append(login, signup);
            return;
        }

        const wrap = el("div", "user-wrap");
        const chip = el("button", "user-chip", "Hi, " + user.name + " ▾");
        chip.type = "button";

        const menu = el("div", "user-menu");
        menu.hidden = true;

        const reservations = el("a", "", "My Reservations");
        reservations.href = "/status";

        const change = el("button", "", "Change Password");
        change.type = "button";
        change.addEventListener("click", function () {
            menu.hidden = true;
            openModal("change");
        });

        const remove = el("button", "danger-item", "Delete Account");
        remove.type = "button";
        remove.addEventListener("click", function () {
            menu.hidden = true;
            openModal("delete");
        });

        const logout = el("button", "", "Logout");
        logout.type = "button";
        logout.addEventListener("click", async function () {
            try { await post("/logout", {}); } catch (e) { /* ignore */ }
            window.location.href = "/";
        });

        menu.append(reservations, change, remove, logout);
        wrap.append(chip, menu);
        slot.appendChild(wrap);

        chip.addEventListener("click", function (event) {
            event.stopPropagation();
            menu.hidden = !menu.hidden;
        });

        document.addEventListener("click", function () { menu.hidden = true; });
    }

    async function refreshSession() {
        try {
            const response = await fetch(API + "/me", { credentials: "same-origin" });
            const json = await response.json();
            user = response.ok && json.success ? json.user : null;
        } catch (e) {
            user = null;
        }

        renderSlot();
    }

    /* ---------- page helpers ---------- */
    function setMinTravelDate() {
        const input = document.getElementById("travelDate");
        if (!input) return;

        const d = new Date();
        d.setDate(d.getDate() + 1);

        const p = function (n) { return String(n).padStart(2, "0"); };

        input.min = d.getFullYear() + "-" + p(d.getMonth() + 1) + "-" + p(d.getDate());
    }

    document.addEventListener("click", function (event) {
        const trigger = event.target.closest("[data-open-auth]");

        if (trigger) {
            event.preventDefault();
            openModal(trigger.dataset.openAuth);
        }
    });

    document.addEventListener("DOMContentLoaded", async function () {
        const header = document.querySelector("header");

        if (header) {
            slot = document.createElement("div");
            slot.id = "authSlot";
            header.appendChild(slot);
        }

        setMinTravelDate();
        await refreshSession();

        const gated = ["/booking", "/status"];

        if (!user && gated.indexOf(window.location.pathname) !== -1) {
            openModal("login", "Please log in to continue.");
        }
    });

    window.RailAuth = {
        open: openModal,
        close: closeModal
    };
})();