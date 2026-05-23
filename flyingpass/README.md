# FlyingPass

Responsive flight booking web app with a C backend and a HTML/CSS/JavaScript frontend.

## Run

Option 1, easiest on Windows:

```bat
open_flyingpass.bat
```

Option 2, manual:

```bat
build.bat
flyingpass.exe
```

Open `http://localhost:8080`.

In PowerShell, do not type the URL alone. Use:

```powershell
Start-Process "http://localhost:8080"
```

## What it includes

- Register and login using email or mobile number.
- No seeded/fake login accounts; users are created from the register page and stored in `data/users.db`.
- Dashboard-style home page plus separate login, register, booking, and destinations pages.
- Destination search across Indian cities, tourist places, major global airports, and a country-level airport directory.
- Booking flow with local confirmation, payment, reminder, gate-update and cancellation notifications.
- Destination recommendations for famous places with images on the home page.
- Responsive layout for laptops and mobile browsers.

This is a local project prototype. Passwords are hashed before saving, but production systems should use stronger password hashing, HTTPS, verified payment gateways, OTP/email verification, and a real database.
