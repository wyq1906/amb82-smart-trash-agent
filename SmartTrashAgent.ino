/*
 * SmartTrashAgent.ino
 * Integrated Web UI + AMB82-Mini + Gemma 4 Smart Trash Classifier
 * Hardware: AMB82-Mini Camera, SPI TFT (ILI9341), Push Button, Speaker Amp.
 */

#include <WiFi.h>
#include "VideoStream.h"
#include "SPI.h"
#include "AmebaILI9341.h"

// ---------- Network configuration ----------
char ssid[] = "free bURke";
char pass[] = "77777777";

WiFiServer server(8080);

// ---------- Hardware pin configuration (請依麵包板實際接線修改) ----------
#define TFT_RESET 5
#define TFT_DC    4
#define TFT_CS    SPI_SS

#define BTN_PIN          2       // 黃色實體按鈕腳位
#define BTN_ACTIVE_STATE LOW     // 按鈕接地用 LOW (INPUT_PULLUP)；接 3.3V 改 HIGH
#define SPK_PIN          3       // 喇叭/擴大機輸入腳位 (暫不接可設 -1)

#define CHANNEL          0
#define COLOR_DARKGREY   0x4208

// ---------- Peripherals ----------
VideoSetting config(VIDEO_VGA, CAM_FPS, VIDEO_JPEG, 1);
AmebaILI9341 tft = AmebaILI9341(TFT_CS, TFT_DC, TFT_RESET);

uint32_t img_addr = 0;
uint32_t img_len  = 0;

// ---------- Safe semantic state ----------
enum TrashCategory {
  CAT_READY,
  CAT_ANALYZING,
  CAT_RECYCLE,
  CAT_TRASH,
  CAT_FOOD,
  CAT_HAZARD
};

TrashCategory currentCategory = CAT_READY;
bool buttonTriggered = false;
unsigned long lastBtnTime = 0;
const unsigned long DEBOUNCE_MS = 500;

// ---------- Embedded iPhone Safari Web UI ----------
const char INDEX_HTML[] = R"rawliteral(
<!DOCTYPE html>
<html lang="zh-TW">
<head>
  <meta charset="UTF-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1.0" />
  <title>AI 智慧垃圾分類小幫手</title>
  <style>
    body {
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
      background-color: #f5f7fa;
      color: #1f2937;
      margin: 0;
      padding: 16px;
    }
    .container {
      max-width: 480px;
      margin: 0 auto;
      background: #ffffff;
      padding: 20px;
      border-radius: 16px;
      box-shadow: 0 4px 12px rgba(0, 0, 0, 0.08);
    }
    h1 {
      font-size: 20px;
      margin: 0 0 14px 0;
      text-align: center;
      color: #111827;
    }
    label {
      display: block;
      font-size: 13px;
      font-weight: 600;
      margin: 10px 0 4px 0;
      color: #4b5563;
    }
    input, select {
      width: 100%;
      box-sizing: border-box;
      padding: 10px;
      border: 1px solid #d1d5db;
      border-radius: 8px;
      font-size: 14px;
      background: #fff;
    }
    button {
      width: 100%;
      margin-top: 16px;
      padding: 14px;
      font-size: 16px;
      font-weight: bold;
      color: #ffffff;
      background-color: #2563eb;
      border: none;
      border-radius: 10px;
      cursor: pointer;
    }
    button:disabled {
      background-color: #93c5fd;
    }
    .preview-box {
      margin-top: 16px;
      text-align: center;
      background: #f3f4f6;
      border-radius: 10px;
      padding: 8px;
      min-height: 180px;
      display: flex;
      align-items: center;
      justify-content: center;
    }
    img {
      max-width: 100%;
      border-radius: 8px;
      display: none;
    }
    .result-card {
      margin-top: 16px;
      padding: 16px;
      border-radius: 12px;
      background-color: #eff6ff;
      border-left: 5px solid #2563eb;
      white-space: pre-line;
      line-height: 1.6;
      font-size: 15px;
      display: none;
    }
    .error-box {
      margin-top: 12px;
      padding: 12px;
      border-radius: 8px;
      background-color: #fef2f2;
      color: #b91c1c;
      font-size: 13px;
      display: none;
    }
    .hint {
      margin-top: 12px;
      font-size: 12px;
      color: #6b7280;
      text-align: center;
    }
  </style>
