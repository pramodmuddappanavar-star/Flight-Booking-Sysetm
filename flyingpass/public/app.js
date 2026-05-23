const state = {
  token: localStorage.getItem("fpToken") || "",
  user: JSON.parse(localStorage.getItem("fpUser") || "null")
};

const $ = (id) => document.getElementById(id);
const page = document.body.dataset.page || "home";

function toast(message) {
  const el = $("toast");
  if (!el) return;
  el.textContent = message;
  el.classList.add("show");
  setTimeout(() => el.classList.remove("show"), 3200);
}

async function api(path, body, auth = false) {
  const res = await fetch(path, {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      ...(auth && state.token ? { Authorization: `Bearer ${state.token}` } : {})
    },
    body: JSON.stringify(body)
  });
  let data;
  try {
    data = await res.json();
  } catch {
    throw new Error("Server response was not valid JSON. Please restart FlyingPass and try again.");
  }
  if (!data.ok) throw new Error(data.message || "Request failed");
  return data;
}

function destinationLabel(d) {
  return `${d.name} (${d.code}) - ${d.country}`;
}

function allAirportOptions() {
  const curated = DESTINATIONS.map((d) => ({
    name: d.name,
    country: d.country,
    code: d.code,
    airport: d.type
  }));
  return [...curated, ...COUNTRY_AIRPORTS];
}

function populateDestinationList() {
  const list = $("destinationList");
  if (!list) return;
  list.innerHTML = "";
  allAirportOptions().forEach((d) => {
    const option = document.createElement("option");
    option.value = `${d.name} (${d.code}) - ${d.country}`;
    list.appendChild(option);
  });
}

function renderCards() {
  const input = $("filterInput");
  const cards = $("cards");
  if (!input || !cards) return;
  const q = input.value.trim().toLowerCase();
  const filtered = DESTINATIONS.filter((d) =>
    [d.name, d.country, d.code, d.type, d.theme].join(" ").toLowerCase().includes(q)
  ).slice(0, 48);
  cards.innerHTML = filtered.map((d) => `
    <article class="card">
      <div class="card-top">
        <span>${d.code}</span>
        <small>${d.type}</small>
      </div>
      <h3>${d.name}</h3>
      <p>${d.country}</p>
      <div class="chips">${d.theme.split(" ").slice(0, 3).map((t) => `<em>${t}</em>`).join("")}</div>
      <strong>${d.tip}</strong>
    </article>
  `).join("");
}

function renderRecommendations() {
  const box = $("recommendations");
  if (!box) return;
  box.innerHTML = FAMOUS_PLACES.map((place) => `
    <a class="recommendation" href="destinations.html?search=${encodeURIComponent(place.name)}">
      <img src="${place.image}" alt="${place.name}">
      <span>
        <strong>${place.name}</strong>
        <small>${place.country} - ${place.reason}</small>
      </span>
    </a>
  `).join("");
}

function renderAirportDirectory() {
  const input = $("airportFilterInput");
  const box = $("airportDirectory");
  if (!input || !box) return;
  const params = new URLSearchParams(location.search);
  if (params.has("search") && !input.value) input.value = params.get("search");
  const q = input.value.trim().toLowerCase();
  const filtered = COUNTRY_AIRPORTS.filter((d) =>
    [d.country, d.name, d.code, d.airport].join(" ").toLowerCase().includes(q)
  ).slice(0, 120);
  box.innerHTML = filtered.map((d) => `
    <article class="directory-item">
      <strong>${d.country}</strong>
      <span>${d.name}</span>
      <small>${d.airport} (${d.code})</small>
    </article>
  `).join("");
}

function calculateFare() {
  if (!$("fromInput") || !$("toInput") || !$("passengerInput") || !$("fareText")) return 0;
  const from = $("fromInput").value;
  const to = $("toInput").value;
  const passengers = Number($("passengerInput").value || 1);
  if (!from || !to || from === to) {
    $("fareText").textContent = "Estimated fare: choose route";
    return 0;
  }
  const international = !to.includes("India") || !from.includes("India");
  const base = international ? 18500 : 4200;
  const codeMix = (from + to).split("").reduce((sum, ch) => sum + ch.charCodeAt(0), 0);
  const fare = (base + (codeMix % 9000)) * passengers;
  $("fareText").textContent = `Estimated fare: INR ${fare.toLocaleString("en-IN")} for ${passengers}`;
  return fare;
}

function updatePaymentFields() {
  const method = $("paymentMethod");
  const detail = $("paymentDetail");
  const label = $("paymentDetailLabel");
  if (!method || !detail || !label) return;
  if (method.value === "Net Banking") {
    label.childNodes[0].textContent = "Bank name ";
    detail.placeholder = "State Bank of India, HDFC, ICICI";
  } else {
    label.childNodes[0].textContent = "UPI ID ";
    detail.placeholder = "name@upi";
  }
}

function updateSession() {
  const logout = $("logoutBtn");
  if (logout) logout.classList.toggle("hidden", !state.token);
  const sessionText = $("sessionText");
  if (sessionText) {
    sessionText.textContent = state.user
      ? `Logged in as ${state.user.name} (${state.user.contact})`
      : "Register first; no demo accounts are preloaded.";
  }
  if (state.token) loadNotifications();
  else renderLoggedOutNotifications();
}

function renderLoggedOutNotifications() {
  const box = $("notifications");
  if (box) box.innerHTML = `<p class="muted">Login to see customer notifications.</p>`;
}

