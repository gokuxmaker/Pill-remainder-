# Pill Reminder for XIAO ESP32-C3 Round Display

This project provides a pill reminder workflow for the **Seeed Studio XIAO ESP32-C3 + Round Display**:

1. On boot, the board connects to home Wi-Fi and gets an IP address.
2. Open that IP in a browser to configure pills.
3. Add pills with **name + time** using the **+** button.
4. Press **Configure** to send data to the ESP32.
5. When a pill is due, the display shows a reminder like:
   - `You have a Vitamin D pill to take at 10:00`
6. Once due time is reached, the screen color switches to **red**.
7. When the user touches the screen, the reminder is marked as taken,
   **Good job!** is displayed briefly, then the app moves to the next reminder.

## File

- `pill_reminder_xiao_c3.ino`: main firmware sketch.

## Setup

1. Install board support for **XIAO ESP32-C3** in Arduino IDE.
2. Install libraries:
   - `ArduinoJson`
3. Update Wi-Fi credentials in `pill_reminder_xiao_c3.ino`:
   - `WIFI_SSID`
   - `WIFI_PASS`
4. (Optional) set timezone string in `TZ_INFO`.
5. Upload the sketch.

## Important hardware integration note

The reminder logic, Wi-Fi, and HTTP configuration interface are complete.
To match your exact round-display hardware library, replace these abstraction functions with the display/touch library calls used in your environment:

- `setScreenColor(...)`
- `drawCenteredText(...)`
- `wasScreenTouched(...)`

Those functions are grouped together near the top of the sketch with TODO markers.