</head>
<body>
  <div class="container">
    <h1>♻️ AI 智慧垃圾分類小幫手</h1>

    <label for="apiKey">1. Google AI Studio API Key（輸入一次自動記憶）</label>
    <input type="password" id="apiKey" placeholder="貼上 AIza 開頭的金鑰" />

    <label for="modelSelect">2. 選擇 Gemma 4 模型</label>
    <select id="modelSelect">
      <option value="gemma-4-31b-it">gemma-4-31b-it（辨識最準確）</option>
      <option value="gemma-4-26b-a4b-it">gemma-4-26b-a4b-it（速度較快）</option>
    </select>

    <button id="scanBtn" onclick="captureAndClassify()">📸 抓取鏡頭畫面並進行分類</button>

    <div class="preview-box">
      <span id="placeholderText" style="color:#9ca3af;font-size:14px;">尚未擷取照片</span>
      <img id="previewImg" alt="鏡頭畫面" />
    </div>

    <div id="errorBox" class="error-box"></div>
    <div id="resultCard" class="result-card"></div>
    <div class="hint">已連線至 AMB82-Mini • 也可直接按麵包板黃色按鈕觸發</div>
  </div>

  <script>
    let isBusy = false;

    window.onload = () => {
      const savedKey = localStorage.getItem("trash_apiKey");
      if (savedKey) {
        document.getElementById("apiKey").value = savedKey;
      }
      // 每 1.2 秒檢查一次是否有人按下麵包板上的實體黃色按鈕
      setInterval(checkHardwareButton, 1200);
    };

    async function checkHardwareButton() {
      if (isBusy) return;
      const apiKey = document.getElementById("apiKey").value.trim();
      if (!apiKey) return;
      try {
        const res = await fetch("/trigger");
        if (res.ok) {
          const data = await res.json();
          if (data.triggered) {
            captureAndClassify();
          }
        }
      } catch (e) {}
    }

    function blobToBase64(blob) {
      return new Promise((resolve, reject) => {
        const reader = new FileReader();
        reader.onloadend = () => resolve(reader.result.split(",")[1]);
        reader.onerror = reject;
        reader.readAsDataURL(blob);
      });
    }

    async function captureAndClassify() {
      if (isBusy) return;
      const apiKey = document.getElementById("apiKey").value.trim();
      const model = document.getElementById("modelSelect").value;
      const btn = document.getElementById("scanBtn");
      const errorBox = document.getElementById("errorBox");
      const resultCard = document.getElementById("resultCard");
      const previewImg = document.getElementById("previewImg");
      const placeholderText = document.getElementById("placeholderText");

      errorBox.style.display = "none";
      resultCard.style.display = "none";

      if (!apiKey) {
        errorBox.textContent = "請先貼上 Google AI Studio API Key！";
        errorBox.style.display = "block";
        return;
      }

      localStorage.setItem("trash_apiKey", apiKey);
      isBusy = true;
      btn.disabled = true;
      btn.textContent = "⏳ 正在向阿米巴抓取照片...";

      try {
        // 通知阿米巴 TFT 螢幕顯示「Analyzing...」
        fetch("/category/analyzing").catch(() => {});

        // 直接從同台阿米巴抓取最新照片
        const imgResponse = await fetch(`/capture?t=${Date.now()}`);
        if (!imgResponse.ok) {
          throw new Error(`阿米巴拍照失敗（狀態碼 ${imgResponse.status}）`);
        }

        const imageBlob = await imgResponse.blob();
        previewImg.src = URL.createObjectURL(imageBlob);
        previewImg.style.display = "block";
        placeholderText.style.display = "none";

        btn.textContent = "🧠 Gemma 4 正在辨識垃圾類別...";
        const base64Image = await blobToBase64(imageBlob);

        const promptText = `你是一個台灣的「AI 智慧垃圾分類小幫手」。請觀察這張照片正中央的物品，並嚴格按照以下三行格式回答（不要加多餘的開場白或星號符號）：
物品名稱：[寫出辨識到的物品]
垃圾類別：[只能從這四項選一個：資源回收、一般垃圾、廚餘、特殊回收]
處理建議：[用一句話說明丟棄前的簡易處理方式，例如：請先倒掉殘留液體、沖洗乾淨並壓扁]`;

        const endpoint = `https://generativelanguage.googleapis.com/v1beta/models/${model}:generateContent?key=${apiKey}`;

        const aiResponse = await fetch(endpoint, {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            contents: [{
              parts: [
                { text: promptText },
                {
                  inline_data: {
                    mime_type: imageBlob.type || "image/jpeg",
                    data: base64Image
                  }
                }
              ]
            }]
          })
        });

        const aiData = await aiResponse.json();
        if (!aiResponse.ok) {
          throw new Error(aiData.error?.message || "Gemma 4 API 呼叫失敗，請檢查 API Key。");
        }

        const replyText = aiData.candidates?.[0]?.content?.parts?.[0]?.text || "無法取得辨識結果";
        resultCard.textContent = replyText;
        resultCard.style.display = "block";

        // 根據分類結果同步更新阿米巴 TFT 螢幕顏色與音效
        let hwPath = "/category/trash";
        if (replyText.includes("資源回收")) hwPath = "/category/recycle";
        else if (replyText.includes("廚餘")) hwPath = "/category/food";
        else if (replyText.includes("特殊回收")) hwPath = "/category/hazard";
        fetch(hwPath).catch(() => {});

      } catch (err) {
        errorBox.textContent = "發生錯誤：" + err.message;
        errorBox.style.display = "block";
      } finally {
        isBusy = false;
        btn.disabled = false;
        btn.textContent = "📸 抓取鏡頭畫面並進行分類";
      }
    }
  </script>
