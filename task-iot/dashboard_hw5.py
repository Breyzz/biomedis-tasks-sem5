#!/usr/bin/env python3
"""
IBESLab HW5 - Dashboard ECG real-time (Python + paho-mqtt + matplotlib)

Fitur
  1. Monitoring   : plot ECG bergerak (jendela 10 s) + penanda puncak R
  2. Pengolahan   : deteksi puncak R, BPM dari interval R-R, SDNN,
                    statistik berjalan (mean, std, min, max, Vpp)
  3. Penyimpanan  : semua sampel yang diterima disimpan ke CSV
  4. Kontrol      : tombol Pause/Resume, HR -/+, Gain -/+, Reset
                    (dikirim ke ESP32 lewat topik .../cmd)

Format paket dari ESP32 (little-endian, 4 + 2*BATCH byte):
    float32  ts_sec              waktu sampel pertama (detik)
    int16    samples[BATCH]      ECG dalam mikrovolt

Jalankan:
    python dashboard_hw5.py --id 101052400007
"""

from __future__ import annotations

import argparse
import csv
import json
import sys
import threading
import time
import uuid
from collections import deque
from datetime import datetime
from pathlib import Path

import numpy as np

# ----------------------------------------------------------------------------
# Parameter yang harus sama dengan hw5.ino
# ----------------------------------------------------------------------------
FS = 100                        # Hz
BATCH = 25                      # sampel per paket
BYTES_PER_PKT = 4 + 2 * BATCH   # float32 + BATCH x int16

HR_MIN, HR_MAX = 40, 180
GAIN_MIN, GAIN_MAX = 0.25, 4.0


# ============================================================================
# 1. Dekode paket
# ============================================================================

def decode_packet(data: bytes):
    """Kembalikan (t_detik, ecg_mV) atau None kalau paket rusak/tidak lengkap."""
    if len(data) != BYTES_PER_PKT:
        return None

    # ts0: waktu sampel pertama (detik sejak perangkat menyala)
    ts0 = float(np.frombuffer(data, dtype="<f4", count=1, offset=0)[0])

    # BATCH x int16 (uV) -> float32 mV
    batch_uv = np.frombuffer(data, dtype="<i2", count=BATCH, offset=4)
    y_mv = batch_uv.astype(np.float32) / 1000.0

    t = ts0 + np.arange(BATCH, dtype=np.float64) / FS
    return t, y_mv


# ============================================================================
# 2. Pengolahan data
# ============================================================================

def detect_r_peaks(y, fs=FS, rel_thr=0.5, refractory_s=0.30, min_amp_mv=0.10):
    """Indeks puncak R: maksimum lokal di atas rel_thr x puncak tertinggi,
    dengan jeda minimum (refractory) antar puncak."""
    y = np.asarray(y, dtype=np.float64)
    if len(y) < 3:
        return np.array([], dtype=int)

    yc = y - np.median(y)
    top = yc.max()
    if top < min_amp_mv:               # sinyal terlalu kecil / datar
        return np.array([], dtype=int)

    thr = rel_thr * top
    is_peak = (yc[1:-1] > yc[:-2]) & (yc[1:-1] >= yc[2:]) & (yc[1:-1] > thr)
    cand = np.flatnonzero(is_peak) + 1

    min_gap = int(refractory_s * fs)
    peaks = []
    for i in cand:
        if peaks and i - peaks[-1] < min_gap:
            if yc[i] > yc[peaks[-1]]:  # dua kandidat berdekatan: ambil yang lebih tinggi
                peaks[-1] = i
        else:
            peaks.append(i)
    return np.asarray(peaks, dtype=int)


def heart_rate_metrics(t, y):
    """Kembalikan (indeks_puncak, bpm, rr_mean_ms, sdnn_ms); None bila belum cukup."""
    idx = detect_r_peaks(y)
    if len(idx) < 3:
        return idx, None, None, None

    rr = np.diff(np.asarray(t)[idx])
    rr = rr[(rr >= 0.25) & (rr <= 2.0)]          # 30-240 BPM
    if len(rr) < 2:
        return idx, None, None, None

    recent = rr[-6:]                              # responsif terhadap perubahan HR
    bpm = 60.0 / recent.mean()
    sdnn_ms = float(rr.std(ddof=1) * 1000.0)
    return idx, float(bpm), float(recent.mean() * 1000.0), sdnn_ms


def window_stats(y):
    y = np.asarray(y, dtype=np.float64)
    return {
        "mean": float(y.mean()),
        "std": float(y.std()),
        "min": float(y.min()),
        "max": float(y.max()),
        "vpp": float(y.max() - y.min()),
    }


# ============================================================================
# 3. Penyimpanan CSV
# ============================================================================

