#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <SPI.h>
#include "config.h"

#include <JPEGDEC.h>
JPEGDEC jpeg;

// 1.8 inch ST7735 TFT - SPI
// SCK   = GPIO 18
// MOSI  = GPIO 23
// RESET = GPIO 17
// DC    = GPIO 16
// CS    = GPIO 5
#define TFT_CS 5
#define TFT_DC 16
#define TFT_RST 17

// BUTTON PINS
#define BTN_PREVIOUS 25
#define BTN_PLAY 26
#define BTN_NEXT 27

// Dikey kapak boyutu (84x84)
#define ART_SIZE 84
#define ART_X 22
#define ART_Y 22

// ST7735 BGR Panel Uyumlu Spotify Yeşili (RGB: #1DB954 -> BGR565)
#define SPOTIFY_GREEN 0xA5C3
#define DARK_GRAY 0x4208
#define LIGHT_GRAY 0xB596

Adafruit_ST7735 tft = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);

WiFiClientSecure secureClient;

String accessToken = "";
String songTitle = "Baglanti bekleniyor";
String artistName = "";
bool isPlaying = false;

int progressSec = 0;
int durationSec = 0;

unsigned long tokenExpiresAt = 0;
unsigned long lastPoll = 0;

uint32_t spotifyProgressMs = 0;
unsigned long progressSyncMillis = 0;

const unsigned long POLL_INTERVAL = 3000;

int lastDrawnFilled = -1;

int titleScrollOffset = 0;
int artistScrollOffset = 0;
unsigned long lastScrollUpdate = 0;

String albumArtUrl = "";
uint16_t albumPixels[ART_SIZE * ART_SIZE] = {0};

String lastDownloadedAlbumUrl = "";
String lastFailedAlbumUrl = "";
unsigned long lastAlbumDownloadAttempt = 0;
const unsigned long ALBUM_RETRY_INTERVAL = 30000;

void connectWiFi();

struct ButtonState
{
  int pin;
  bool lastReading;
  bool stableState;
  unsigned long lastChange;
};

ButtonState buttons[] = {
    {BTN_PREVIOUS, HIGH, HIGH, 0},
    {BTN_PLAY, HIGH, HIGH, 0},
    {BTN_NEXT, HIGH, HIGH, 0}};

const unsigned long DEBOUNCE_DELAY = 40;

String toDisplayText(String text)
{
  text.replace("Ç", "C");
  text.replace("ç", "c");
  text.replace("Ğ", "G");
  text.replace("ğ", "g");
  text.replace("İ", "I");
  text.replace("ı", "i");
  text.replace("Ö", "O");
  text.replace("ö", "o");
  text.replace("Ş", "S");
  text.replace("ş", "s");
  text.replace("Ü", "U");
  text.replace("ü", "u");

  return text;
}

String formatTime(int seconds)
{
  int minutes = seconds / 60;
  int remainingSeconds = seconds % 60;

  char buffer[8];
  snprintf(
      buffer,
      sizeof(buffer),
      "%d:%02d",
      minutes,
      remainingSeconds);

  return String(buffer);
}