</body>
</html>
)rawliteral";

// ---------- Forward declarations ----------
void sendHtml(WiFiClient &client);
void sendJson(WiFiClient &client, int statusCode, const String &json);
void sendJpeg(WiFiClient &client);
void sendCorsPreflight(WiFiClient &client);
String getRequestPath(const String &requestLine);
String categoryToString(TrashCategory c);
String ipToString(IPAddress ip);

// Hardware adapters
void initHardware();
void pollPhysicalButton();
void setCategory(TrashCategory c);
bool playSound(const String &soundId);
void playToneManual(int freqHz, int durationMs);
void resetSystem();

void setup() {
  Serial.begin(115200);
  delay(500);

  initHardware();

  WiFi.begin(ssid, pass);
  Serial.print("Connecting to Wi-Fi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print('.');
  }

  Serial.println();
  Serial.print("SmartTrash IP: ");
  Serial.println(WiFi.localIP());

  server.begin();
  Serial.println("SmartTrash Agent Web & API listening on port 8080");

  setCategory(CAT_READY);
  playSound("ready");
}

void loop() {
  // 持續偵測麵包板上的實體黃色按鈕
  pollPhysicalButton();

  WiFiClient client = server.available();
  if (!client) return;

  client.setTimeout(1000);
  String requestLine = client.readStringUntil('\r');
  client.readStringUntil('\n');

  Serial.println(requestLine);

  while (client.connected()) {
    String line = client.readStringUntil('\n');
    if (line == "\r" || line.length() == 0) break;
  }

  if (requestLine.startsWith("OPTIONS ")) {
    sendCorsPreflight(client);
    client.stop();
    return;
  }

  if (!requestLine.startsWith("GET ")) {
    sendJson(client, 405, "{\"ok\":false,\"error\":\"method_not_allowed\"}");
    client.stop();
    return;
  }

  String path = getRequestPath(requestLine);

  if (path == "/" || path == "/index.html") {
    sendHtml(client);
  }
  else if (path == "/status") {
    String body = "{\"ok\":true,\"device\":\"smart_trash\","
                  "\"camera\":true,\"tft\":true,\"audio\":true,\"button\":true,"
                  "\"category\":\"" + categoryToString(currentCategory) + "\"}";
    sendJson(client, 200, body);
  }
  else if (path == "/trigger") {
    String state = buttonTriggered ? "true" : "false";
    buttonTriggered = false;
    sendJson(client, 200, "{\"ok\":true,\"triggered\":" + state + "}");
  }
  else if (path.startsWith("/capture")) {
    sendJpeg(client);
  }
  else if (path == "/category/recycle") {
    setCategory(CAT_RECYCLE);
    playSound("recycle");
    sendJson(client, 200, "{\"ok\":true,\"category\":\"recycle\"}");
  }
  else if (path == "/category/trash") {
    setCategory(CAT_TRASH);
    playSound("trash");
    sendJson(client, 200, "{\"ok\":true,\"category\":\"trash\"}");
  }
  else if (path == "/category/food") {
    setCategory(CAT_FOOD);
    playSound("food");
    sendJson(client, 200, "{\"ok\":true,\"category\":\"food\"}");
  }
  else if (path == "/category/hazard") {
    setCategory(CAT_HAZARD);
    playSound("hazard");
    sendJson(client, 200, "{\"ok\":true,\"category\":\"hazard\"}");
  }
  else if (path == "/category/analyzing") {
    setCategory(CAT_ANALYZING);
    sendJson(client, 200, "{\"ok\":true,\"category\":\"analyzing\"}");
  }
  else if (path.startsWith("/play/")) {
    String soundId = path.substring(6);
    if (playSound(soundId)) {
      sendJson(client, 200, "{\"ok\":true,\"action\":\"play\",\"sound\":\"" + soundId + "\"}");
    } else {
      sendJson(client, 400, "{\"ok\":false,\"error\":\"unknown_sound\"}");
    }
  }
  else if (path == "/reset") {
    resetSystem();
    sendJson(client, 200, "{\"ok\":true,\"action\":\"reset\"}");
  }
  else {
    sendJson(client, 404, "{\"ok\":false,\"error\":\"unknown_command\"}");
  }

  delay(1);
  client.stop();
}

