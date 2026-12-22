// ============================================================================
// arm_logic.h - logika sudut siku (tanpa ketergantungan Arduino)
//
// Dipakai oleh arm_tilt.ino dan diuji di komputer (host) dengan data simulasi.
//
// Model fisik:
//   * Dua MPU6050 dipasang dengan orientasi SAMA di sisi luar lengan atas dan
//     lengan bawah. Sumbu engsel (sumbu medio-lateral) = HINGE (default Z).
//   * Kemiringan tiap segmen di bidang sagital dihitung dari gravitasi
//     (akselerometer) dan digabung dengan gyro memakai complementary filter.
//   * Sudut siku = selisih kemiringan lengan bawah dan lengan atas, relatif
//     terhadap pose kalibrasi (lengan lurus menggantung).
//
// Tanda sudut: akselerometer mengukur vektor "atas". Jika sensor berputar +phi
// di sumbu engsel (kaidah tangan kanan), vektor atas di bingkai sensor berputar
// -phi, maka sudut akselerometer = atan2(-q, p). Gyro sumbu engsel positif
// menambah sudut. Keduanya konsisten.
// ============================================================================
#pragma once

#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace arm {

static const float RAD2DEG = 57.29577951308232f;

struct Vec3 {
  float x, y, z;
};

enum HingeAxis { HINGE_X = 0, HINGE_Y = 1, HINGE_Z = 2 };

inline float wrap180(float a) {
  a = fmodf(a + 180.0f, 360.0f);
  if (a <= 0.0f) a += 360.0f;
  return a - 180.0f;
}

inline float clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

// Komponen akselerometer di bidang tegak lurus sumbu engsel (p, q), urutan siklik.
inline void inPlane(const Vec3& a, HingeAxis h, float& p, float& q) {
  switch (h) {
    case HINGE_X: p = a.y; q = a.z; break;
    case HINGE_Y: p = a.z; q = a.x; break;
    default:      p = a.x; q = a.y; break;
  }
}

inline float gyroAbout(const Vec3& g, HingeAxis h) {
  switch (h) {
    case HINGE_X: return g.x;
    case HINGE_Y: return g.y;
    default:      return g.z;
  }
}

// Sudut dari akselerometer (derajat). valid = false jika data tidak bisa dipercaya
// (ada percepatan linear besar, atau engsel hampir vertikal).
inline float accelAngle(const Vec3& a, HingeAxis h, bool& valid) {
  float p, q;
  inPlane(a, h, p, q);
  const float mag = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
  const float inpl = sqrtf(p * p + q * q);
  valid = (fabsf(mag - 1.0f) < 0.25f) && (inpl > 0.30f);
  return atan2f(-q, p) * RAD2DEG;
}

// ----------------------------------------------------------------------------
// Complementary filter satu sumbu
// ----------------------------------------------------------------------------
class TiltFilter {
 public:
  TiltFilter() : theta_(0.0f), init_(false) {}

  void reset(float theta) {
    theta_ = wrap180(theta);
    init_ = true;
  }

  // acc dalam g, gyro_dps = laju sudut di sumbu engsel (sudah dikurangi bias).
  float update(const Vec3& acc, HingeAxis h, float gyro_dps, float dt) {
    bool valid = false;
    const float thAcc = accelAngle(acc, h, valid);

    if (!init_) {
      if (valid) {
        theta_ = thAcc;
        init_ = true;
      }
      return theta_;
    }

    theta_ = wrap180(theta_ + gyro_dps * dt);
    if (valid) {
      const float k = dt / (TAU + dt);
      theta_ = wrap180(theta_ + k * wrap180(thAcc - theta_));
    }
    return theta_;
  }

  float angle() const { return theta_; }

 private:
  static constexpr float TAU = 0.5f;  // detik; gyro dominan, akselerometer mengoreksi drift
  float theta_;
  bool init_;
};

// ----------------------------------------------------------------------------
// Penghitung repetisi dan rentang gerak (ROM)
// ----------------------------------------------------------------------------
class RepCounter {
 public:
  enum State { REP_IDLE = 0, REP_RISING = 1, REP_TOP = 2, REP_LOWERING = 3 };

  RepCounter() : lo(30.0f), hi(90.0f) { reset(); }

  float lo;  // di bawah ini = lengan dianggap lurus (posisi awal)
  float hi;  // di atas ini = tekukan dianggap cukup untuk dihitung