String urlEncode(String text)
{
  String encoded = "";
  const char *hex = "0123456789ABCDEF";

  for (int i = 0; i < text.length(); i++)
  {
    uint8_t c = (uint8_t)text[i];

    if (
        (c >= 'a' && c <= 'z') ||
        (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') ||
        c == '-' || c == '_' ||
        c == '.' || c == '~')
    {
      encoded += (char)c;
    }
    else
    {
      encoded += '%';
      encoded += hex[c >> 4];
      encoded += hex[c & 0x0F];
    }
  }

  return encoded;
}

int jpegDrawCallback(JPEGDRAW *pDraw)
{
  if (pDraw == nullptr || pDraw->pPixels == nullptr)
    return 0;

  int sourceWidth = jpeg.getWidth();
  int sourceHeight = jpeg.getHeight();

  if (sourceWidth <= 0 || sourceHeight <= 0 ||
      pDraw->iWidth <= 0 || pDraw->iHeight <= 0)
    return 0;

  uint16_t *pixels = (uint16_t *)pDraw->pPixels;

  for (int y = 0; y < pDraw->iHeight; y++)
  {
    for (int x = 0; x < pDraw->iWidthUsed; x++)
    {
      int sourceX = pDraw->x + x;
      int sourceY = pDraw->y + y;

      int targetX = sourceX * ART_SIZE / sourceWidth;
      int targetY = sourceY * ART_SIZE / sourceHeight;

      if (targetX >= 0 && targetX < ART_SIZE &&
          targetY >= 0 && targetY < ART_SIZE)
      {
        albumPixels[targetY * ART_SIZE + targetX] =
            pixels[y * pDraw->iWidth + x];
      }
    }
  }

  return 1;
}

bool downloadAlbumArt()
{
  Serial.println("[TEST] Album indirme basliyor...");

  if (albumArtUrl.length() == 0)
  {
    Serial.println("[Album] URL bos!");
    return false;
  }

  HTTPClient artHttp;
  artHttp.setTimeout(15000);

  if (!artHttp.begin(secureClient, albumArtUrl))
  {
    Serial.println("[Album] HTTP baslatilamadi!");
    return false;
  }

  int code = artHttp.GET();

  if (code != 200)
  {
    Serial.printf("[Album] HTTP hata: %d\n", code);
    artHttp.end();
    return false;
  }

  String jpgData = artHttp.getString();
  Serial.printf(
      "[RAM] Album verisi sonrasi bos heap: %u bytes\n",
      ESP.getFreeHeap());
  Serial.printf(
      "[RAM] En buyuk bos blok: %u bytes\n",
      ESP.getMaxAllocHeap());
  artHttp.end();

  if (jpgData.length() == 0)
  {
    Serial.println("[Album] Resim verisi bos!");
    return false;
  }

  if (!jpeg.openRAM(
          (uint8_t *)jpgData.c_str(),
          jpgData.length(),
          jpegDrawCallback))
  {
    Serial.println("[Album] JPEG acilamadi!");
    return false;
  }

  memset(albumPixels, 0, sizeof(albumPixels));
  jpeg.setPixelType(RGB565_LITTLE_ENDIAN);

  Serial.printf(
      "[Album] Gorsel boyutu: %d x %d -> %d x %d\n",
      jpeg.getWidth(),
      jpeg.getHeight(),
      ART_SIZE,
      ART_SIZE);

  bool success = jpeg.decode(0, 0, 0);
  jpeg.close();

  if (success)
  {
    Serial.println("[Album] Renkli kapak hazir!");
  }
  else
  {
    memset(albumPixels, 0, sizeof(albumPixels));
    Serial.println("[Album] JPEG decode basarisiz!");
  }

  return success;
}

// Kayan yazı
void drawMarqueeText(
    String text,
    int x,
    int y,
    int maxChars,
    int offset,
    uint16_t color)
{
  text = toDisplayText(text);

  tft.fillRect(
      x, y - 1,
      maxChars * 6, 9,
      ST77XX_BLACK);

  tft.setTextSize(1);
  tft.setTextColor(color);
  tft.setCursor(x, y);

  if (text.length() <= maxChars)
  {
    tft.print(text);
    return;
  }

  String extended = text + "   " + text;
  int start = offset % (text.length() + 3);
  tft.print(extended.substring(start, start + maxChars));
}

// Üst Spotify logosu ve Wi-Fi sinyal çubukları
void drawTopBar()
{
  tft.fillRect(0, 0, 128, 20, ST77XX_BLACK);

  // Sol: Spotify İkonu
  tft.fillCircle(12, 10, 5, SPOTIFY_GREEN);
  tft.drawFastHLine(9, 8, 6, ST77XX_BLACK);
  tft.drawFastHLine(10, 10, 5, ST77XX_BLACK);
  tft.drawFastHLine(10, 12, 4, ST77XX_BLACK);

  // Spotify Yazısı
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(21, 7);
  tft.print("Spotify");

  // Sağ: Wi-Fi Sinyal Çubukları
  int bars = 0;
  uint16_t barColor = SPOTIFY_GREEN;

  if (WiFi.status() == WL_CONNECTED)
  {
    long rssi = WiFi.RSSI();
    if (rssi > -55)
      bars = 4;
    else if (rssi > -68)
      bars = 3;
    else if (rssi > -80)
      bars = 2;
    else
      bars = 1;
  }
  else
  {
    bars = 4;
    barColor = ST77XX_RED;
  }

  for (int i = 0; i < 4; i++)
  {
    int h = 3 + (i * 2);
    int bx = 106 + (i * 4);
    int by = 14 - h;
    tft.fillRect(bx, by, 2, h, (i < bars) ? barColor : DARK_GRAY);
  }
}

// Sağ taraftaki yeşil kalp ikonu
void drawHeartIcon(int x, int y, uint16_t color)
{
  tft.fillCircle(x + 2, y + 2, 2, color);
  tft.fillCircle(x + 6, y + 2, 2, color);
  tft.fillTriangle(x, y + 3, x + 8, y + 3, x + 4, y + 8, color);
}

// Alt kısımdaki medya kontrol ikonları
void drawControls()
{
  tft.fillRect(0, 139, 128, 21, ST77XX_BLACK);

  // 1. Shuffle (Sol)
  tft.drawLine(10, 147, 18, 153, SPOTIFY_GREEN);
  tft.drawLine(10, 153, 18, 147, SPOTIFY_GREEN);
  tft.drawPixel(17, 146, SPOTIFY_GREEN);
  tft.drawPixel(17, 154, SPOTIFY_GREEN);

  // 2. Previous (Önceki)
  tft.fillRect(34, 146, 2, 8, ST77XX_WHITE);
  tft.fillTriangle(43, 146, 43, 154, 37, 150, ST77XX_WHITE);

  // 3. Play / Pause (Orta - Yuvarlak Yeşil Buton)
  tft.fillCircle(64, 150, 9, SPOTIFY_GREEN);
  if (isPlaying)
  {
    // Pause çizgileri
    tft.fillRect(61, 146, 2, 8, ST77XX_BLACK);
    tft.fillRect(65, 146, 2, 8, ST77XX_BLACK);
  }
  else
  {
    // Play üçgeni
    tft.fillTriangle(62, 146, 62, 154, 68, 150, ST77XX_BLACK);
  }

  // 4. Next (Sonraki)
  tft.fillTriangle(85, 146, 85, 154, 91, 150, ST77XX_WHITE);
  tft.fillRect(92, 146, 2, 8, ST77XX_WHITE);

  // 5. Repeat (Sağ)
  tft.drawRoundRect(110, 147, 9, 6, 2, SPOTIFY_GREEN);
  tft.drawPixel(115, 146, SPOTIFY_GREEN);
  tft.drawPixel(113, 153, SPOTIFY_GREEN);
}

void drawProgress()
{
  int barX = 8;
  int barY = 128;
  int barWidth = 112;

  int filled = 0;
  if (durationSec > 0)
  {
    filled = (progressSec * barWidth) / durationSec;
    filled = constrain(filled, 0, barWidth);
  }

  // Arka plan ve ilerleme çubuğu
  tft.fillRect(barX, barY - 2, barWidth + 4, 6, ST77XX_BLACK);
  tft.fillRoundRect(barX, barY, barWidth, 2, 1, DARK_GRAY);

  if (filled > 0)
  {
    tft.fillRoundRect(barX, barY, filled, 2, 1, ST77XX_WHITE);
    tft.fillCircle(barX + filled, barY + 1, 2, ST77XX_WHITE);
  }

  // Süre yazıları
  tft.fillRect(8, 132, 34, 8, ST77XX_BLACK);
  tft.fillRect(90, 132, 32, 8, ST77XX_BLACK);

  tft.setTextColor(LIGHT_GRAY);
  tft.setTextSize(1);
  tft.setCursor(8, 132);
  tft.print(formatTime(progressSec));

  String durStr = formatTime(durationSec);
  int durX = 120 - (durStr.length() * 6);
  tft.setCursor(durX, 132);
  tft.print(durStr);

  lastDrawnFilled = filled;
}

// DİKEY EKRAN ÇİZİMİ (128x160)
void drawScreen()
{
  tft.fillScreen(ST77XX_BLACK);
  tft.setTextWrap(false);

  drawTopBar();

  bool noTrack =
      songTitle == "Su an muzik yok" ||
      songTitle == "Aktif muzik yok";

  if (noTrack)
  {
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(1);
    tft.setCursor(28, 72);
    tft.print("Su an muzik yok");

    tft.setTextColor(0x7BEF);
    tft.setCursor(14, 86);
    tft.print("Spotify bekleniyor");

    drawControls();
    return;
  }

  // ORTADA BÜYÜK ALBÜM KAPAĞI (84x84)
  tft.drawRGBBitmap(ART_X, ART_Y, albumPixels, ART_SIZE, ART_SIZE);

  // ŞARKI ADI
  drawMarqueeText(
      songTitle,
      8, 109,
      17,
      titleScrollOffset,
      ST77XX_WHITE);

  // SANATÇI ADI
  drawMarqueeText(
      artistName,
      8, 119,
      17,
      artistScrollOffset,
      LIGHT_GRAY);

  // SAĞDA KALP İKONU
  drawHeartIcon(112, 111, SPOTIFY_GREEN);

  // İLERLEME ÇUBUĞU VE SÜRELER
  lastDrawnFilled = -1;
  drawProgress();

  // ALT MEDYA KONTROLLERİ
  drawControls();
}

void connectWiFi()
{
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);
  WiFi.disconnect();
  delay(1000);

  Serial.println("\n--- WIFI TARAMA ---");

  int n = WiFi.scanNetworks();
  bool found = false;

  for (int i = 0; i < n; i++)
  {
    Serial.printf(
        "%d: %s | Sinyal: %d | Kanal: %d\n",
        i + 1,
        WiFi.SSID(i).c_str(),
        WiFi.RSSI(i),
        WiFi.channel(i));

    if (WiFi.SSID(i) == String(WIFI_SSID_1))
    {
      found = true;
    }
  }

  WiFi.scanDelete();

  if (!found)
  {
    Serial.println("[HATA] iPhone agi bulunamadi!");
    songTitle = "Ag bulunamadi";
    drawScreen();
    return;
  }

  Serial.println("[OK] iPhone agi bulundu!");
  WiFi.begin(WIFI_SSID_1, WIFI_PASS_1);

  unsigned long start = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - start < 30000)
  {
    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.println("\n[OK] WIFI BAGLANDI!");
    Serial.println(WiFi.localIP());
    songTitle = "WiFi baglandi";
  }
  else
  {
    Serial.println("\n[HATA] Baglanti basarisiz!");
    songTitle = "WiFi hatasi";
  }

  drawScreen();
}

