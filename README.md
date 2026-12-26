# Desk Companion – a Sony Xperia U as a PC status display

[![English](https://img.shields.io/badge/lang-English-blue?style=for-the-badge)](README.md)
[![Deutsch](https://img.shields.io/badge/Sprache-Deutsch-black?style=for-the-badge)](README.de.md)

A retired **Sony Xperia U (ST25i, Android 4.0.4)** becomes a desk display next to the PC:
CPU/GPU/RAM, downloads, task progress and **Claude Code usage limits** in active mode, and
an animated **“slime” dot matrix** (metaballs) in idle mode. The transparent RGB LED bar
shows progress and status, and the display turns on and off with the PC. Everything runs over **a single
USB cable** (power + data); Wi-Fi and mobile data on the phone stay off.

The feature set is inspired by [Clawdmeter](https://github.com/HermannBjorgvin/Clawdmeter)
(session/weekly limit with reset countdown, pace marker, Fable share, attention alerts via
Claude Code hooks, activity, chime, status line, palettes), plus its own additions such as a weather page,
3D dot animations, the LED bar and a printable case. **No** assets (Clawd character, fonts) were taken from Clawdmeter.

> The app, the web UI and the on-device texts are in German. Code comments and the German README
> ([Deutsch](README.de.md)) are in German as well; this page is the English documentation.

| Idle: slime matrix | Active: metrics + task | Claude needs you |
|---|---|---|
| ![Idle](docs/screenshots/display_idle_matrix.png) | ![Active](docs/screenshots/display_aktiv_task.png) | ![Alert](docs/screenshots/display_alert.png) |

| Morph active → idle (1 s) | Portrait: metrics | Portrait: matrix 8 × 14 |
|---|---|---|
| ![Morph](docs/screenshots/display_morph.png) | ![Portrait](docs/screenshots/display_hochkant.png) | ![Portrait matrix](docs/screenshots/display_hochkant_matrix.png) |

| Case (cable at the bottom) | Back: snap-in frame + 4 feet | Portrait (both directions) |
|---|---|---|
| ![Case](docs/screenshots/gehaeuse_front.png) | ![Back](docs/screenshots/gehaeuse_hinten.png) | ![Portrait](docs/screenshots/gehaeuse_hochkant.png) |

*(Display screenshots from the Android emulator, scaled; the Xperia U shows 854 × 480 or, in portrait, 480 × 854 pixels 1:1.)*

![Weather page](docs/screenshots/wetter.jpg)

*Weather page: clear, sunset, rain, thunderstorm, starry night and snow (the app's drawing code rendered on a PC with
sample data; on the phone everything is animated).*

---

## Contents

```
android-app/   kiosk app (Java, API 15, plain Android SDK, Canvas + ValueAnimator)
bridge/        PC bridge (Python + psutil): /stats, web configurator, adb, Claude, hooks, weather
streamdock-plugin/  Stream Deck (Ajazz/MiraBox) soundboard plugin
enclosure/     ready-to-print STL files for the case (Bambu Lab), source in enclosure/quelle/
dist/          prebuilt APK
docs/          screenshots
```

```mermaid
flowchart LR
    subgraph PC
        M[psutil + GPU PDH] --> S[server.py :8080]
        H[Claude Code hooks<br/>claude_hook.py] -->|POST /hook| S
        T[builds/scripts<br/>progress.py] -->|POST /progress| S
        C[Claude usage<br/>api.anthropic.com] --> S
        WX[Weather<br/>Open-Meteo] --> S
        W[Browser<br/>localhost:8080] <--> S
    end
    S <-->|USB: adb forward 18090→8090<br/>push every 300 ms| A
    S -.->|Android 5+: adb reverse 8080<br/>app polls /stats| A
    subgraph Xperia U
        A[Kiosk app] --> D[Canvas 60 FPS]
        A --> L[/sys/class/leds RGB/]
    end
```

> **About `adb reverse`:** the command only exists from **Android 5.0** on – on the Xperia U
> (Android 4.0.4) it fails. That is why everything is built twice: the app polls
> `http://localhost:8080/stats` via `HttpURLConnection` (works with `adb reverse`), **and**
> it listens on `127.0.0.1:8090`. The bridge detects the failure, switches to
> `adb forward tcp:18090 tcp:8090` automatically and **pushes** the same JSON frames every 300 ms. Nothing changes
> for you – it just works.

---

## Quick start

1. **Prepare the phone** (once, see below): USB debugging on, screen lock off, root for the LEDs.
2. **Set up the phone:** `bridge\handy_einrichten.bat` – first only shows the plan (install the APK, reversibly disable
   unneeded apps, make Desk Companion the home screen, Wi-Fi/data off) and then asks for confirmation.
   Manually: `adb install -r dist\desk-companion-<version>-debug.apk`, press Home → “Desk Companion” → **Always**.
3. **Start the bridge:** `bridge\start_bridge.bat` (Windows) or `./bridge/start_bridge.sh` (Linux/macOS).
4. **Configure:** open <http://localhost:8080/> – palettes, animation, LEDs, weather location etc. apply live.
5. **Install the Claude hooks:** `python bridge\install_hooks.py` (shows the changes and asks first).
6. **Print the case:** drag `enclosure\komplett_platte.stl` into Bambu Studio (print the calibration plate first).

---

## 1. Prepare the phone (Sony Xperia U, Android 4.0.4)

| Step | Where |
|---|---|
| Enable USB debugging | Settings → Developer options → **USB debugging** |
| Leave “Stay awake (while charging)” **off** | Developer options – otherwise the display can never turn off automatically (the app also turns it off itself) |
| Screen lock: **None** | Settings → Security → Screen lock |
| Wi-Fi/mobile data/Bluetooth off | not needed |
| ADB driver (Windows) | Windows 11 installs the driver for the Xperia U by itself (WinUSB); enable USB debugging and replug once. Only if `adb devices` stays empty: Sony ADB driver |
| Root (only for the LED bar) | without root the LED files belong to `root` and are not writable (`pm disable`/`svc wifi` fail as well). Pick a root method that matches the firmware (6.1.1.B.1.54, Android 4.0.4); Superuser must allow `su` for **Shell** and the app, then restart the bridge |

Android 4.0.4 does **not** ask for an RSA confirmation for adb – after plugging in, `adb devices` is enough.

### Automatic setup: `handy_einrichten.bat`

```powershell
bridge\handy_einrichten.bat
```

The script reads the phone's app list and first only shows the **plan** – nothing changes until you answer “j” (yes):

| Step | Reversible? |
|---|---|
| Install or update Desk Companion (newest APK in `dist\`) | – |
| **Disable** preinstalled apps without a purpose (`pm disable`: Google apps, Sony Music/Album/Camera/Timescape/Update Center, Facebook, McAfee, OfficeSuite …). They stay on the phone but never start again. | yes |
| Disable the Sony launcher → Desk Companion is the only home screen (with root; otherwise tap “Always” once) | yes |
| Wi-Fi and mobile data off | yes |
| **Only on explicit request** (`--deinstallieren` or the second question): permanently delete user-installed apps – with its own “JA” confirmation | **no** |

System components, phone/settings services, keyboard, lock screen, the ST-Ericsson drivers and root management
(Superuser/SuperSU) are never touched. What was changed is recorded in `bridge\handy_einrichtung.json`.

```powershell
bridge\handy_einrichten.bat --alle          # plan including all packages that stay
bridge\handy_einrichten.bat --los           # run without asking (reversible)
bridge\handy_einrichten.bat --rueckgaengig  # re-enable everything disabled, Wi-Fi/data back on
```

Tap “Allow” (and “Remember”) on the first root prompt on the phone.

### Manually

```powershell
adb install -r dist\desk-companion-<version>-debug.apk
```

Then press Home → “Desk Companion” → **Always**. The app is now the launcher (kiosk).
**Emergency exit:** pressing the top-left corner of the display for 3 seconds (or “Android-Einstellungen” in the web UI)
opens the Android settings. If another app pushes itself in front (e.g. a crash dialog), the permanent notification
“Desk Companion – zurück zur App” (pull down the status bar from the top edge) brings the app back. Back to the normal
launcher: Settings → Apps → Desk Companion → “Clear defaults”.

### What the app configures itself
* Screen timeout = `display.sleep_timeout_s` (default **15 s**) and “Stay awake while charging” = off
  (`WRITE_SETTINGS` is a normal permission on Android 4.0).
* Media volume to maximum (the chime is scaled by its own volume setting).
* The keyguard is disabled. The display rotates with the orientation sensor: landscape (USB port at the bottom) or
  portrait in both directions – independent of “Auto-rotate” in the Android settings (can be fixed via `display.orientation`).

---

## 2. Build the APK yourself

Requirements: **JDK 17 or newer** (tested with JDK 21) and the Android SDK with **Platform 36** and
**Build-Tools 35+** (Android Studio installs both). The SDK path goes into
`android-app/local.properties` (`sdk.dir=…`) or the environment variable `ANDROID_HOME`.

```powershell
cd android-app
.\gradlew.bat assembleDebug
```

Linux/macOS:

```sh
cd android-app && ./gradlew assembleDebug
```

Result: `android-app/app/build/outputs/apk/debug/app-debug.apk`

```powershell
adb install -r android-app\app\build\outputs\apk\debug\app-debug.apk
```

Tech: `minSdkVersion 15` / `targetSdkVersion 15`, plain Java, **no** AndroidX/Kotlin/Compose,
no external libraries. Android Lint checks for API level violations during the build (`./gradlew lintDebug`;
`NewApi` is configured as an error). The APK is small (~130 KB) and JAR-signed (v1), as Android 4.0 requires.

> A debug APK is signed with the debug key of the machine that built it. To update an installed app, build on the same
> machine (or uninstall the old one first).

---

## 3. PC bridge

```powershell
bridge\start_bridge.bat
```

```sh
./bridge/start_bridge.sh
```

The script
1. creates `bridge/.venv` on first start and installs `psutil`,
2. sets `adb reverse tcp:8080 tcp:8080` – and automatically falls back to `adb forward tcp:18090 tcp:8090`,
3. runs `adb shell "su -c 'chmod 666 /sys/class/leds/*/brightness'"` once
   (confirm the Superuser dialog on the phone; the nested quoting is needed so `su -c` gets the whole command),
4. starts `server.py`. **The server then watches adb itself:** when the phone is replugged or rebooted,
   it sets reverse/forward and the LED permissions again and sends a wake broadcast.

Web configurator: <http://localhost:8080/>

Start directly (without the script): `bridge\.venv\Scripts\python.exe bridge\server.py` (options: `--port`, `--host`, `--no-adb`, `-v`).

### Start automatically with Windows
* `bridge\autostart_install.bat` – starts the bridge invisibly at every login from now on (log: `bridge\bridge.log`).
  It creates a Task Scheduler task “DeskCompanionBridge” (confirm admin rights once); unlike the Startup folder it does
  not wait until Windows has launched all other startup programs.
* `bridge\autostart_uninstall.bat` – removes that again. `bridge\stop_bridge.bat` stops a running bridge.

Linux (systemd user service), e.g. `~/.config/systemd/user/desk-companion.service`:

```ini
[Unit]
Description=Desk Companion Bridge
[Service]
ExecStart=%h/Desk-Companion/bridge/start_bridge.sh
Restart=on-failure
[Install]
WantedBy=default.target
```

`systemctl --user enable --now desk-companion`

### Endpoints

| Method | Path | Purpose |
|---|---|---|
| GET | `/stats` | frame for the phone (CPU, RAM, GPU, network, tasks, Claude, alerts, `idle`, configuration and weather when changed) |
| GET | `/` | web configurator |
| GET/POST | `/api/config` | read / partially update the configuration (stored in `bridge/config.json`) |
| POST | `/progress` | report task progress |
| POST | `/idle` | `{"idle": false, "seconds": 300}` keeps the display active, `{"mode": "auto"}` back to automatic |
| POST | `/hook` | events from `claude_hook.py` |
| POST | `/api/focus` | “open” the current alert (bring the program to the front), optionally `{"seq": n}` |
| POST | `/api/dismiss` | dismiss the current alert, optionally `{"seq": n}` |
| POST | `/api/weather/refresh` | fetch the weather now |
| GET | `/api/state` | everything for the web UI (devices, adb, history, weather status) |

The server only listens on `127.0.0.1`. Writing requests with a foreign `Origin` and foreign `Host` headers
are rejected (protection against malicious web pages in the browser).

### When is the PC “active”?
Active as soon as at least one applies: CPU ≥ 25 %, GPU ≥ 30 %, download ≥ 1.5 MB/s (each for ≥ 2 s),
a task is running, Claude Code is working (hooks) or an alert is open. After 30 s of calm the
display morphs into the matrix. All thresholds are adjustable in the web UI, which also offers “always metrics”/“always matrix”.
On Windows, GPU load comes vendor-independently from the performance counters (“GPU Engine”, as in Task Manager),
on Linux from `gpu_busy_percent` (AMD) or `nvidia-smi`.

---

## 4. Report task progress

```powershell
# percentage (bar, LED gradient orange → cyan → green)
curl.exe -X POST localhost:8080/progress -H "Content-Type: application/json" -d "{\"id\":\"build\",\"label\":\"Gradle Build\",\"progress\":42}"
# done / error / remove
curl.exe -X POST localhost:8080/progress -H "Content-Type: application/json" -d "{\"id\":\"build\",\"state\":\"done\"}"
```

More convenient with the helper script:

```powershell
python bridge\progress.py set render 63 --label "Blender" --eta 120
python bridge\progress.py run --label "npm install" -- npm install
python bridge\progress.py idle off 600
```

`run` marks the command as a running task (marquee), then sets “done”/“error” and passes the exit code through.
Without a percentage the display shows a marquee and the LED pulses in the accent color.

### Automatic bars: builds and renders
Run `bridge\balken_einrichten.bat` once (remove: `balken_einrichten.bat --entfernen`). After that, bars appear
without any further action:

| What | Detection | Display |
|---|---|---|
| **APK/AAB builds – any Gradle project**, whether from VS Code, terminal, Android Studio, `expo run:android`, Flutter | global Gradle script `~/.gradle/init.d/desk-companion.gradle` | “MyApp · AAB bauen” with real percentages (finished / all Gradle steps) and the current step, finally “done” or “error” |
| **DaVinci Resolve render** | script in Resolve: once per session start *Workspace → Scripts → Desk Companion Render-Balken* | “DaVinci · Timeline” with percentage and remaining time |
| any command | `python bridge\progress.py run --label "npm install" -- npm install` | marquee, then done/error |
| your own scripts | `progress.py set <id> <percent> --label … --eta …` or `POST /progress` | real percentage, remaining time |

When something finishes, the phone chimes (the alarm tone on errors) and the result stays for 1.5–2 minutes
(can be turned off in the web UI: “Glocke, wenn ein Build/Render fertig ist”). If the bridge is not running, builds
don't notice; a single build without a bar: `-PdeskProgress=false`. For DaVinci it only works via the script inside
Resolve, because the free version cannot be queried from outside. Up to three bars at once; the most important one is at
the bottom of the display (more as “+2”).

---

## 5. Claude Code: usage limits and alerts

### Limits (5 h session, week, Fable, spend)
Like Clawdmeter, the bridge reads Claude Code's login (read-only, never refreshes it) and queries
`api.anthropic.com/api/oauth/usage` – at most every 2 minutes, by default every 5 minutes
(faster while Claude is working, slower without a running 5 h window; a 429 pauses exactly as long
as the server asks). Without a readable token it runs `claude -p /usage` (sends no message).

For this to work, **Claude Code in the terminal** must be logged in with your subscription:

```powershell
claude
```

… then `/login` there – or simply double-click `bridge\claude_anmelden.bat` (opens the browser, you log in yourself).
Alternatively a long-lived token:

```powershell
claude setup-token
setx CLAUDE_CODE_OAUTH_TOKEN "<token from setup-token>"
```

(Then restart the bridge.) Being logged in to the Claude desktop app alone is not enough. As long as no terminal login is
found, the display shows the big clock on the right with “Claude: Nicht angemeldet” (not logged in); once it is there,
the cards with percentage, bar, pace marker and reset countdown appear.
Multiple accounts: add them in the web UI or in `config.json` under `claude.config_dirs`.

### Hooks (alerts, activity)

```powershell
python bridge\install_hooks.py
```

Registers `claude_hook.py` for `UserPromptSubmit`, `PostToolUse`, `Stop`, `Notification`, `PreToolUse(AskUserQuestion)`,
`SessionEnd` and `PermissionRequest` in `~/.claude/settings.json` (shows a diff first, creates `settings.json.bak`, leaves other hooks alone).
Remove: `python bridge\install_hooks.py --uninstall`.

The display then shows **“Frage an dich”** (question for you), **“Erlaubnis nötig!”** (permission needed),
**“MCP-Anfrage!”** (MCP request) and optionally “Wartet auf dich!” (waiting for you) as a pulsing banner, the LED
blinks and a single soft chime plays (marimba, Win11 style). The mascot (three slime dots top left) hops on every new
prompt and breathes faster the more tools are running. Only the event name, session ID, project folder and – for alerts –
the hook's process chain (PIDs + program names, see below) are transmitted; no prompts, no tool data.
The approval pop-up (next section) is the exception: it needs the content of the request on the phone.

### Approve on the phone

When Claude Code needs a permission, a pop-up with a chime appears on the phone. It shows the command, file or plan and
the buttons **Genehmigen** (approve), **Ablehnen** (deny) and **Am PC** (closes the pop-up and brings Claude to the
front). A question with a single prompt shows its answers as buttons; several questions at once or multi-select stay on
the PC. The pop-up takes on the colours of the selected palette.

* The dialog on the PC is open at the same time. **The first answer wins**; if you answer on the PC, the pop-up closes.
* Approving covers this one request only, no permanent rule is created.
* Long text can be dragged. Above 4000 characters it is marked “Gekürzt” (truncated) – better check on the PC then.
* The pop-up ignores taps for the first 0.7 s so that nothing is approved by accident.
* **Security:** request and answer only travel over the USB connection (adb), never over HTTP – not in LAN mode either.
  The content is neither stored nor logged.
* After 30 minutes without an answer the pop-up disappears; the dialog on the PC keeps waiting.
* The chime has its own switch (`alerts.approve_chime`) and also plays when the alert bell is off.
* Turn it off in the web UI (“Genehmigen per Pop-up am Handy”) or with `alerts.approve`. After updating the bridge, run
  `install_hooks.py` once so that the `PermissionRequest` hook is registered.

### Tap = jump to the program

Tapping the alert (the banner, not the pop-up) confirms **nothing** – it brings the program that is waiting for you to the front on the PC:

* **Claude Code:** when the alert fires, the hook remembers the process chain it runs in (hook → Claude Code → Windows
  Terminal / VS Code / Claude desktop app). The bridge brings the first program in that chain with a visible window to
  the front. The banner then calms down (“geöffnet”, opened) and the LED stops blinking. The alert is **done**
  automatically as soon as Claude continues (next tool, answer finished, new prompt, session end).
* **Notifications from other apps:** new Windows notifications (Teams, Outlook, Phone Link, Discord …) appear as
  “App · Title” – the message text is never transmitted. Tapping brings the app to the front; the notification is done
  as soon as the app is in the foreground or you remove it in the notification center. Several notifications from the
  same app are combined (“Teams (3)”), more open ones show as “+2” in the banner. Claude alerts take precedence.
* **Long press** dismisses an alert; it expires after `alerts.max_age_min` (default 10 min) at the latest.

Configurable in the web UI under “Alarme & Mitteilungen”: tap = “Programm öffnen” (open program) or “Erledigt” (done,
the old behavior), expiry time, app notifications on/off, title on/off, chime, ignore list. For this, the bridge reads
the Windows notification database (`%LOCALAPPDATA%\Microsoft\Windows\Notifications\wpndatabase.db`) read-only.
Notifications from the Claude app are skipped while the hooks are running (they report the same thing more precisely).
Bringing windows to the front only works on Windows; on Linux/macOS the alert stays visible until it is done.

---

## 6. Display, LEDs, on/off

### Active mode
Dot rings for CPU/GPU/RAM, a network tile with 60 s history, Claude cards (Clawdmeter style, pace marker,
Fable stripe), task bar or alert banner at the bottom, status at the top (German “Werkelt …/Tüftelt …” verbs while
Claude is working), the PC time and a small weather icon with temperature. All values glide via `ValueAnimator`.

### Idle mode
14 × 8 dots (portrait 8 × 14) on pure black. Only **same-colored** neighbors (horizontal, vertical, diagonal)
form viscous metaball necks that grow, hold, “breathe”, contract and tear apart; isolated dots
breathe and occasionally change color with a pop. Rules for the shapes:

* **Always a line:** at most two connections per dot – no branches, no rings, no sharp 45° kinks.
  Chains preferably keep growing at their ends (like a virus), straight and around corners mixed.
* **Distance to everything else:** horizontal and vertical necks may grow into a full capsule, diagonal ones stay
  slimmer – only so thick that they keep at least 95 % of the normal dot spacing to the two foreign dots of their cell.
  Nothing touches anything it is not connected to.

The transition takes 1 s: the dots of the rings fly into the grid (and back). Palettes: Terracotta & Ice,
Cyberpunk Neon, Emerald Matrix, Amber Monochrome or your own colors (2–6) – a change runs as a wave across the grid.

### More idle animations
In the web UI under “Animation → Idle-Animation” (the live preview at the top shows it right away):

| Choice | What happens |
|---|---|
| **Matrix** | the slime dot matrix (default) |
| **Kugel** (sphere) | 360 dots on a slowly rotating sphere – bigger and brighter in front, color bands from the palette, now and then a wave of light runs from pole to pole |
| **Formen** (shapes) | 12 real 3D point clouds: sphere, torus, trefoil knot, galaxy, DNA, wave field, Möbius strip, Lorenz attractor, atom, cube, heart, tornado – every 7 s the dots flow through space into the next shape |
| **Wechsel** (cycle) | matrix → sphere → shapes, every `cycle_min` minutes (default 5) |

**Rotate with your finger:** the sphere and the shapes can be rotated in any direction by swiping, with momentum;
afterwards the own rotation slowly takes over again. Up/down is inverted (finger up tilts the shape down),
sideways it turns with the finger. Tapping still switches to the metrics for 20 s. The web preview does the same with
the mouse. When switching, the dots fly from the matrix into the sphere or the shapes (and back); when switching to the
active view they fly into the rings. Colors and speed come from the palette and “Geschwindigkeit” (speed).

![3D shapes](docs/screenshots/formen_3d.jpg)

### Portrait
When the phone stands on a short side (the case has feet for both directions), the app rotates along: the four tiles
CPU/GPU/RAM/network at the top, below them the Claude cards or the big clock, task/alert at the bottom; the matrix
becomes 8 × 14. Long texts are shortened. In the web UI, “Ausrichtung” (orientation) can be fixed to auto/landscape/portrait.

### Using the display
| Gesture | Effect |
|---|---|
| Tap | on an alert: bring the waiting program to the front on the PC – otherwise switch between matrix and metrics for 20 s |
| Long press | on an alert: dismiss – otherwise configurable: nothing, switch view for 10 min, space bar (Claude voice mode), Shift+Tab, Enter, Esc, media keys |
| 3 s top left | Android settings (emergency exit) |
| Swipe down from the top edge | open the status bar/notifications (full screen again afterwards) |
| Swipe horizontally | pages in a loop: PC values → **Weather** → **This phone** → **Settings** → PC values (both directions; not while rotating the sphere/shapes) |

**“Wetter” (weather) page:** an animated sky matching the weather and the time of day – the sun with rays and the moon in
its real phase stand where they really are right now, stars twinkle at night (with the occasional shooting star), clouds
drift with the wind, rain falls at an angle and splashes, snow dances, fog drifts, thunderstorms flash twice.
At dusk the sky turns orange-pink, and a change in the weather cross-fades over a few seconds. On top: location,
temperature, high/low/feels like, the next hours as a curve with chance of rain, 7 days with temperature bars (cold → warm
gradient, today with a dot for now), a sun arc with sunrise/sunset, wind, humidity and UV. The bridge fetches the data
every 15 min from [Open-Meteo](https://open-meteo.com) (free, no account); the location is entered in the web UI
(“Köln”, “Springfield, US”) – empty = roughly from your public IP address. The weather also appears small in the header
of the PC page. The page runs at 30 FPS at most; with “Animierter Himmel” (animated sky) off, the picture stands still.

**“Dieses Handy” (this phone) page:** battery (level, charging/source), CPU load and clock, RAM, internal storage,
battery temperature and voltage, uptime, connection to the bridge, app version/FPS – all from the Xperia itself, without root.

**“Einstellungen” (settings) page:** almost everything from the web UI, by category (display, values, automation,
animation, sounds, alerts, night, weather, power, LEDs, Claude) – in landscape as a sidebar on the left, in portrait as
tiles at the top; whatever has no effect right now (e.g. night times while night mode is off) is hidden. Switches toggle
on tap; numbers and times have “−”/“+” (hold to repeat); anything with several options (palette with color preview, idle
animation, long press, Claude alert on … etc.) opens a selection list. The bridge sends which settings exist
(`bridge/companion/device_settings.py`) – new entries are only needed there. Changes are sent to the bridge in batches as
`type: "set"`, validated and saved like in the web UI and show up in the browser right away. Not on the phone: custom
palette colors, ignore list, Claude folders, adb and server, weather location (text input, or the risk of cutting off
the connection to the phone). Without a PC connection the list is locked.

After one minute without touch and on every new alert, the display jumps back to the PC page.

### RGB LED bar
`/sys/class/leds/<zone>{red,green,blue}/brightness` – the app finds all RGB zones and drives them together
(Xperia U: `l-key-*`, `m-key-*`, `r-key-*` = left/middle/right of the bar; the charging LED `pwr-*` stays with the system).
What was found is shown in the web UI.
Active: progress orange → cyan → green with a gentle pulse (without a task: CPU load green → orange → red), idle: slow
color gradient through the palette, alerts: blinking in the accent color. Max brightness and night mode are adjustable.
Without write permission the app tries `su -c chmod …` once by itself; if that fails, the bar stays off and the web UI
reports “keine Rechte” (no permission) – as soon as the bridge sets the permissions, it starts without a restart.

### Automatic on and off
* **PC boots** → USB supplies power → `ACTION_POWER_CONNECTED` → display on immediately
  (`ACQUIRE_CAUSES_WAKEUP` + `FLAG_TURN_SCREEN_ON` + `FLAG_KEEP_SCREEN_ON`). Until the bridge runs (Windows startup),
  it shows “Warte auf PC …” (waiting for PC) – at most `boot_grace_s` (default 90 s).
* **Bridge connects** → wake broadcast via adb, data flows, display stays on.
* **PC shuts down** (with the BIOS option *ErP Ready* USB power turns off) or **> 10 s without data** →
  `FLAG_KEEP_SCREEN_ON` is removed, LEDs to 0, the picture fades out; Android turns the TFT off after 15 s.

Enable “ErP Ready” in the BIOS (or “Deep Sleep”/“USB Power in S5: off”), otherwise USB stays powered after shutdown
and the phone only notices through the 10 s rule. This also spares the battery: **the phone then only charges while the
PC is running.** For sleep mode in Windows, additionally allow the computer to turn off the device in Device Manager for
the USB hub/root hub under “Power Management” (otherwise it keeps charging in standby).

---

## Sound clips & Stream Deck soundboard

The bridge keeps the **last 20 seconds of PC audio** in memory (WASAPI loopback of the default output device and
its siblings, e.g. both *A50 Game* and *A50 Voice*; optionally the microphone). Nothing is written to disk until you
press **“Clip aufnehmen”** on the Stream Deck (Ajazz / MiraBox Stream Dock).

1. **Capture:** the key freezes the buffer; the display opens the **clip editor** over every page.
2. **Edit on the phone:** waveform with handles for start/end, **Schneiden** mode to cut pieces out (tap a red
   area to bring it back), tap the waveform to play from there – playback runs **on the PC** (your headset).
3. **Nur Stimme** (optional AI): Demucs (`htdemucs`) separates the voice from music/game sound – only for the
   selected range, on the CPU (≈3× the length of the selection; the model is preloaded while you edit).
4. **Speichern:** an MP3 lands in `Music\Desk Companion Sounds` and on the **first free “Sound-Platz” key** of
   the page that is visible on the Stream Deck (sorted by row/column). Press = play (press again = stop),
   hold 2 s = remove (the MP3 moves to the `Papierkorb` subfolder).

Install the plugin: `bridge\streamdock_plugin_installieren.bat` (copies `streamdock-plugin/…sdPlugin` into
`%APPDATA%\HotSpot\StreamDock\plugins`, writes the bridge key and restarts the Stream Dock software). Then drag
**“Clip aufnehmen”** onto one key and **“Sound-Platz”** onto as many free keys as you like – e.g. one or two
whole pages. A plugin cannot create keys by itself (SDK limit), so empty slots fill up instead.

**Title and picture suggestions:** after saving, Whisper (`faster-whisper`, local, CPU) transcribes the clip –
multilingual, uncensored, the audio never leaves the PC. The phone then offers titles and pictures: the first title
is always the spoken words verbatim; further titles and six emojis come from Claude through the installed Claude Code
CLI (`claude -p`, model `haiku`; only the text is sent). Pick a title and an emoji (rendered as an image by the bridge)
or keep the waveform; “Überspringen” keeps “Sound N”. Without speech only the picture choice is offered. Settings:
`clips.suggest`, `clips.suggest_claude`, `clips.whisper_model`, `clips.title_model`.

Dependencies: `numpy`, `soundcard`, `lameenc`, `miniaudio` (in `requirements.txt`, installed automatically).
The AI voice is optional and large (~1 GB):
`bridge\.venv\Scripts\python -m pip install torch torchaudio --index-url https://download.pytorch.org/whl/cpu`
and then `… -m pip install demucs`. Settings: `clips` in `bridge/config.json` (length, devices, microphone,
output device, volume, folder). The plugin talks to `/api/plugin/*` with a key from `bridge/plugin_token.txt`.

### Text with date

The Stream Dock key **“Text mit Datum”** types a fixed text into the active window. `{datum}` in the text becomes
today's date (`DD.MM.YY`) when pressed. Edit the text in the key's properties; image and title are up to you. The
clipboard is left alone. The bridge does the typing – if it is not running, the key shows an alert.

### Music into the mic (YouTube Music)

The Stream Dock key **“Musik ins Mikro”** lets others (Discord etc.) hear your music through your microphone. Only the
**YouTube Music window** is captured – not other tabs, games or Discord. The bridge starts YouTube Music as a separate
Edge window with its own profile (`%LOCALAPPDATA%\DeskCompanion\YouTubeMusic`, sign in to Google once). Windows
delivers exactly that window's audio (process loopback, Windows 10 2004+), and the bridge plays it into the mic input
like the soundboard (Voicemod “Dummy Output”). You keep hearing the music normally.

- Press: on/off (starts the window if needed). Hold 2 s: just open the window.
- The key shows “IM MIKRO” with a level bar, “WARTE …” (window not open yet) or “MIKRO AUS”.
- Settings: `clips.music_volume` (volume for others, default 60 %), `clips.music_source` (`app` = YouTube Music
  window, `browser` = whole browser). Both also on the display under “Sound-Clips”.
- Turn off noise suppression (Krisp) in Discord, otherwise music gets filtered out.

## 7. Case – ready-to-print STL files for Bambu Lab

The STL files are **directly in `enclosure\`** – just drag them into Bambu Studio and print. You don't need
OpenSCAD. All parts are already in print orientation, checked (closed meshes, flat on the bed, no
overlap when assembled) and need **no supports**.

| File | Part |
|---|---|
| `1_kalibrierblende.stl` | 1.2 mm test plate (≈ 10 min): print first and place on the phone |
| `komplett_platte.stl` | **case + back frame on one plate** (116 × 148 mm – also fits the A1 mini) |
| `2_huelle.stl` | slim case with front bezel – only the display and the LED bar are visible |
| `3_rueckrahmen_mit_fuessen.stl` | open back frame with 4 triangular feet |
| `optional_rueckrahmen_ohne_fuesse.stl` | back frame without feet (to lay it down or for a wall mount) |
| `optional_led_lichtleiter.stl` | light guide for the LED slot (white/transparent PETG) |
| `komplett_platte_ohne_schlitz.stl` | like `komplett_platte.stl`, but the front **without the LED slot** |
| `2_huelle_ohne_schlitz.stl` | like `2_huelle.stl`, but the front **without the LED slot** |

**Without root** the LED bar stays off and the slot only shows the dark band. In that case, print the
`…_ohne_schlitz` variants: only the display window is open at the front, the light guide and the side slot are omitted.
The back frame and the calibration plate are the same for both variants. (In the SCAD file: `led_slot = false`.)

**Case:** like a phone case – 1.8 mm wall, 1.6 mm front bezel, only **116 × 71 × 17 mm** overall. The phone sits
at the top, with 13 mm of chin below it for the USB plug. The display window has a 45° chamfer and the bezel overlaps the
active area by 0.6 mm – no black border, the Sony logo and the touch keys are covered. Plus a narrow light slot
for the LED bar (also visible from above) and cutouts over the power, volume and camera buttons – nothing presses
on them, and the power button stays reachable.

**Assembly without screws:**
1. Put the phone into the case with the display facing forward.
2. Slide the back frame **button side first** under the two lugs on the top wall.
3. Press the bottom edge in until the two **snap tongues** at the bottom click.

To release: pull the two tongues at the bottom (between the slots) slightly outward with a fingernail and lift the frame
out at the bottom. If the phone has some play at the back, stick a strip of tape onto the frame struts.

**Back frame and feet:** the frame is almost completely open (rim and three struts – nobody sees it). On it
sit **four separate triangles**, not connected to each other: two for **landscape** (cable pointing down) and one
on each short side for **portrait** – so it can stand on either short side. Tilt 60° each (`tilt` in the SCAD file).
The app rotates its display along (section 6).

**Cable:** the micro USB port is on the bottom edge near the earpiece – on the left seen from the front, on the right from
the back. The plug sits in the chin and the cable leaves at the back. A **right-angle (90°) micro USB plug** with the cable
pointing backwards fits best (tested: head 10.7 mm wide, strain relief Ø 8 mm). The plug pushes the lower left snap
tongue slightly outward. That is why the back frame is open up to the edge at the plug and still lies flat. It holds on
the two upper lugs and the other lower snap tongue. The foot next to the cable sits 4 mm further in so the cable has room.
A straight plug is usually too long for 13 mm – then set `chin = 24` in the SCAD file and regenerate the STLs (see below).

### Dimensions
Display, LED bar and buttons were measured from Sony's true-to-scale product renderings in the official white paper
(display 11.6 mm from the top edge, LED band 11.3 mm above the bottom edge, power button 9–18 mm, volume 37–63 mm,
camera button 81–90 mm; accuracy about ±0.7 mm). That is why you should print `1_kalibrierblende.stl` first and lay it
on: the groove shows the phone outline, the window must lie completely within the picture, the slot on the transparent band.
If something does not fit, adjust the dimensions at the top of `enclosure/quelle/xperia_u_case.scad` and regenerate the STLs.

### Printing (Bambu Lab)
* Material **PETG** (more heat-resistant than PLA, the phone gets warm in continuous operation, and the snap tongues
  spring better), 0.2 mm layers, 3 walls, 15 % infill.
* Don't change the orientation: the case with the visible side down (a textured PEI plate gives a nice front),
  the back frame with the inside down – the feet point straight up.

<details>
<summary>Only for changes: source (OpenSCAD)</summary>

The geometry comes from `enclosure/quelle/xperia_u_case.scad` (all dimensions at the top of the file: chin, wall
thickness, hook depth, foot length, tilt …). `enclosure\quelle\export_stl.bat` or `export_stl.sh` regenerates all STLs
(OpenSCAD 2021.01); views of all standing directions are in `enclosure\quelle\vorschau\`. Not needed for normal printing.
</details>

---

## 8. Configuration (`bridge/config.json`)

Created on first start, written by the web UI and reloaded automatically when edited by hand.

| Section | Important keys |
|---|---|
| `palette`, `custom_palette` | preset ID or `custom`; custom colors `dots` (2–6 × `#RRGGBB`), `accent` |
| `animation` | `idle` (matrix/kugel/formen/wechsel), `cycle_min`, `speed`, `cols`, `rows`, `dot_size`, `diagonal`, `density`, `fps` (30/45/60), `morph_ms` |
| `led` | `enabled`, `max_brightness` (0–255), `active_mode` (progress/load/accent/off), `idle_mode` (palette/accent/off), `alert_blink` |
| `night` | `enabled`, `start`, `end`, `led_off`, `display_brightness`, `mute` |
| `alerts` | `approve` (approve on the phone), `approve_chime` (its chime), `tap` (focus/dismiss), `max_age_min`, `apps` (Windows notifications), `apps_title`, `apps_chime`, `apps_ignore` |
| `display` | `brightness`, `clock` (24h/12h/off), `orientation` (auto/quer/hoch), `pace_marker`, `sleep_timeout_s`, `link_timeout_s`, `boot_grace_s` |
| `metrics` | `cpu`, `gpu`, `ram`, `net`, `tasks`, `claude` |
| `idle` | `mode` (auto/active/idle), `cpu_threshold`, `gpu_threshold`, `net_threshold_mbs`, `idle_after_s`, `active_after_s` |
| `claude` | `enabled`, `config_dirs`, `cli_path`, `poll_seconds`, `alert_on`, `alert_chime`, `reset_chime`, `volume` |
| `touch` | `long_press` |
| `weather` | `enabled`, `city` (empty = by IP), `refresh_min` (5–120), `anim` |
| `adb` | `enabled`, `path`, `mode` (auto/forward/reverse), `device_port`, `forward_base_port`, `push_interval_ms`, `root_chmod`, `wake_on_attach` |
| `server` | `host`, `port` |

---

## 9. Troubleshooting

| Problem | Solution |
|---|---|
| Web UI shows “Display: nicht verbunden” (not connected) | check `adb devices` (driver, cable with data lines, USB debugging). The web UI shows the adb mode. |
| “USB ok, App antwortet nicht” (app not responding) | open the app once (Home button) or press “Wecken” (wake) in the web UI. |
| LEDs stay off | web UI → “Root/LED-Rechte”. No LEDs without root. `adb shell ls /sys/class/leds` lists the available names. |
| Claude: “Nicht angemeldet” (not logged in) | run `bridge\claude_anmelden.bat` – opens the browser, log in there yourself (or see section 5). |
| Display does not turn off | “Stay awake while charging” off? BIOS ErP? Test “Schlafen” (sleep) in the web UI. |
| Bridge does not start (port in use) | is one already running? `bridge\stop_bridge.bat`, or `--port 8081`. |
| Phone keeps showing “… has stopped” (Hangouts, Play Store …) | the phone's flash storage failed and Android mounted `/data` read-only (`adb shell mount`). The bridge checks this every 5 min and reboots the phone automatically (at most once per 30 min; `adb.auto_reboot_ro`, also on the phone under Settings → Strom). Repeated failures mean the flash is wearing out. |
| Display does not rotate / upside down | web UI → Display → “Ausrichtung” to auto or fixed to landscape/portrait. |
| A disabled app is missing after all | `bridge\handy_einrichten.bat --rueckgaengig` re-enables everything. |
| Weather page says “Wetter wird geladen …” | the web UI weather card shows the last error; check the location or press “Aktualisieren” (refresh). |
| Frame does not snap in | slide the frame under the lugs at the top first, then press at the bottom. If it jams, the phone is thicker than 12 mm → increase `z_gap` in the SCAD file. |
| Tapping brings nothing to the front | is the bridge running on Windows? For Claude alerts the hook must be current (running `install_hooks.py` again doesn't hurt). In the web UI, “Öffnen” in the alert box does the same. |
| Too many app notifications | web UI → “Alarme & Mitteilungen” → add the app under “Ignorieren” (names are listed there under “zuletzt gesehen”) or turn app notifications off. |
| Tests | `cd bridge && .venv\Scripts\python -m unittest discover -s tests` |

---

## 10. What is tested – and what isn't

* **Bridge:** tested on Windows 11 (AMD RX 7900 XTX via PDH, psutil, web UI, config, tasks, hooks, CSRF protection);
  36 unit tests for validation, idle hysteresis, alerts, window targets, Windows notifications (recreated
  database), tasks, usage parser and weather. Checked live: hook alert → tap in the emulator → Claude window comes to the
  front → alert disappears on Claude's next step; a real Windows notification appears on the display and disappears when
  removed; long press dismisses.
* **App:** builds with Gradle (AGP 8.12, minSdk/targetSdk 15), Lint without API 15 violations. Tested in the Android
  emulator: poll and push transport (adb reverse and adb forward), active view, morph, slime matrix, task bar, alert +
  tap away, auto sleep after 10 s, auto wake via broadcast, remote commands – stable ~58 FPS; version 1.1 additionally
  portrait (metrics, task, alert, matrix 8 × 14) and rotating back to landscape.
* **Matrix rules:** checked in the web preview over 30,000 steps – never more than two connections per dot,
  no rings, no sharp kinks.
* **Case:** all STLs closed (no open edges), flat on z = 0; case and frame don't intersect when assembled,
  and the feet only touch the table in every standing direction.
* **Setup script:** plan mode checked in the emulator.
* **Not fully verified on real hardware:** the real LED names under `/sys/class/leds`, the frame rate on the Mali-400
  (the drawing routines are tailored to the hardware renderer of Android 4.0: cached paths/circles instead of
  recomputation) and the cutout positions in the case (measured from Sony renderings → calibration plate; the USB
  position is not exactly known, so the chin is open all around). The Claude query is tested against the known response
  formats.

---

## License

[MIT](LICENSE) – use, change and share it freely, as long as the copyright notice stays included.