// ---------------------------------------------------------------------------
// HTTP Helpers
// ---------------------------------------------------------------------------

String ipToString(IPAddress ip) {
  return String(ip[0]) + "." + String(ip[1]) + "." + String(ip[2]) + "." + String(ip[3]);
}

String getRequestPath(const String &requestLine) {
  int firstSpace = requestLine.indexOf(' ');
  int secondSpace = requestLine.indexOf(' ', firstSpace + 1);
  if (firstSpace < 0 || secondSpace < 0) return "/";
  return requestLine.substring(firstSpace + 1, secondSpace);
}

void sendHtml(WiFiClient &client) {
  size_t totalLen = strlen(INDEX_HTML);
  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: text/html; charset=utf-8");
  client.println("Cache-Control: no-store");
  client.print("Content-Length: ");
  client.println(totalLen);
  client.println("Connection: close");
  client.println();

  const uint8_t *ptr = (const uint8_t *)INDEX_HTML;
  size_t remaining = totalLen;
  while (remaining > 0) {
    size_t chunk = (remaining > 1024) ? 1024 : remaining;
    client.write(ptr, chunk);
    ptr += chunk;
    remaining -= chunk;
  }
}

void sendJson(WiFiClient &client, int statusCode, const String &json) {
  const char *statusText = "OK";
  if (statusCode == 400) statusText = "Bad Request";
  else if (statusCode == 404) statusText = "Not Found";
  else if (statusCode == 405) statusText = "Method Not Allowed";
  else if (statusCode == 500) statusText = "Internal Server Error";

  client.print("HTTP/1.1 ");
  client.print(statusCode);
  client.print(' ');
  client.println(statusText);
  client.println("Content-Type: application/json; charset=utf-8");
  client.println("Access-Control-Allow-Origin: *");
  client.println("Cache-Control: no-store");
  client.println("Connection: close");
  client.print("Content-Length: ");
  client.println(json.length());
  client.println();
  client.print(json);
}

void sendJpeg(WiFiClient &client) {
  Camera.getImage(CHANNEL, &img_addr, &img_len);

  if (img_len == 0) {
    sendJson(client, 500, "{\"ok\":false,\"error\":\"camera_capture_failed\"}");
    return;
  }

  client.println("HTTP/1.1 200 OK");
  client.println("Content-Type: image/jpeg");
  client.println("Access-Control-Allow-Origin: *");
  client.println("Cache-Control: no-store");
  client.print("Content-Length: ");
  client.println(img_len);
  client.println("Connection: close");
  client.println();

  uint8_t *ptr = (uint8_t *)img_addr;
  uint32_t remaining = img_len;
  while (remaining > 0) {
    size_t chunk = (remaining > 1024) ? 1024 : remaining;
    client.write(ptr, chunk);
    ptr += chunk;
    remaining -= chunk;
  }
}

void sendCorsPreflight(WiFiClient &client) {
  client.println("HTTP/1.1 204 No Content");
  client.println("Access-Control-Allow-Origin: *");
  client.println("Access-Control-Allow-Methods: GET, OPTIONS");
  client.println("Access-Control-Allow-Headers: Content-Type");
  client.println("Access-Control-Max-Age: 600");
  client.println("Connection: close");
  client.println();
}

String categoryToString(TrashCategory c) {
  switch (c) {
    case CAT_ANALYZING: return "analyzing";
    case CAT_RECYCLE:   return "recycle";
    case CAT_TRASH:     return "trash";
    case CAT_FOOD:      return "food";
    case CAT_HAZARD:    return "hazard";
    default:            return "ready";
  }
}

