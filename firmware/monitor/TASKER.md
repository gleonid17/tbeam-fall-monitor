# SMS alert on the Pixel 7 with Tasker (demo setup)

The board runs the Wi-Fi network `FallMonitor` (password `fall12345`). Tasker on the phone asks the board every few seconds whether there is an alert, and sends an SMS when there is.

## Endpoint
`GET http://192.168.4.1/alert?fmt=txt`
- No alert: empty body (or `NONE`).
- Alert: one line, `ALARM|<text>` for an alert that has already been sent to the phone, or `SMS|<text>` when the board wants a message to the contact. Each alert is returned once.

## Tasker profile
1. Join the `FallMonitor` Wi-Fi on the phone. Accept "stay connected" if Android warns that it has no internet.
2. Task `Poll`:
   - HTTP Request: GET, URL above, timeout 5 s. Output goes to `%http_data`.
   - If `%http_data` matches `SMS|*`: Variable Split `%http_data` at `|`, then Send SMS to the contact with `%http_data2`.
   - If `%http_data` matches `ALARM|*`: Notify / Beep with the text.
3. Profile: Time, every 5 seconds, or a loop (Wait 5 s, Perform Task `Poll`) started when the Wi-Fi SSID is `FallMonitor`.

## Things that go wrong
- Android drops Wi-Fi without internet. Switch off "Switch to mobile data automatically" for that network, and keep mobile data on for the SMS.
- Tasker needs permission for SMS and unrestricted battery use.
- `ap_always_on` is true in the demo config so the phone can always poll. In the field the board uses BLE and an app (described in the report; not built).
- Test first with a browser on the phone: open the URL, then trigger a test alert from the web page.