bool refreshSpotifyToken()
{
  Serial.println("[Spotify] Refreshing token...");

  HTTPClient http;
  secureClient.stop();
  http.setTimeout(15000);

  if (!http.begin(secureClient, "https://accounts.spotify.com/api/token"))
  {
    return false;
  }

  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String body =
      "grant_type=refresh_token&refresh_token=" +
      urlEncode(String(SPOTIFY_REFRESH_TOKEN)) +
      "&client_id=" + urlEncode(String(SPOTIFY_CLIENT_ID));

  String authHeader = "Basic ";
  authHeader += SPOTIFY_AUTH_BASIC;

  http.addHeader("Authorization", authHeader);

  int code = http.POST(body);

  Serial.print("[Spotify] HTTP sonucu: ");
  Serial.println(code);

  Serial.print("[Spotify] Hata aciklamasi: ");
  Serial.println(http.errorToString(code));

  if (code == 200)
  {
    String response = http.getString();
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, response);

    if (!error)
    {
      accessToken = doc["access_token"].as<String>();
      int expiresIn = doc["expires_in"] | 3600;
      tokenExpiresAt = millis() + (expiresIn - 120) * 1000UL;

      Serial.println("[Spotify] Token ready!");

      http.end();
      return true;
    }
  }

  Serial.printf("[Spotify] Token error: %d\n", code);
  http.end();
  return false;
}

