# Spotify Desk – Portable ESP32 Spotify Controller

A portable Spotify playback controller built with an **ESP32 DevKit V1** and a **1.8-inch ST7735 SPI TFT display**.

Spotify Desk connects to a smartphone's personal hotspot over Wi-Fi and communicates directly with the Spotify Web API using HTTPS. It displays currently playing track information, album artwork, playback progress, and playback status.

Three physical push buttons allow the user to control Spotify playback without needing to interact with their phone.

**Important:** Spotify Desk is a playback controller and information display. It does not stream or play audio itself. Audio continues to play on the user's active Spotify playback device.

---

## Features

- Direct Wi-Fi connection to a smartphone's personal hotspot.
- Spotify OAuth 2.0 token refresh.
- Current playback information retrieved through the Spotify Web API.
- Track title and artist display.
- Album artwork downloading and JPEG decoding.
- Playback progress bar and elapsed/total time display.
- Scrolling text for long track and artist names.
- Wi-Fi signal indicator.
- Three physical playback buttons:
  - Previous Track
  - Play / Pause
  - Next Track
- Battery-based portable power arrangement.

---

## Hardware Requirements

| Component | Specification |
|---|---|
| Microcontroller | ESP32 DevKit V1 |
| Display | 1.8-inch ST7735 TFT |
| Display Resolution | 128 × 160 pixels |
| Display Interface | SPI |
| Buttons | 3 tactile push buttons |
| Power | Battery-based power supply |
| Network | Smartphone personal hotspot |

---

## Wiring and Pin Configuration

### TFT Display Connections

The display is connected to the ESP32 using the SPI interface.

| ST7735 Pin | ESP32 Pin | Function |
|---|---|---|
| VCC | 3.3V | Power |
| GND | GND | Ground |
| CS | GPIO 5 | Chip Select |
| RESET / RST | GPIO 17 | Display Reset |
| DC | GPIO 16 | Data / Command |
| SDA / MOSI | GPIO 23 | SPI Data |
| SCK / SCLK | GPIO 18 | SPI Clock |
| LED / BLK | 3.3V | Backlight |

### Physical Button Connections

Three external push buttons are connected between their assigned GPIO pins and GND.

The firmware uses the ESP32's internal pull-up resistors with `INPUT_PULLUP`.

| Button | ESP32 GPIO | Function |
|---|---|---|
| Previous | GPIO 25 | Previous track |
| Play / Pause | GPIO 26 | Pause or resume playback |
| Next | GPIO 27 | Next track |

A 40 ms debounce interval is implemented in the firmware to reduce unwanted repeated button detections.

---

## Software and Development Environment

The firmware is developed in C++ using the Arduino framework and PlatformIO in Visual Studio Code.

### PlatformIO Configuration

| Setting | Value |
|---|---|
| Platform | Espressif32 |
| Board | ESP32 DevKit (`esp32dev`) |
| Framework | Arduino |
| Monitor Speed | 115200 |
| Upload Speed | 115200 |

### Main Libraries

| Library | Purpose |
|---|---|
| WiFi | Wireless network connectivity |
| WiFiClientSecure | HTTPS communication |
| HTTPClient | Sending HTTP requests |
| ArduinoJson | Parsing Spotify API JSON responses |
| Adafruit GFX | Graphics drawing functions |
| Adafruit ST7735 | TFT display control |
| SPI | Communication with the display |
| JPEGDEC | JPEG album artwork decoding |

---

## Spotify API Setup

Spotify Desk uses the Spotify Web API to retrieve playback information and send playback commands.

### 1. Create a Spotify Developer Application

1. Open the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard).
2. Create a new application.
3. Select the Web API.
4. Configure the redirect URI:

   `http://127.0.0.1:8888/callback`

5. Save the application.
6. Keep your Client ID and Client Secret private.

### 2. Generate Spotify Refresh Token

The project includes a Python helper named `get_token.py`.

Install the required Python dependencies:

```bash
python -m pip install -r requirements.txt
```

Run the token helper:

```bash
python get_token.py
```

Enter your Spotify Client ID and Client Secret when requested.

A browser window opens for Spotify authorization. After granting permission, the script generates the refresh token and formatted C++ configuration definitions.

### 3. Configure Wi-Fi and Spotify Credentials

Copy the example configuration file:

**Windows PowerShell:**

```powershell
Copy-Item src/config.example.h src/config.h
```

Open `src/config.h` and enter your own:

- `WIFI_SSID_1`: Smartphone hotspot name.
- `WIFI_PASS_1`: Smartphone hotspot password.
- `WIFI_SSID_2`: Optional secondary Wi-Fi name.
- `WIFI_PASS_2`: Optional secondary Wi-Fi password.
- `SPOTIFY_CLIENT_ID`: Spotify application Client ID.
- `SPOTIFY_CLIENT_SECRET`: Spotify application Client Secret.
- `SPOTIFY_REFRESH_TOKEN`: Generated Spotify refresh token.
- `SPOTIFY_AUTH_BASIC`: Base64-encoded Spotify authorization value.