// ---------------------------------------------------------------------------
// Hardware adapters
// ---------------------------------------------------------------------------

void initHardware() {
  if (BTN_ACTIVE_STATE == LOW) {
    pinMode(BTN_PIN, INPUT_PULLUP);
  } else {
    pinMode(BTN_PIN, INPUT);
  }
  if (SPK_PIN >= 0) {
    pinMode(SPK_PIN, OUTPUT);
    digitalWrite(SPK_PIN, LOW);
  }

  tft.begin();
  tft.setRotation(1);
  tft.fillScreen(ILI9341_BLUE);
  tft.setBackground(ILI9341_BLUE);
  tft.setForeground(ILI9341_WHITE);
  tft.setFontSize(3);
  tft.setCursor(15, 80);
  tft.println("Connecting...");

  Camera.configVideoChannel(CHANNEL, config);
  Camera.videoInit();
  Camera.channelBegin(CHANNEL);
}

void pollPhysicalButton() {
  if (digitalRead(BTN_PIN) == BTN_ACTIVE_STATE) {
    if (millis() - lastBtnTime > DEBOUNCE_MS) {
      lastBtnTime = millis();
      buttonTriggered = true;
      Serial.println("[Button] Physical trigger pressed");
      setCategory(CAT_ANALYZING);
      playSound("click");
    }
  }
}

void setCategory(TrashCategory c) {
  currentCategory = c;

  uint16_t bgColor = ILI9341_BLACK;
  String line1 = "READY";
  String line2 = ipToString(WiFi.localIP());
  int line2Size = 2;

  switch (c) {
    case CAT_ANALYZING:
      bgColor = ILI9341_BLUE;
      line1 = "Analyzing...";
      line2 = "Gemma 4 AI";
      break;
    case CAT_RECYCLE:
      bgColor = ILI9341_GREEN;
      line1 = "RESULT:";
      line2 = "RECYCLE";
      line2Size = 4;
      break;
    case CAT_TRASH:
      bgColor = COLOR_DARKGREY;
      line1 = "RESULT:";
      line2 = "TRASH";
      line2Size = 4;
      break;
    case CAT_FOOD:
      bgColor = ILI9341_ORANGE;
      line1 = "RESULT:";
      line2 = "FOOD WASTE";
      line2Size = 3;
      break;
    case CAT_HAZARD:
      bgColor = ILI9341_RED;
      line1 = "WARNING:";
      line2 = "HAZARD";
      line2Size = 4;
      break;
    case CAT_READY:
    default:
      bgColor = ILI9341_BLACK;
      line1 = "SMART TRASH";
      line2 = ipToString(WiFi.localIP()) + ":8080";
      break;
  }

  tft.fillScreen(bgColor);
  tft.setBackground(bgColor);
  tft.setForeground(ILI9341_WHITE);

  tft.setFontSize(3);
  tft.setCursor(15, 65);
  tft.println(line1);

  tft.setFontSize(line2Size);
  tft.setCursor(15, 130);
  tft.println(line2);
}

bool playSound(const String &soundId) {
  if (soundId == "ready") {
    playToneManual(1200, 120);
    return true;
  }
  if (soundId == "click") {
    playToneManual(1000, 80);
    return true;
  }
  if (soundId == "recycle") {
    playToneManual(1400, 90);
    delay(50);
    playToneManual(1800, 140);
    return true;
  }
  if (soundId == "trash") {
    playToneManual(800, 180);
    return true;
  }
  if (soundId == "food") {
    playToneManual(1100, 100);
    delay(50);
    playToneManual(1300, 100);
    return true;
  }
  if (soundId == "hazard") {
    for (int i = 0; i < 3; i++) {
      playToneManual(2000, 90);
      delay(60);
    }
    return true;
  }
  return false;
}

void playToneManual(int freqHz, int durationMs) {
  if (SPK_PIN < 0 || freqHz <= 0) return;
  long halfPeriodUs = 500000L / freqHz;
  long cycles = ((long)durationMs * 1000L) / (halfPeriodUs * 2);
  for (long i = 0; i < cycles; i++) {
    digitalWrite(SPK_PIN, HIGH);
    delayMicroseconds(halfPeriodUs);
    digitalWrite(SPK_PIN, LOW);
    delayMicroseconds(halfPeriodUs);
  }
}

void resetSystem() {
  buttonTriggered = false;
  setCategory(CAT_READY);
}