bool sendSpotifyCommand(const char *endpoint, const char *method)
{
  if (WiFi.status() != WL_CONNECTED)
  {
    Serial.println("[Spotify] WiFi bagli degil!");
    return false;
  }

  if (accessToken.length() == 0 || millis() >= tokenExpiresAt)
  {
    if (!refreshSpotifyToken())
    {
      Serial.println("[Spotify] Token yenilenemedi!");
      return false;
    }
  }

  HTTPClient http;
  http.setTimeout(10000);

  String url = String("https://api.spotify.com/v1/me/player/") + endpoint;

  if (!http.begin(secureClient, url))
  {
    Serial.println("[Spotify] HTTP baslatilamadi!");
    return false;
  }

  http.addHeader("Authorization", "Bearer " + accessToken);
  http.addHeader("Content-Length", "0");

  int code = -1;

  if (strcmp(method, "POST") == 0)
    code = http.sendRequest("POST", (uint8_t *)"", 0);
  else if (strcmp(method, "PUT") == 0)
    code = http.sendRequest("PUT", (uint8_t *)"", 0);

  Serial.printf("[Spotify] Komut: %s | HTTP: %d\n", endpoint, code);

  http.end();

  if (code == 204)
  {
    Serial.println("[Spotify] Komut basarili!");
    return true;
  }

  Serial.printf("[Spotify] Komut basarisiz: %d\n", code);
  return false;
}