  void reset() {
    state_ = REP_IDLE;
    reps_ = 0;
    lastRom_ = avgRom_ = 0.0f;
    lastUpMs_ = lastDownMs_ = 0;
    lastPeakW_ = 0.0f;
    sessMin_ = 1000.0f;
    sessMax_ = -1000.0f;
    repMin_ = 1000.0f;
    peak_ = 0.0f;
    repPeakW_ = 0.0f;
    tStart_ = tPeak_ = 0;
    sumRom_ = 0.0f;
    seen_ = false;
  }

  // Mengembalikan true saat satu repetisi selesai.
  bool update(float angle, float omega, uint32_t t_ms) {
    if (angle < sessMin_) sessMin_ = angle;
    if (angle > sessMax_) sessMax_ = angle;

    if (!seen_) {
      seen_ = true;
      repMin_ = angle;
    }
    if (state_ != REP_IDLE) {
      const float aw = fabsf(omega);
      if (aw > repPeakW_) repPeakW_ = aw;
    }

    switch (state_) {
      case REP_IDLE:
        if (angle < repMin_) repMin_ = angle;
        if (angle >= lo) {
          state_ = REP_RISING;
          tStart_ = t_ms;
          repPeakW_ = 0.0f;
        }
        break;

      case REP_RISING:
        if (angle >= hi) {
          state_ = REP_TOP;
          peak_ = angle;
          tPeak_ = t_ms;
        } else if (angle < lo) {
          state_ = REP_IDLE;  // tekukan tidak cukup dalam: tidak dihitung
          repMin_ = angle;
        }
        break;

      case REP_TOP:
        if (angle > peak_) {
          peak_ = angle;
          tPeak_ = t_ms;
        }
        if (angle < hi - HYST) state_ = REP_LOWERING;
        break;

      case REP_LOWERING:
        if (angle >= hi) {
          state_ = REP_TOP;
          if (angle > peak_) {
            peak_ = angle;
            tPeak_ = t_ms;
          }
        } else if (angle < lo) {
          reps_++;
          lastRom_ = peak_ - repMin_;
          sumRom_ += lastRom_;
          avgRom_ = sumRom_ / (float)reps_;
          lastUpMs_ = tPeak_ - tStart_;
          lastDownMs_ = t_ms - tPeak_;
          lastPeakW_ = repPeakW_;
          state_ = REP_IDLE;
          repMin_ = angle;
          return true;
        }
        break;
    }
    return false;
  }

  uint16_t reps() const { return reps_; }
  float lastRom() const { return lastRom_; }
  float avgRom() const { return avgRom_; }
  uint32_t lastUpMs() const { return lastUpMs_; }
  uint32_t lastDownMs() const { return lastDownMs_; }
  float lastPeakW() const { return lastPeakW_; }
  float sessMin() const { return sessMin_ > sessMax_ ? 0.0f : sessMin_; }
  float sessMax() const { return sessMin_ > sessMax_ ? 0.0f : sessMax_; }
  State state() const { return state_; }

 private:
  static constexpr float HYST = 10.0f;
  State state_;
  uint16_t reps_;
  float lastRom_, avgRom_, sumRom_;
  uint32_t lastUpMs_, lastDownMs_;
  float lastPeakW_, repPeakW_;
  float sessMin_, sessMax_, repMin_, peak_;
  uint32_t tStart_, tPeak_;
  bool seen_;
};

// ----------------------------------------------------------------------------
// Satu sampel keluaran (disimpan di ring buffer, dikirim ke browser)
// ----------------------------------------------------------------------------
struct Sample {
  uint32_t t_ms;
  int16_t e10;  // sudut siku, 0.1 derajat
  int16_t u10;  // sudut lengan atas terhadap vertikal, 0.1 derajat
  int16_t w;    // kecepatan sudut siku, derajat/detik
};

inline void appendf(char* buf, size_t cap, size_t& n, const char* fmt, ...) {
  if (n >= cap) return;
  va_list ap;
  va_start(ap, fmt);
  const int r = vsnprintf(buf + n, cap - n, fmt, ap);
  va_end(ap);
  if (r < 0) return;
  n += (size_t)r;
  if (n >= cap) n = cap - 1;
}

// ----------------------------------------------------------------------------
// Mesin utama
// ----------------------------------------------------------------------------
class Engine {
 public:
  enum { RING = 256, MAX_PER_REPLY = 128, CAL_SAMPLES = 150 };
  enum CalState { CAL_IDLE = 0, CAL_RUNNING = 1, CAL_FAILED = 3 };

