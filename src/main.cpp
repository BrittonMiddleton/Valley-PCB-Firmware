#include <Arduino.h>
#include "SD.h"
#include "SPI.h"
#include "AudioFileSourceSD.h"
#include "AudioGeneratorMP3.h"
#include "AudioOutputI2S.h"
#include "FS.h"

// ---------- Pin definitions ----------
#define SD_CS    10
#define SD_SCK   12
#define SD_MOSI  11
#define SD_MISO  13

#define I2S_BCLK  6
#define I2S_LRC   7
#define I2S_DOUT  15

#define MAX_TRACKS 50

// ---------- Audio objects ----------
AudioGeneratorMP3 *mp3  = nullptr;
AudioFileSourceSD *file = nullptr;
AudioOutputI2S    *out  = nullptr;

// ---------- Playlist state ----------
String tracks[MAX_TRACKS];
int  trackCount   = 0;
int  currentTrack = 0;
bool isPlaying    = false;

// ---------------------------------------------------------------
// Clean up the decoder + file source. Safe to call repeatedly.
// ---------------------------------------------------------------
void stopPlayback() {
  if (mp3) {
    if (mp3->isRunning()) mp3->stop();
    delete mp3;
    mp3 = nullptr;
  }
  if (file) {
    delete file;
    file = nullptr;
  }
}

// ---------------------------------------------------------------
// Scan SD root for .mp3 files, bounds-checked.
// Normalizes filenames so they always start with "/" regardless
// of whether the core returns "song.mp3" or "/song.mp3".
// ---------------------------------------------------------------
void loadTracks() {
  trackCount = 0;
  File root = SD.open("/");
  if (!root) {
    Serial.println("Failed to open root");
    return;
  }

  while (trackCount < MAX_TRACKS) {
    File entry = root.openNextFile();
    if (!entry) break;

    if (!entry.isDirectory()) {
      String name = entry.name();
      String lower = name;
      lower.toLowerCase();
      if (lower.endsWith(".mp3")) {
        if (!name.startsWith("/")) name = "/" + name;
        tracks[trackCount++] = name;
      }
    }
    entry.close();
  }
  root.close();

  Serial.print("Found ");
  Serial.print(trackCount);
  Serial.println(" tracks");
}

// ---------------------------------------------------------------
// Start playing a specific track index. Tears down any existing
// decoder + file first so we get a clean state every time.
// ---------------------------------------------------------------
void playTrack(int index) {
  if (trackCount == 0) return;
  if (index < 0 || index >= trackCount) return;

  stopPlayback();

  Serial.print("Playing: ");
  Serial.println(tracks[index]);

  file = new AudioFileSourceSD(tracks[index].c_str());
  mp3  = new AudioGeneratorMP3();

  if (!mp3->begin(file, out)) {
    Serial.println("Decoder failed to start");
    stopPlayback();
    isPlaying = false;
    return;
  }
  isPlaying = true;
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  // --- Init SD over SPI ---
  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS)) {
    Serial.println("SD card failed!");
    return;
  }
  Serial.println("SD card OK");

  // --- Init I2S output ---
  // Both MAX98357A chips currently share DIN/BCK/LCK with GAIN_SLOT
  // floating, so they each output (L+R)/2 mono. See notes in chat
  // re: stereo routing.
  out = new AudioOutputI2S();
  out->SetPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
  out->SetGain(0.5);

  loadTracks();

  if (trackCount > 0) {
    playTrack(0);
  } else {
    Serial.println("No tracks on SD card");
  }

  Serial.println("Commands: p=play/pause, n=next");
}

void loop() {
  // --- Serial control ---
  if (Serial.available()) {
    char cmd = Serial.read();
    if (cmd == 'p') {
      isPlaying = !isPlaying;
      Serial.println(isPlaying ? "Playing" : "Paused");
    } else if (cmd == 'n') {
      if (trackCount > 0) {
        currentTrack = (currentTrack + 1) % trackCount;
        playTrack(currentTrack);
      }
    }
  }

  // --- Audio pump ---
  // Guard against no tracks / no decoder before touching mp3->loop().
  if (isPlaying && mp3 && mp3->isRunning()) {
    if (!mp3->loop()) {
      // Track finished -> advance.
      if (trackCount > 0) {
        currentTrack = (currentTrack + 1) % trackCount;
        playTrack(currentTrack);
      } else {
        stopPlayback();
        isPlaying = false;
      }
    }
  }
}