void pollSpotify()
{
  if (WiFi.status() != WL_CONNECTED)
    return;

  String previousSongTitle = songTitle;
  String previousArtistName = artistName;
  String previousAlbumUrl = lastDownloadedAlbumUrl;

  bool previousPlaying = isPlaying;
  int previousDuration = durationSec;

  if (accessToken.length() == 0 || millis() >= tokenExpiresAt)
  {
    if (!refreshSpotifyToken())
    {
      songTitle = "Token hatasi";
      drawScreen();
      return;
    }
  }

  HTTPClient http;
  http.setTimeout(10000);

  if (!http.begin(secureClient, "https://api.spotify.com/v1/me/player"))
    return;

  http.addHeader("Authorization", "Bearer " + accessToken);

  int code = http.GET();

  if (code == 200)
  {
    String response = http.getString();
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, response);

    if (!error)
    {
      JsonVariant item = doc["item"];

      if (!item.isNull())
      {
        spotifyProgressMs = doc["progress_ms"] | 0;
        durationSec = (item["duration_ms"] | 0) / 1000;
        isPlaying = doc["is_playing"] | false;

        progressSyncMillis = millis();
        progressSec = spotifyProgressMs / 1000;

        String newSongTitle = item["name"] | "Bilinmeyen sarki";
        if (newSongTitle != songTitle)
          titleScrollOffset = 0;

        songTitle = newSongTitle;

        String prevArt = artistName;
        artistName = "";

        JsonArray artists = item["artists"].as<JsonArray>();
        for (JsonVariant artist : artists)
        {
          if (artistName.length() > 0)
            artistName += ", ";
          artistName += artist["name"] | "Bilinmeyen sanatci";
        }

        if (artistName != prevArt)
          artistScrollOffset = 0;

        JsonArray images = item["album"]["images"].as<JsonArray>();
        albumArtUrl = "";

        if (!images.isNull() && images.size() > 0)
        {
          int bestIndex = -1;
          int smallestArea = 2147483647;

          for (int i = 0; i < images.size(); i++)
          {
            int width = images[i]["width"] | 0;
            int height = images[i]["height"] | 0;

            if (width >= ART_SIZE && height >= ART_SIZE)
            {
              int area = width * height;
              if (area < smallestArea)
              {
                smallestArea = area;
                bestIndex = i;
              }
            }
          }

          if (bestIndex == -1)
            bestIndex = images.size() - 1;

          albumArtUrl = images[bestIndex]["url"] | "";

          if (albumArtUrl.length() > 0 &&
              albumArtUrl != lastDownloadedAlbumUrl)
          {
            bool newAlbum = (albumArtUrl != lastFailedAlbumUrl);
            bool retryReady =
                (lastAlbumDownloadAttempt == 0 ||
                 millis() - lastAlbumDownloadAttempt >= ALBUM_RETRY_INTERVAL);

            if (newAlbum || retryReady)
            {
              lastAlbumDownloadAttempt = millis();

              if (downloadAlbumArt())
              {
                lastDownloadedAlbumUrl = albumArtUrl;
                lastFailedAlbumUrl = "";
                Serial.println("[Album] Yeni renkli kapak hazir!");
              }
              else
              {
                lastFailedAlbumUrl = albumArtUrl;
                Serial.println("[Album] Indirme basarisiz.");
              }
            }
          }
        }
        else
        {
          albumArtUrl = "";
          lastDownloadedAlbumUrl = "";
          memset(albumPixels, 0, sizeof(albumPixels));
          lastFailedAlbumUrl = "";
          Serial.println("[Album] Gorsel listesi bos, eski kapak temizlendi.");
        }

        Serial.println("[Track] " + songTitle);
        Serial.println("[Artist] " + artistName);
      }
      else
      {
        songTitle = "Su an muzik yok";
        artistName = "";
        isPlaying = false;
        albumArtUrl = "";
        lastDownloadedAlbumUrl = "";
        memset(albumPixels, 0, sizeof(albumPixels));
        progressSec = 0;
        spotifyProgressMs = 0;
        progressSyncMillis = millis();
        durationSec = 0;
      }
    }
    else
    {
      Serial.println("[Spotify] JSON error");
    }
  }
  else if (code == 204)
  {
    songTitle = "Su an muzik yok";
    artistName = "";
    isPlaying = false;
    progressSec = 0;
    spotifyProgressMs = 0;
    progressSyncMillis = millis();
    durationSec = 0;
    albumArtUrl = "";
    lastDownloadedAlbumUrl = "";
    memset(albumPixels, 0, sizeof(albumPixels));
  }
  else if (code == 401)
  {
    songTitle = "Su an muzik yok";
    accessToken = "";
    tokenExpiresAt = 0;
    artistName = "";
    isPlaying = false;
    albumArtUrl = "";
    lastDownloadedAlbumUrl = "";
    memset(albumPixels, 0, sizeof(albumPixels));
    progressSec = 0;
    spotifyProgressMs = 0;
    progressSyncMillis = millis();
    durationSec = 0;
    Serial.println("[Album] Eski kapak temizlendi.");
  }
  else
  {
    Serial.printf("[Spotify] API error: %d\n", code);
  }

  http.end();

  if (songTitle != previousSongTitle ||
      artistName != previousArtistName ||
      isPlaying != previousPlaying ||
      durationSec != previousDuration ||
      lastDownloadedAlbumUrl != previousAlbumUrl)
  {
    drawScreen();
  }
}