class CsvLogger:
    def __init__(self, folder: Path):
        folder.mkdir(parents=True, exist_ok=True)
        stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
        self.path = folder / f"hw5-ecg-{stamp}.csv"
        self.enabled = True
        self.rows = 0
        self._fh = open(self.path, "w", newline="", encoding="utf-8")
        self._w = csv.writer(self._fh)
        self._w.writerow(["recv_time", "t_s", "ecg_mV"])

    def write(self, t, y):
        if not self.enabled:
            return
        now = datetime.now().isoformat(timespec="milliseconds")
        for ti, yi in zip(t, y):
            self._w.writerow([now, f"{ti:.3f}", f"{yi:.3f}"])
        self.rows += len(y)
        self._fh.flush()

    def close(self):
        try:
            self._fh.close()
        except Exception:
            pass


# ============================================================================
# 4. Keadaan dashboard (tidak bergantung pada paho / matplotlib -> bisa diuji)
# ============================================================================

class DashboardState:
    def __init__(self, student_id, mac=None, window_s=10.0, csv_dir="."):
        self.student_id = student_id
        self.mac = mac.upper() if mac else None
        self.window_s = window_s
        self.lock = threading.Lock()

        n = int(window_s * FS)
        self.t = deque(maxlen=n)
        self.y = deque(maxlen=n)

        self.packets = 0
        self.bad_packets = 0
        self.lost_packets = 0
        self.expected_ts = None
        self.rx_times = deque(maxlen=20)
        self.status = {"running": 1, "hr": 72, "gain": 1.0}
        self.logger = CsvLogger(Path(csv_dir))
        self.publish_fn = None           # diisi saat MQTT terhubung

    # -- topik ---------------------------------------------------------------
    def cmd_topic(self):
        if self.mac is None:
            return None
        return f"ibeslab/hw5/{self.student_id}/{self.mac}/cmd"

    # -- pesan masuk (dipanggil dari thread MQTT) ----------------------------
    def handle_message(self, topic: str, payload: bytes):
        parts = topic.split("/")
        if len(parts) != 5 or parts[0] != "ibeslab" or parts[1] != "hw5":
            return
        if parts[2] != self.student_id:
            return

        mac = parts[3].strip().upper()
        kind = parts[4]

        with self.lock:
            if self.mac is None:
                self.mac = mac            # kunci ke ESP32 pertama yang terdeteksi
            if mac != self.mac:
                return

            if kind == "status":
                try:
                    self.status.update(json.loads(payload.decode("utf-8")))
                except (ValueError, UnicodeDecodeError):
                    pass
                return

            if kind != "data":
                return

            decoded = decode_packet(bytes(payload))
            if decoded is None:           # buang paket rusak / tidak lengkap
                self.bad_packets += 1
                return
            t, y = decoded

            # deteksi paket hilang / ESP32 restart dari celah waktu
            if self.expected_ts is not None:
                gap = t[0] - self.expected_ts
                if gap > 1.5 / FS:
                    self.lost_packets += int(round(gap * FS / BATCH))
                elif gap < -1.5 / FS:      # ts mundur = perangkat restart
                    self.t.clear()
                    self.y.clear()
            self.expected_ts = t[-1] + 1.0 / FS

            self.t.extend(t.tolist())
            self.y.extend(y.tolist())
            self.packets += 1
            self.rx_times.append(time.monotonic())
            self.logger.write(t, y)

    # -- salinan data untuk GUI ----------------------------------------------
    def snapshot(self):
        with self.lock:
            return {
                "t": np.asarray(self.t, dtype=np.float64),
                "y": np.asarray(self.y, dtype=np.float64),
                "status": dict(self.status),
                "packets": self.packets,
                "bad": self.bad_packets,
                "lost": self.lost_packets,
                "rate": self._rate(),
                "mac": self.mac,
                "rec": self.logger.enabled,
                "rows": self.logger.rows,
                "csv": self.logger.path.name,
            }

    def _rate(self):
        if len(self.rx_times) < 2:
            return 0.0
        span = self.rx_times[-1] - self.rx_times[0]
        return (len(self.rx_times) - 1) / span if span > 0 else 0.0

    # -- kontrol ---------------------------------------------------------------
    def send(self, command: str):
        topic = self.cmd_topic()
        if topic is None or self.publish_fn is None:
            print("Belum ada data dari ESP32; perintah belum bisa dikirim.")
            return False
        self.publish_fn(topic, command)
        print(f"Kirim {command} -> {topic}")
        return True

    def toggle_pause(self):
        running = self.status.get("running", 1)
        self.send("PAUSE" if running else "RESUME")

    def change_hr(self, delta):
        hr = float(self.status.get("hr", 72)) + delta
        self.send(f"HR:{int(min(HR_MAX, max(HR_MIN, hr)))}")

    def scale_gain(self, factor):
        g = float(self.status.get("gain", 1.0)) * factor
        self.send(f"GAIN:{min(GAIN_MAX, max(GAIN_MIN, g)):.2f}")

    def toggle_record(self):
        self.logger.enabled = not self.logger.enabled