  Engine()
      : hinge_(HINGE_Z), biasU_(0), biasF_(0), offU_(0), offF_(0), sign_(1),
        signLocked_(false), calibrated_(false), calState_(CAL_IDLE), calN_(0),
        wLp_(0), head_(0), lastT_(0), first_(true), rateCount_(0), rateT0_(0),
        fs_(0), haveU_(false), haveF_(false), elbow_(0), upperAbs_(0) {
    memset(ring_, 0, sizeof(ring_));
    memset(&cu_, 0, sizeof(cu_));
    memset(&cf_, 0, sizeof(cf_));
  }

  void setHinge(HingeAxis h) { hinge_ = h; }

  // ---- perintah dari dashboard ----
  void startCalibration() {
    memset(&cu_, 0, sizeof(cu_));
    memset(&cf_, 0, sizeof(cf_));
    calN_ = 0;
    calState_ = CAL_RUNNING;
  }
  void resetReps() { rep_.reset(); }
  void invertSign() {
    sign_ = -sign_;
    signLocked_ = true;
  }
  void setThresholds(float lo, float hi) {
    lo = clampf(lo, 5.0f, 80.0f);
    hi = clampf(hi, lo + 20.0f, 170.0f);
    rep_.lo = lo;
    rep_.hi = hi;
  }

  // ---- dipanggil tiap tick sensor (kira-kira 100 Hz) ----
  // Lengan bawah (F) wajib ada. Lengan atas (U) opsional: bila tidak ada,
  // lengan atas dianggap diam (mode satu sensor).
  void feed(const Vec3& accU, const Vec3& gyrU, bool haveU,
            const Vec3& accF, const Vec3& gyrF, bool haveF, uint32_t t_ms) {
    haveU_ = haveU;
    haveF_ = haveF;
    if (!haveF) return;

    float dt = first_ ? 0.01f : (float)(t_ms - lastT_) * 0.001f;
    dt = clampf(dt, 0.002f, 0.05f);
    first_ = false;
    lastT_ = t_ms;

    const float gU = haveU ? gyroAbout(gyrU, hinge_) : 0.0f;
    const float gF = gyroAbout(gyrF, hinge_);

    if (calState_ == CAL_RUNNING) {
      accumulate(cf_, accF, gF);
      if (haveU) accumulate(cu_, accU, gU);
      if (++calN_ >= CAL_SAMPLES) finishCalibration();
    }

    const float thU = haveU ? fu_.update(accU, hinge_, gU - biasU_, dt) : 0.0f;
    const float thF = ff_.update(accF, hinge_, gF - biasF_, dt);

    const float dF = calibrated_ ? wrap180(thF - offF_) : thF;
    const float dU = haveU ? (calibrated_ ? wrap180(thU - offU_) : thU) : 0.0f;

    elbow_ = sign_ * wrap180(dF - dU);
    upperAbs_ = sign_ * dU;

    // Tanda otomatis: siku tidak mungkin menekuk jauh ke arah negatif.
    if (calibrated_ && !signLocked_ && fabsf(elbow_) > 30.0f) {
      if (elbow_ < 0.0f) {
        sign_ = -sign_;
        elbow_ = -elbow_;
        upperAbs_ = -upperAbs_;
      }
      signLocked_ = true;
    }

    const float wRaw = sign_ * ((gF - biasF_) - (haveU ? (gU - biasU_) : 0.0f));
    wLp_ += (wRaw - wLp_) * (dt / (0.05f + dt));

    if (calibrated_) rep_.update(elbow_, wLp_, t_ms);

    Sample& s = ring_[head_ % RING];
    s.t_ms = t_ms;
    s.e10 = (int16_t)lroundf(clampf(elbow_, -3000.0f, 3000.0f) * 10.0f);
    s.u10 = (int16_t)lroundf(clampf(upperAbs_, -3000.0f, 3000.0f) * 10.0f);
    s.w = (int16_t)lroundf(clampf(wLp_, -32000.0f, 32000.0f));
    head_++;

    rateCount_++;
    if (t_ms - rateT0_ >= 1000) {
      fs_ = rateCount_;
      rateCount_ = 0;
      rateT0_ = t_ms;
    }
  }

  // ---- akses nilai ----
  float elbow() const { return elbow_; }
  float upperAbs() const { return upperAbs_; }
  float omega() const { return wLp_; }
  bool calibrated() const { return calibrated_; }
  CalState calState() const { return (CalState)calState_; }
  const RepCounter& rep() const { return rep_; }
  uint32_t head() const { return head_; }