void checkButtons()
{
  unsigned long now = millis();

  for (int i = 0; i < 3; i++)
  {
    bool reading = digitalRead(buttons[i].pin);

    if (reading != buttons[i].lastReading)
    {
      buttons[i].lastChange = now;
      buttons[i].lastReading = reading;
    }

    if (now - buttons[i].lastChange >= DEBOUNCE_DELAY)
    {
      if (reading != buttons[i].stableState)
      {
        buttons[i].stableState = reading;

        if (buttons[i].stableState == LOW)
        {
          if (i == 0)
          {
            Serial.println("[BUTTON] PREVIOUS");
            sendSpotifyCommand("previous", "POST");
          }
          else if (i == 1)
          {
            Serial.println("[BUTTON] PLAY / PAUSE");
            if (isPlaying)
              sendSpotifyCommand("pause", "PUT");
            else
              sendSpotifyCommand("play", "PUT");
          }
          else if (i == 2)
          {
            Serial.println("[BUTTON] NEXT");
            sendSpotifyCommand("next", "POST");
          }

          delay(300);
          pollSpotify();
        }
      }
    }
  }
}

void setup()
{
  Serial.begin(115200);

  pinMode(BTN_PREVIOUS, INPUT_PULLUP);
  pinMode(BTN_PLAY, INPUT_PULLUP);
  pinMode(BTN_NEXT, INPUT_PULLUP);

  Serial.println("[BUTTON] Butonlar hazir!");
  Serial.printf("[RAM] Bos heap: %u bytes\n", ESP.getFreeHeap());
  Serial.printf("[RAM] En buyuk bos blok: %u bytes\n", ESP.getMaxAllocHeap());

  WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info)
               {
    if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
      Serial.printf(
        "[WiFi] Disconnect reason: %d\n",
        info.wifi_sta_disconnected.reason
      );
    }

    if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
      Serial.println("[WiFi] AP connected!");
    }

    if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
      Serial.println("[WiFi] IP address received!");
    } });

  SPI.begin(18, -1, 23, 5);

  tft.initR(INITR_18BLACKTAB);
  tft.setSPISpeed(1000000);
  tft.setRotation(0);
  tft.fillScreen(ST77XX_BLACK);

  tft.setTextWrap(false);
  tft.setTextColor(SPOTIFY_GREEN);
  tft.setTextSize(2);
  tft.setCursor(22, 55);
  tft.println("SPOTIFY");

  tft.setTextColor(ST77XX_WHITE);
  tft.setTextSize(1);
  tft.setCursor(32, 80);
  tft.println("Baslatiliyor...");

  secureClient.setInsecure();
  secureClient.setTimeout(15000);

  connectWiFi();

  if (WiFi.status() == WL_CONNECTED)
  {
    WiFiClientSecure testClient;
    testClient.setInsecure();
    testClient.setTimeout(15000);

    Serial.println("[TEST] Google HTTPS deneniyor...");

    if (testClient.connect("www.google.com", 443))
    {
      Serial.println("[TEST] HTTPS BAGLANTISI BASARILI!");
      testClient.stop();
    }
    else
    {
      Serial.println("[TEST] HTTPS BAGLANTISI BASARISIZ!");
    }
  }

  if (WiFi.status() == WL_CONNECTED)
  {
    pollSpotify();
  }
}