# ============================================================================
# 5. Teks panel metrik
# ============================================================================

def format_panel(snap, bpm, rr_ms, sdnn_ms, stats):
    st = snap["status"]
    run = "RUNNING" if st.get("running", 1) else "PAUSED"

    def f(v, fmt):
        return "--" if v is None else format(v, fmt)

    lines = [
        f"ESP32   : {snap['mac'] or 'menunggu...'}",
        f"Status  : {run}",
        f"HR cmd  : {st.get('hr', 72):.0f} BPM   Gain {float(st.get('gain', 1.0)):.2f}x",
        "-" * 32,
        f"BPM (R-R)  : {f(bpm, '.1f')}",
        f"RR rata2   : {f(rr_ms, '.0f')} ms",
        f"SDNN       : {f(sdnn_ms, '.1f')} ms",
        "-" * 32,
    ]
    if stats:
        lines += [
            f"Mean   : {stats['mean']:+.3f} mV",
            f"Std    : {stats['std']:.3f} mV",
            f"Min    : {stats['min']:+.3f} mV",
            f"Max    : {stats['max']:+.3f} mV",
            f"Vpp    : {stats['vpp']:.3f} mV",
        ]
    else:
        lines += ["Mean   : --", "Std    : --", "Min    : --", "Max    : --", "Vpp    : --"]
    lines += [
        "-" * 32,
        f"Paket  : {snap['packets']}   hilang {snap['lost']}   rusak {snap['bad']}",
        f"Laju   : {snap['rate']:.1f} paket/s",
        f"CSV    : {'ON ' if snap['rec'] else 'OFF'} {snap['rows']} baris",
        f"         {snap['csv']}",
    ]
    return "\n".join(lines)


# ============================================================================
# 6. GUI matplotlib
# ============================================================================

class DashboardGUI:
    def __init__(self, state: DashboardState):
        import matplotlib.pyplot as plt
        from matplotlib.animation import FuncAnimation
        from matplotlib.widgets import Button

        self.plt = plt
        self.state = state
        self.bpm_hist = deque(maxlen=120)      # (waktu_monotonic, bpm)
        self._last_hist = 0.0

        self.fig = plt.figure(figsize=(12.5, 7.2))
        self.fig.canvas.manager.set_window_title("IBESLab HW5 - Dashboard ECG")

        self.ax_ecg = self.fig.add_axes([0.07, 0.48, 0.60, 0.44])
        self.ax_bpm = self.fig.add_axes([0.07, 0.26, 0.60, 0.14])
        self.ax_txt = self.fig.add_axes([0.70, 0.20, 0.29, 0.72])
        self.ax_txt.axis("off")

        (self.line_ecg,) = self.ax_ecg.plot([], [], lw=1.2, color="#1f77b4")
        (self.line_peaks,) = self.ax_ecg.plot([], [], "o", ms=6, color="#d62728",
                                              label="puncak R")
        self.ax_ecg.set_xlim(-state.window_s, 0)
        self.ax_ecg.set_ylim(-0.5, 1.2)
        self.ax_ecg.set_xlabel("waktu relatif [s]", labelpad=2)
        self.ax_ecg.set_ylabel("ECG [mV]")
        self.ax_ecg.set_title("ECG real-time")
        self.ax_ecg.grid(alpha=0.3)
        self.ax_ecg.legend(loc="upper left")

        (self.line_bpm,) = self.ax_bpm.plot([], [], lw=1.5, color="#2ca02c")
        self.ax_bpm.set_xlim(-60, 0)
        self.ax_bpm.set_ylim(40, 180)
        self.ax_bpm.set_xlabel("waktu relatif [s] (60 detik terakhir)")
        self.ax_bpm.set_ylabel("BPM")
        self.ax_bpm.grid(alpha=0.3)

        self.txt = self.ax_txt.text(0.0, 1.0, "", va="top", ha="left",
                                    family="monospace", fontsize=9.5,
                                    transform=self.ax_txt.transAxes)

        # tombol kontrol
        def make_button(x, w, label, cb):
            ax = self.fig.add_axes([x, 0.04, w, 0.07])
            b = Button(ax, label)
            b.on_clicked(lambda _evt: cb())
            return b

        self.btn_pause = make_button(0.07, 0.11, "Pause", state.toggle_pause)
        self.btn_hr_dn = make_button(0.20, 0.09, "HR -10", lambda: state.change_hr(-10))
        self.btn_hr_up = make_button(0.31, 0.09, "HR +10", lambda: state.change_hr(+10))
        self.btn_g_dn = make_button(0.42, 0.10, "Gain x0.8", lambda: state.scale_gain(0.8))
        self.btn_g_up = make_button(0.54, 0.10, "Gain x1.25", lambda: state.scale_gain(1.25))
        self.btn_rec = make_button(0.66, 0.10, "Rec: ON", state.toggle_record)
        self.btn_reset = make_button(0.78, 0.10, "Reset", lambda: state.send("RESET"))

        self.anim = FuncAnimation(self.fig, self.update, interval=100,
                                  cache_frame_data=False)

    def update(self, _frame=None):
        snap = self.state.snapshot()
        t, y = snap["t"], snap["y"]

        stats = bpm = rr_ms = sdnn_ms = None
        idx = np.array([], dtype=int)

        if len(y) >= 2:
            stats = window_stats(y)
            idx, bpm, rr_ms, sdnn_ms = heart_rate_metrics(t, y)

            x = t - t[-1]
            self.line_ecg.set_data(x, y)
            self.line_peaks.set_data(x[idx], y[idx])

            lo, hi = stats["min"], stats["max"]
            pad = max(0.1, 0.15 * (hi - lo))
            self.ax_ecg.set_ylim(lo - pad, hi + pad)

        now = time.monotonic()
        if bpm is not None and now - self._last_hist >= 1.0:
            self.bpm_hist.append((now, bpm))
            self._last_hist = now
        if self.bpm_hist:
            hx = np.array([h[0] - now for h in self.bpm_hist])
            hy = np.array([h[1] for h in self.bpm_hist])
            self.line_bpm.set_data(hx, hy)

        running = snap["status"].get("running", 1)
        self.btn_pause.label.set_text("Pause" if running else "Resume")
        self.btn_rec.label.set_text("Rec: ON" if snap["rec"] else "Rec: OFF")
        self.txt.set_text(format_panel(snap, bpm, rr_ms, sdnn_ms, stats))
        return self.line_ecg, self.line_peaks, self.line_bpm, self.txt

    def show(self):
        self.plt.show()


