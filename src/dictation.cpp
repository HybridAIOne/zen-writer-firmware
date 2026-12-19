#include "dictation.h"
#include "lang.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "board.h"
#include "hermes.h"
#include "net.h"

#if defined(BOARD_RETERMINAL_E1001) || defined(BOARD_RETERMINAL_STICKY)
#include <ESP_I2S.h>
#endif

namespace dictation {

static Preferences prefs;
static bool prefsLoaded = false, isEnabled = false;

bool supported() {
#if defined(BOARD_RETERMINAL_E1001) || defined(BOARD_RETERMINAL_STICKY)
  return true;
#else
  return false;
#endif
}

bool enabled() {
  if (!supported()) return false;
  if (!prefsLoaded) {
    prefs.begin("dictation", true);
    isEnabled = prefs.getBool("on", false);
    prefs.end();
    prefsLoaded = true;
  }
  return isEnabled;
}

void setEnabled(bool on) {
  prefs.begin("dictation", false);
  prefs.putBool("on", on);
  prefs.end();
  isEnabled = on;
  prefsLoaded = true;
}

#if defined(BOARD_RETERMINAL_E1001) || defined(BOARD_RETERMINAL_STICKY)

constexpr uint32_t RATE = 16000;
constexpr uint32_t MS = RATE / 1000;  // samples per millisecond
constexpr size_t HEADER = 44;
// The microphone writes into a ring; a piece is copied out of it when it is cut.
constexpr uint32_t RING_SAMPLES = 30 * RATE;
// Speech measured on the device: block RMS ~100-160, silence ~5 (after removing the
// DC offset of ~1250). The threshold sits well between.
constexpr int SPEECH_RMS = 30;
constexpr uint32_t PAUSE_CUT = 800 * MS;         // a pause this long ends a piece
constexpr uint32_t MAX_PIECE = 25 * RATE;         // cut anyway (well inside the ring)
constexpr uint32_t MIN_PIECE = 500 * MS;          // shorter is a cough, not a sentence
constexpr uint32_t LEAD_IN = 300 * MS;            // silence kept before a piece
constexpr uint32_t SILENCE_STOP = 20 * RATE;      // nobody has said anything for 20 s
constexpr uint32_t SESSION_MAX = 10 * 60 * RATE;  // one dictation, at most 10 minutes
constexpr size_t CONTEXT_CHARS = 300;

#if defined(BOARD_RETERMINAL_STICKY)
// PDM microphone: power through a TPS22916 load switch on GPIO38 (high = on), clock 19,
// data 20 (Seeed schematic, as used by the ESPHome voice ports of the Sticky).
constexpr int PIN_MIC_POWER = 38, PIN_MIC_CLK = 19, PIN_MIC_DATA = 20;
#else
// PDM microphone: power through a load switch on GPIO38, clock 42, data 41 (Seeed wiki).
constexpr int PIN_MIC_POWER = 38, PIN_MIC_CLK = 42, PIN_MIC_DATA = 41;
#endif

struct Piece {
  uint8_t *wav;  // header + PCM, ps_malloc'd; freed by the upload task
  size_t size;
};

static I2SClass i2s;
static int16_t *ring = nullptr;
static volatile uint32_t written = 0;  // samples since start (ring index = % RING_SAMPLES)
static volatile bool listening = false, stopRequested = false, dropPending = false;
static volatile int pending = 0;  // pieces cut but not yet answered
static volatile int remaining = -1;
static QueueHandle_t pieces = nullptr;   // Piece, to the upload task
static QueueHandle_t texts = nullptr;    // char*, recognised text in speaking order
static QueueHandle_t notices = nullptr;  // char*
static std::string context;  // the text so far, for Whisper's spelling (upload task only)

static void pushString(QueueHandle_t q, const std::string &s) {
  char *copy = strdup(s.c_str());
  if (copy && xQueueSend(q, &copy, 0) != pdTRUE) free(copy);
}

static bool popString(QueueHandle_t q, std::string &out) {
  char *p = nullptr;
  if (!q || xQueueReceive(q, &p, 0) != pdTRUE) return false;
  out = p;
  free(p);
  return true;
}

static void writeHeader(uint8_t *wav, size_t dataBytes) {
  auto u32 = [](uint8_t *p, uint32_t v) { memcpy(p, &v, 4); };
  auto u16 = [](uint8_t *p, uint16_t v) { memcpy(p, &v, 2); };
  memcpy(wav, "RIFF", 4);
  u32(wav + 4, 36 + dataBytes);
  memcpy(wav + 8, "WAVEfmt ", 8);
  u32(wav + 16, 16);
  u16(wav + 20, 1);  // PCM
  u16(wav + 22, 1);  // mono
  u32(wav + 24, RATE);
  u32(wav + 28, RATE * 2);
  u16(wav + 32, 2);
  u16(wav + 34, 16);
  memcpy(wav + 36, "data", 4);
  u32(wav + 40, dataBytes);
}

// The PDM microphone is quiet (speech peaks ~450 of 32767) and carries a DC offset:
// both removed per piece, so Whisper gets a normal level.
static void normalize(int16_t *pcm, size_t n) {
  int64_t sum = 0;
  for (size_t i = 0; i < n; i++) sum += pcm[i];
  int32_t dc = n ? sum / (int64_t)n : 0;
  int32_t peak = 1;
  for (size_t i = 0; i < n; i++) peak = std::max(peak, abs(pcm[i] - dc));
  float gain = std::min(20000.0f / peak, 40.0f);
  for (size_t i = 0; i < n; i++)
    pcm[i] = (int16_t)constrain((int32_t)((pcm[i] - dc) * gain), -32767, 32767);
}

// Copies [from, to) out of the ring into its own WAV and hands it to the upload task.
static void cut(uint32_t from, uint32_t to) {
  size_t n = to - from;
  uint8_t *wav = static_cast<uint8_t *>(ps_malloc(HEADER + n * 2));
  if (!wav) {
    pushString(notices, L("Kein Speicher f\xC3\xBCr das Diktat", "No memory for dictation"));
    return;
  }
  int16_t *pcm = reinterpret_cast<int16_t *>(wav + HEADER);
  for (size_t i = 0; i < n; i++) pcm[i] = ring[(from + i) % RING_SAMPLES];
  normalize(pcm, n);
  writeHeader(wav, n * 2);
  Piece p{wav, HEADER + n * 2};
  pending = pending + 1;
  if (xQueueSend(pieces, &p, 0) != pdTRUE) {
    free(wav);
    pending = pending - 1;
    pushString(notices, L("Ein Satz ging verloren (zu viele auf einmal)", "A sentence was lost (too many at once)"));
  }
}

static void recordTask(void *) {
  int16_t block[512];
  // The PDM filter needs a moment; the first ~0.2 s are thrown away.
  for (int i = 0; i < 6; i++) i2s.readBytes(reinterpret_cast<char *>(block), sizeof(block));
  int32_t dc = 0;
  bool dcKnown = false, pieceSpoke = false;
  uint32_t pieceStart = 0, lastSpeech = 0;
  while (!stopRequested && written < SESSION_MAX) {
    size_t n = i2s.readBytes(reinterpret_cast<char *>(block), sizeof(block)) / 2;
    if (!n) continue;
    int64_t sum = 0;
    for (size_t i = 0; i < n; i++) sum += block[i];
    int32_t mean = sum / (int64_t)n;
    dc = dcKnown ? (dc * 15 + mean) / 16 : mean;
    dcKnown = true;
    uint64_t energy = 0;
    for (size_t i = 0; i < n; i++) {
      int32_t v = block[i] - dc;
      energy += (int64_t)v * v;
      ring[(written + i) % RING_SAMPLES] = block[i];
    }
    written = written + n;
    if (sqrt((double)energy / n) > SPEECH_RMS) {
      pieceSpoke = true;
      lastSpeech = written;
    }
    if (pieceSpoke) {
      // A pause after speech ends the piece; a long sentence is cut anyway.
      if (written - lastSpeech >= PAUSE_CUT || written - pieceStart >= MAX_PIECE) {
        if (lastSpeech - pieceStart >= MIN_PIECE) cut(pieceStart, written);
        pieceStart = written;
        pieceSpoke = false;
      }
    } else if (written - pieceStart > LEAD_IN) {
      pieceStart = written - LEAD_IN;  // silence before speech is not kept
    }
    if (written - lastSpeech > SILENCE_STOP) break;
  }
  if (pieceSpoke && written - pieceStart >= MIN_PIECE && !dropPending) cut(pieceStart, written);
  i2s.end();
  digitalWrite(PIN_MIC_POWER, LOW);
  Serial.printf("dictation: stopped after %lu s\n", (unsigned long)(written / RATE));
  listening = false;
  vTaskDelete(nullptr);
}

static std::string urlEncode(const std::string &s) {
  static const char *hex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : s) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

// One piece at a time, in order, so the text arrives in speaking order.
static void uploadTask(void *) {
  for (;;) {
    Piece p;
    if (xQueueReceive(pieces, &p, portMAX_DELAY) != pdTRUE) continue;
    if (!dropPending) {
      std::string tail =
          context.size() > CONTEXT_CHARS ? context.substr(context.size() - CONTEXT_CHARS) : context;
      // Never start inside a UTF-8 sequence.
      while (!tail.empty() && (static_cast<uint8_t>(tail[0]) & 0xC0) == 0x80) tail.erase(0, 1);
      std::string path = "/zen-writer/dictation?context=" + urlEncode(tail);
      net::Response res;
      for (int attempt = 0; attempt < 2; attempt++) {
        res = net::requestBinary("POST", path, p.wav, p.size, "audio/wav", hermes::token(), 60000);
        if (res.ok() || res.status == 429 || res.status == 400) break;
        delay(1000);
      }
      JsonDocument doc;
      bool parsed = !deserializeJson(doc, res.body);
      if (parsed && doc["remainingSeconds"].is<int>()) remaining = doc["remainingSeconds"].as<int>();
      if (res.status == 429) {
        pushString(notices, L("Die Diktat-Minuten f\xC3\xBCr diesen Monat sind aufgebraucht", "This month's dictation minutes are used up"));
        stopRequested = true;
        dropPending = true;
      } else if (!res.ok() || !parsed) {
        pushString(notices, L("Ein Satz ging verloren (Hermes nicht erreichbar)", "A sentence was lost (Hermes not reachable)"));
      } else {
        std::string text = doc["text"] | "";
        if (!text.empty() && !dropPending) {
          pushString(texts, text);
          context += (context.empty() ? "" : " ") + text;
          if (context.size() > 2 * CONTEXT_CHARS) context.erase(0, context.size() - CONTEXT_CHARS);
        }
      }
      Serial.printf("dictation: piece %u bytes -> %d\n", (unsigned)p.size, res.status);
    }
    free(p.wav);
    pending = pending - 1;
  }
}

bool start(const std::string &textBefore) {
  if (listening || pending > 0) return false;
  if (!ring) ring = static_cast<int16_t *>(ps_malloc(RING_SAMPLES * 2));
  if (!ring) return false;
  if (!pieces) {
    pieces = xQueueCreate(12, sizeof(Piece));
    texts = xQueueCreate(16, sizeof(char *));
    notices = xQueueCreate(4, sizeof(char *));
    xTaskCreatePinnedToCore(uploadTask, "dictation-up", 12288, nullptr, 1, nullptr, 0);
  }
  pinMode(PIN_MIC_POWER, OUTPUT);
  digitalWrite(PIN_MIC_POWER, HIGH);
  delay(200);
  i2s.setPinsPdmRx(PIN_MIC_CLK, PIN_MIC_DATA);
  if (!i2s.begin(I2S_MODE_PDM_RX, RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    digitalWrite(PIN_MIC_POWER, LOW);
    Serial.println("dictation: microphone did not start");
    return false;
  }
  context = textBefore;
  written = 0;
  stopRequested = false;
  dropPending = false;
  listening = true;
  xTaskCreatePinnedToCore(recordTask, "dictation-mic", 6144, nullptr, 2, nullptr, 0);
  Serial.println("dictation: listening");
  return true;
}

bool recording() { return listening; }
bool active() { return listening || pending > 0; }
uint32_t elapsedMs() { return written / MS; }
void stop() { stopRequested = true; }

void cancel() {
  dropPending = true;
  stopRequested = true;
  std::string ignored;
  while (popString(texts, ignored)) {
  }
}

bool takeText(std::string &out) { return popString(texts, out); }
bool takeNotice(std::string &out) { return popString(notices, out); }
int remainingSeconds() { return remaining; }

#else  // no microphone

bool start(const std::string &) { return false; }
bool recording() { return false; }
bool active() { return false; }
uint32_t elapsedMs() { return 0; }
void stop() {}
void cancel() {}
bool takeText(std::string &) { return false; }
bool takeNotice(std::string &) { return false; }
int remainingSeconds() { return -1; }

#endif

}  // namespace dictation