void loop()
{
  unsigned long now = millis();

  checkButtons();

  // WIFI STATUS
  if (WiFi.status() != WL_CONNECTED)
  {
    drawTopBar();
    delay(500);
    return;
  }

  // MARQUEE UPDATE
  if (now - lastScrollUpdate >= 350)
  {
    lastScrollUpdate = now;

    if (toDisplayText(songTitle).length() > 17)
      titleScrollOffset++;
    else
      titleScrollOffset = 0;

    if (toDisplayText(artistName).length() > 17)
      artistScrollOffset++;
    else
      artistScrollOffset = 0;

    drawMarqueeText(
        songTitle, 8, 109, 17,
        titleScrollOffset, ST77XX_WHITE);

    drawMarqueeText(
        artistName, 8, 119, 17,
        artistScrollOffset, LIGHT_GRAY);
  }

  // UPDATE PROGRESS
  if (progressSyncMillis > 0)
  {
    uint32_t elapsedMs = 0;

    if (isPlaying)
      elapsedMs = now - progressSyncMillis;

    uint32_t estimatedProgressMs = spotifyProgressMs + elapsedMs;
    int updatedProgressSec = estimatedProgressMs / 1000;

    if (durationSec > 0 && updatedProgressSec > durationSec)
      updatedProgressSec = durationSec;

    if (updatedProgressSec != progressSec)
    {
      progressSec = updatedProgressSec;
      drawProgress();
    }
  }

  // REFRESH SPOTIFY DATA
  if (now - lastPoll >= POLL_INTERVAL)
  {
    lastPoll = now;
    pollSpotify();
  }

  delay(20);
}