# ============================================================================
# 7. MQTT
# ============================================================================

def make_client():
    import paho.mqtt.client as mqtt

    cid = f"hw5-dash-{uuid.uuid4().hex[:8]}"
    try:                                   # paho-mqtt >= 2.0
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=cid)
    except AttributeError:                 # paho-mqtt 1.x
        return mqtt.Client(client_id=cid)


def start_mqtt(state: DashboardState, broker: str, port: int):
    client = make_client()
    data_topic = f"ibeslab/hw5/{state.student_id}/{state.mac or '+'}/data"
    status_topic = f"ibeslab/hw5/{state.student_id}/{state.mac or '+'}/status"

    def on_connect(client, userdata, flags, rc, *extra):
        if rc == 0:
            client.subscribe([(data_topic, 0), (status_topic, 0)])
            print(f"Terhubung ke {broker}:{port}; subscribe {data_topic}")
        else:
            print(f"Koneksi MQTT gagal: {rc}")

    def on_message(client, userdata, msg):
        state.handle_message(msg.topic, msg.payload)

    client.on_connect = on_connect
    client.on_message = on_message
    state.publish_fn = lambda topic, text: client.publish(topic, text, qos=0)

    client.connect(broker, port, keepalive=30)
    client.loop_start()
    return client


# ============================================================================
# main
# ============================================================================

def main():
    ap = argparse.ArgumentParser(description="IBESLab HW5 ECG dashboard")
    ap.add_argument("--id", default="101052400007", help="STUDENT_ID di hw5.ino")
    ap.add_argument("--mac", default=None, help="efuse MAC ESP32 (opsional)")
    ap.add_argument("--broker", default="10.21.72.3")
    ap.add_argument("--port", type=int, default=1883)
    ap.add_argument("--window", type=float, default=10.0, help="jendela plot [s]")
    ap.add_argument("--csv-dir", default=".", help="folder penyimpanan CSV")
    args = ap.parse_args()

    state = DashboardState(args.id, args.mac, args.window, args.csv_dir)

    try:
        client = start_mqtt(state, args.broker, args.port)
    except OSError as exc:
        print(f"ERROR: tidak bisa terhubung ke {args.broker}:{args.port}: {exc}")
        return 1

    print(f"Menyimpan data ke {state.logger.path}")
    gui = DashboardGUI(state)
    try:
        gui.show()
    finally:
        client.loop_stop()
        client.disconnect()
        state.logger.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
