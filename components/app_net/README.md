# app_net

Device-only network service (the Host simulator never builds it).

- Reads `wifi_ssid` / `wifi_password` saved in Vibe Mode through the public
  `mosaico_shared_get()` API; credentials are zeroized after use and never logged.
  Missing or invalid settings publish `APP_NET_NO_CONFIG` and the task exits.
- Joins as a station with Wi-Fi NVS storage disabled (no NVS writes), retries
  every 8 s while disconnected.
- Starts SNTP (`ntp.aliyun.com`) after the first IP. The caller sets `TZ`.
- Fetches Open-Meteo current/daily weather for Shenzhen Nanshan over HTTPS
  (certificate bundle) every 30 min, or on request. After a failure it retries
  in 10 s until the first success, then in 60 s.

- While the token usage page is shown (`app_net_set_token_active(true)`), listens
  for the Mac bridge's UDP beacon on port 47821 (`ai-passport/tools/passport_bridge.py`,
  `{"svc":"passport-bridge","port":N}` every 3 s) and fetches `http://<mac>:N/v1/token`
  right away, every 60 s, on `app_net_request_token_refresh()`, or 15 s after a
  failure. A bridge silent for 15 s counts as lost. The socket closes when the page does.

Threading: one task owns Wi-Fi, SNTP and HTTP. `app_net_read()` copies the
published state under a mutex and is safe from any task; `app_net_request_refresh()`
only sets an event bit. `app_net_stop()` asks the task to tear down and waits up to 3 s.