  // ---- JSON untuk /api?s=<seq terakhir yang dimiliki klien> ----
  size_t buildJson(char* buf, size_t cap, uint32_t since, uint32_t nowMs) const {
    size_t n = 0;
    int flags = 0;  // 1 = ada sampel terlewat, 2 = ESP32 restart
    if (since > head_) {
      flags = 2;
      since = head_ > 50 ? head_ - 50 : 0;
    }
    if (head_ - since > (uint32_t)RING) {
      flags = flags ? flags : 1;
      since = head_ - RING;
    }
    if (head_ - since > (uint32_t)MAX_PER_REPLY) {
      flags = flags ? flags : 1;
      since = head_ - MAX_PER_REPLY;
    }

    const RepCounter& r = rep_;
    appendf(buf, cap, n,
            "{\"q\":%lu,\"g\":%d,\"t\":%lu,\"cs\":%d,\"cd\":%d,\"su\":%d,\"sf\":%d,"
            "\"sg\":%d,\"lo\":%d,\"hi\":%d,\"rp\":%u,\"rs\":%d,\"rom\":%d,\"ar\":%d,"
            "\"mn\":%d,\"mx\":%d,\"up\":%lu,\"dn\":%lu,\"pw\":%d,\"fs\":%u,\"d\":[",
            (unsigned long)head_, flags, (unsigned long)nowMs, (int)calState_,
            calibrated_ ? 1 : 0, haveU_ ? 1 : 0, haveF_ ? 1 : 0, sign_,
            (int)lroundf(r.lo), (int)lroundf(r.hi), (unsigned)r.reps(), (int)r.state(),
            (int)lroundf(r.lastRom() * 10.0f), (int)lroundf(r.avgRom() * 10.0f),
            (int)lroundf(r.sessMin() * 10.0f), (int)lroundf(r.sessMax() * 10.0f),
            (unsigned long)r.lastUpMs(), (unsigned long)r.lastDownMs(),
            (int)lroundf(r.lastPeakW()), (unsigned)fs_);

    for (uint32_t i = since + 1; i <= head_; ++i) {
      const Sample& s = ring_[(i - 1) % RING];
      appendf(buf, cap, n, "%s[%lu,%d,%d,%d]", i == since + 1 ? "" : ",",
              (unsigned long)s.t_ms, (int)s.e10, (int)s.u10, (int)s.w);
    }
    appendf(buf, cap, n, "]}");
    return n;
  }

 private:
  struct CalAcc {
    float sumG, sumC, sumS;
    int n;
    int moved;
  };

  void accumulate(CalAcc& c, const Vec3& acc, float g) {
    bool valid = false;
    const float th = accelAngle(acc, hinge_, valid);
    c.sumG += g;
    if (fabsf(g) > 20.0f) c.moved++;
    if (valid) {
      c.sumC += cosf(th / RAD2DEG);
      c.sumS += sinf(th / RAD2DEG);
      c.n++;
    }
  }

  void finishCalibration() {
    const bool needU = haveU_;
    const bool okF = cf_.n > CAL_SAMPLES * 0.7f && cf_.moved < CAL_SAMPLES * 0.15f;
    const bool okU = !needU || (cu_.n > CAL_SAMPLES * 0.7f && cu_.moved < CAL_SAMPLES * 0.15f);
    if (!okF || !okU) {
      calState_ = CAL_FAILED;  // bergerak / posisi tidak valid: ulangi
      return;
    }

    biasF_ = cf_.sumG / (float)CAL_SAMPLES;
    offF_ = atan2f(cf_.sumS, cf_.sumC) * RAD2DEG;
    ff_.reset(offF_);
    if (needU) {
      biasU_ = cu_.sumG / (float)CAL_SAMPLES;
      offU_ = atan2f(cu_.sumS, cu_.sumC) * RAD2DEG;
      fu_.reset(offU_);
    } else {
      biasU_ = offU_ = 0.0f;
    }
    calibrated_ = true;
    calState_ = CAL_IDLE;
    wLp_ = 0.0f;
    rep_.reset();
  }

  HingeAxis hinge_;
  TiltFilter fu_, ff_;
  float biasU_, biasF_, offU_, offF_;
  int sign_;
  bool signLocked_;
  bool calibrated_;
  uint8_t calState_;
  int calN_;
  CalAcc cu_, cf_;
  float wLp_;
  RepCounter rep_;
  Sample ring_[RING];
  uint32_t head_;
  uint32_t lastT_;
  bool first_;
  uint32_t rateCount_, rateT0_;
  uint32_t fs_;
  bool haveU_, haveF_;
  float elbow_, upperAbs_;
};

}  // namespace arm