**Security Notice:** The actual `src/config.h` file contains private credentials and is excluded from the Git repository through `.gitignore`. Never upload this file or share your credentials publicly.

### 4. Upload the Firmware

1. Open the project folder in Visual Studio Code.
2. Install the PlatformIO extension if it is not already installed.
3. Connect the ESP32 to your computer using a USB data cable.
4. Make sure `src/config.h` is configured.
5. Select the ESP32 environment.
6. Click the PlatformIO Upload button.

Alternatively, use the PlatformIO command line:

```bash
pio run --target upload
```

After uploading, the device can operate using its battery-based power arrangement without a continuous USB connection to the computer.

Enable your smartphone's personal hotspot and power on the device.

The ESP32 will connect to the configured Wi-Fi network and communicate with Spotify.

---

## How It Works

### 1. Wi-Fi Connection

The ESP32 operates in Wi-Fi station mode and scans for the configured smartphone hotspot. When the network is found, it attempts to connect using the credentials stored in `config.h`.

### 2. Spotify Authentication

The firmware uses the stored refresh token to request a new access token from Spotify's authorization server.

The access token is used in authenticated API requests.

### 3. Playback Information

The `pollSpotify()` function retrieves the current playback state from:

`GET /v1/me/player`

The firmware processes the JSON response and extracts:

- Track title.
- Artist names.
- Album artwork URL.
- Playback state.
- Track duration.
- Current playback progress.

The playback information is refreshed every 3,000 milliseconds.

### 4. Album Artwork

Album artwork is downloaded from the image URL provided by Spotify.

The JPEGDEC library decodes the image, which is converted into RGB565 pixel data and stored in an 84 × 84 pixel buffer before being displayed.

### 5. Physical Playback Controls

The `checkButtons()` function monitors the three physical buttons.

Depending on the button pressed, the firmware sends the corresponding Spotify API command:

| Action | API Method | Endpoint |
|---|---|---|
| Previous Track | POST | `/v1/me/player/previous` |
| Play | PUT | `/v1/me/player/play` |
| Pause | PUT | `/v1/me/player/pause` |
| Next Track | POST | `/v1/me/player/next` |

The Play/Pause button selects the appropriate command according to the current playback state.

---

## Python Dependencies

Python dependencies are used by the Spotify authorization helper and optional desktop companion script. They are not required for normal standalone ESP32 operation after the firmware has been configured.

Install the dependencies using:

```bash
python -m pip install -r requirements.txt
```

| Package | Purpose |
|---|---|
| `requests` | HTTP requests for Spotify authorization |
| `pyserial` | Serial communication for the desktop companion |
| `Pillow` | Image processing for the companion application |
| `spotipy` | Spotify Web API integration for the companion application |

Optional packages for platform-specific desktop features are listed in `requirements.txt`.

---

## Project Structure

```text
SpotifyDeck_ST7735/
│
├── src/
│   ├── main.cpp
│   ├── config.example.h
│   └── config.h
│
├── get_token.py
├── spotify_deck.py
├── config.example.json
├── platformio.ini
├── requirements.txt
├── README.md
└── .gitignore
```

`config.h` is created locally from `config.example.h` and must not be uploaded to GitHub.

The project also contains backup display-test files in the `src` directory. These are not required for the main firmware operation.

---

## Security Considerations

- Do not publish Spotify Client Secrets or Refresh Tokens.
- Do not upload personal Wi-Fi credentials.
- Keep `src/config.h` excluded from version control.
- The current firmware uses `setInsecure()` for HTTPS clients, which disables TLS certificate verification. Certificate validation should be implemented before production use.

---

## Future Improvements

Possible future improvements include:

- Adding volume control buttons.
- Displaying battery level.
- Improving battery efficiency and measuring operating time.
- Designing a custom PCB.
- Creating a compact protective enclosure.
- Implementing TLS certificate verification.
- Improving Wi-Fi reconnection handling.

---

## Author

**Saliha KAPO**

**Student ID:** 25040102005

**Project:** Spotify Desk – Portable ESP32 Spotify Controller

**Development Year:** 2026

---

## References

- [Spotify Web API Documentation](https://developer.spotify.com/documentation/web-api)
- [Espressif ESP32 Documentation](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/)
- [Adafruit ST7735 Library](https://github.com/adafruit/Adafruit-ST7735-Library)
- [ArduinoJson Documentation](https://arduinojson.org/)
- [JPEGDEC Library](https://github.com/bitbank2/JPEGDEC)