function notificationMeta(kind) {
  const map = {
    confirmation: ["Confirmed", "Your account or flight update is complete."],
    payment: ["Payment", "Payment or fare status changed."],
    cancellation: ["Cancellation", "Cancellation or refund status changed."],
    reminder: ["Reminder", "Upcoming trip reminder."],
    gate: ["Gate", "Airport gate or timing alert."],
    offer: ["Offer", "Recommended travel idea."]
  };
  return map[kind] || [kind, "FlyingPass update"];
}

async function loadNotifications() {
  const box = $("notifications");
  if (!box) return;
  if (!state.token) return renderLoggedOutNotifications();
  const res = await fetch("/api/notifications", {
    headers: { Authorization: `Bearer ${state.token}` }
  });
  const data = await res.json();
  if (!data.ok || data.items.length === 0) {
    box.innerHTML = `<p class="muted">No notifications yet.</p>`;
    return;
  }
  box.innerHTML = data.items.slice(-10).reverse().map((item) => {
    const [title, description] = notificationMeta(item.kind);
    return `
      <div class="notice ${item.kind}">
        <span>${title}</span>
        <p>${item.message}</p>
        <small>${description}</small>
      </div>
    `;
  }).join("");
}

function formPayload(form) {
  return Object.fromEntries(new FormData(form).entries());
}

function bindAuth() {
  const register = $("registerForm");
  if (register) {
    register.addEventListener("submit", async (event) => {
      event.preventDefault();
      try {
        const payload = formPayload(event.currentTarget);
        payload.contact = payload.contact.trim();
        const data = await api("/api/register", payload);
        toast(data.message);
        event.currentTarget.reset();
        setTimeout(() => location.href = "login.html", 700);
      } catch (err) {
        toast(err.message);
      }
    });
  }

  const login = $("loginForm");
  if (login) {
    login.addEventListener("submit", async (event) => {
      event.preventDefault();
      try {
        const payload = formPayload(event.currentTarget);
        payload.contact = payload.contact.trim();
        const data = await api("/api/login", payload);
        state.token = data.token;
        state.user = data.user;
        localStorage.setItem("fpToken", state.token);
        localStorage.setItem("fpUser", JSON.stringify(state.user));
        toast("Login successful.");
        updateSession();
        setTimeout(() => location.href = "booking.html", 700);
      } catch (err) {
        toast(err.message);
      }
    });
  }

  const logout = $("logoutBtn");
  if (logout) {
    logout.addEventListener("click", () => {
      state.token = "";
      state.user = null;
      localStorage.removeItem("fpToken");
      localStorage.removeItem("fpUser");
      updateSession();
      toast("Logged out.");
    });
  }
}

function bindBooking() {
  ["fromInput", "toInput", "passengerInput"].forEach((id) => {
    const el = $(id);
    if (el) el.addEventListener("input", calculateFare);
  });

  const paymentMethod = $("paymentMethod");
  if (paymentMethod) paymentMethod.addEventListener("change", updatePaymentFields);

  const book = $("bookBtn");
  if (book) {
    book.addEventListener("click", async () => {
      if (!state.token) return toast("Please login before booking.");
      const fare = calculateFare();
      const paymentDetail = $("paymentDetail") ? $("paymentDetail").value.trim() : "";
      if (!paymentDetail) return toast("Please enter your UPI ID or bank name.");
      const payload = {
        from: $("fromInput").value,
        to: $("toInput").value,
        date: $("dateInput").value,
        passengers: $("passengerInput").value,
        fare: String(fare),
        paymentMethod: $("paymentMethod") ? $("paymentMethod").value : "UPI",
        paymentDetail
      };
      try {
        const data = await api("/api/book", payload, true);
        toast(data.message);
        loadNotifications();
      } catch (err) {
        toast(err.message);
      }
    });
  }

  const cancel = $("cancelBtn");
  if (cancel) {
    cancel.addEventListener("click", async () => {
      if (!state.token) return toast("Please login before cancellation.");
      const bookingId = prompt("Enter booking id or reference number");
      if (!bookingId) return;
      try {
        const data = await api("/api/cancel", { bookingId }, true);
        toast(data.message);
        loadNotifications();
      } catch (err) {
        toast(err.message);
      }
    });
  }
}

function bindNotifications() {
  const refresh = $("refreshNotificationsBtn");
  if (refresh) refresh.addEventListener("click", loadNotifications);

  const sample = $("sampleAlertBtn");
  if (sample) {
    sample.addEventListener("click", async () => {
      if (!state.token) return toast("Login to preview customer alerts.");
      try {
        const data = await api("/api/sample-alerts", {}, true);
        toast(data.message);
        loadNotifications();
      } catch (err) {
        toast(err.message);
      }
    });
  }
}

function initSearchFromQuery() {
  const params = new URLSearchParams(location.search);
  if (page === "destinations" && params.has("search")) {
    const filter = $("filterInput");
    if (filter) filter.value = params.get("search");
  }
}

bindAuth();
bindBooking();
bindNotifications();
initSearchFromQuery();
populateDestinationList();
renderCards();
renderRecommendations();
renderAirportDirectory();
calculateFare();
updatePaymentFields();
updateSession();

const filter = $("filterInput");
if (filter) filter.addEventListener("input", renderCards);

const airportFilter = $("airportFilterInput");
if (airportFilter) airportFilter.addEventListener("input", renderAirportDirectory);
