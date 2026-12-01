import os
import sys
import time
import base64
import tempfile
import threading
import subprocess
import io

if not getattr(sys, "frozen", False):
    for mod, pkg in {"serial": "pyserial", "win32com": "pywin32"}.items():
        try:
            __import__(mod)
        except ImportError:
            print(f"[*] Đang cài đặt thư viện {pkg}...")
            subprocess.check_call([sys.executable, "-m", "pip", "install", pkg])

import serial
import serial.tools.list_ports
import pythoncom
import win32com.client

BAUD_RATE = 460800
IMG_W = 158
IMG_H = 126
ESP_VIDS = {0x303A, 0x1A86, 0x10C4}

def find_device_port():
    # Robust C3 detection: avoid toggling DTR/RTS (which may reset the board),
    # allow boot time, and retry the newline handshake several times.
    ports = list(serial.tools.list_ports.comports())
    if not ports:
        print("[!] Chưa có cổng Serial. Tự quét lại...")
        return None

    print("[*] Đang tự nhận diện ESP32-C3 Bridge qua handshake...")
    for p in ports:
        print(f"[*] Thử {p.device} | {p.description}")
        probe = None
        try:
            probe = serial.Serial()
            probe.port = p.device
            probe.baudrate = BAUD_RATE
            probe.timeout = 0.35
            probe.write_timeout = 2.5
            probe.xonxoff = False
            probe.rtscts = False
            probe.dsrdtr = False
            # Set control lines before opening, where supported.
            probe.dtr = False
            probe.rts = False
            probe.open()
            try:
                probe.dtr = False
                probe.rts = False
            except Exception:
                pass
            # C3 may reboot when the COM port is opened by some USB-UART drivers.
            time.sleep(2.0)
            probe.reset_input_buffer()
            for attempt in range(1, 4):
                probe.write(b"HELLO?\n")
                probe.flush()
                deadline = time.time() + 1.0
                while time.time() < deadline:
                    reply = probe.readline().decode("utf-8", errors="ignore").strip()
                    if reply == "BRIDGE:C3:ESP32PPT:1":
                        print(f"[+] Xác nhận đúng C3 Bridge tại {p.device}")
                        probe.close()
                        return p.device
                if attempt < 3:
                    time.sleep(0.15)
            print(f"    {p.device}: đã mở được nhưng C3 không phản hồi handshake (baud {BAUD_RATE}).")
        except PermissionError:
            print(f"    {p.device}: COM đang bị chiếm (Access Denied). Đóng Serial Monitor/Bridge khác.")
        except serial.SerialTimeoutException:
            print(f"    {p.device}: timeout khi gửi handshake. Có thể firmware không đọc Serial, baud sai hoặc board reset.")
        except Exception as e:
            print(f"    Không mở được {p.device}: {e}")
        finally:
            if probe is not None and probe.is_open:
                try:
                    probe.close()
                except Exception:
                    pass

    print("[!] Không nhận được handshake từ ESP32-C3.")
    print("    Kiểm tra đã nạp firmware C3 45s Optimized tương ứng chưa.")
    print("    Không mở Serial Monitor đồng thời. Nếu C3 reset khi mở COM, thử cáp/driver USB khác.")
    return None

def extract_shape_text(shape):
    texts = []
    try:
        if shape.HasTextFrame and shape.TextFrame.HasText:
            raw = shape.TextFrame.TextRange.Text.strip()
            if raw:
                texts.append(raw.replace("\r", "\n"))
        if shape.HasTable:
            table = shape.Table
            for r in range(1, table.Rows.Count + 1):
                row_items = []
                for c in range(1, table.Columns.Count + 1):
                    cell_txt = table.Cell(r, c).Shape.TextFrame.TextRange.Text.strip()
                    if cell_txt:
                        row_items.append(cell_txt.replace("\r", " "))
                if row_items:
                    texts.append(" | ".join(row_items))
        if shape.Type == 6:
            for i in range(1, shape.GroupItems.Count + 1):
                sub_txt = extract_shape_text(shape.GroupItems(i))
                if sub_txt:
                    texts.append(sub_txt)
    except Exception:
        pass
    return "\n".join(texts)

def extract_slide_title(slide):
    text = extract_slide_text(slide)
    for line in text.splitlines():
        line = line.strip()
        if line:
            return line[:90]
    return "(Không có tiêu đề)"

def extract_slide_text(slide):
    all_texts = []
    try:
        for i in range(1, slide.Shapes.Count + 1):
            t = extract_shape_text(slide.Shapes(i))
            if t:
                all_texts.append(t)
    except Exception:
        pass
    return "\n".join(all_texts).strip()

class PowerPointBridge:
    def __init__(self, ser):
        self.ser = ser
        self.running = True
        self.lock = threading.Lock()
        self.last_slide_signature = None
        self.last_com_error = ""
        self.last_status_print = 0
        self.last_status = ""

    def send_line(self, line_str):
        with self.lock:
            try:
                self.ser.write((line_str + "\n").encode("ascii"))
            except Exception as e:
                print(f"[!] Lỗi gửi dữ liệu: {e}")

    def get_ppt_app(self):
        try:
            return win32com.client.GetActiveObject("PowerPoint.Application")
        except Exception as e:
            self.last_com_error = str(e)
            return None

    def print_status(self, status):
        now = time.time()
        if status != self.last_status or now - self.last_status_print >= 3:
            print(status, flush=True)
            self.last_status = status
            self.last_status_print = now

    def execute_ppt_command(self, cmd):
        pythoncom.CoInitialize()
        try:
            app = self.get_ppt_app()
            if not app:
                return
            if app.SlideShowWindows.Count > 0:
                view = app.SlideShowWindows(1).View
                if cmd == "NEXT":
                    view.Next()
                elif cmd == "PREV":
                    view.Previous()
            elif app.Windows.Count > 0:
                pres = app.ActivePresentation
                curr_idx = app.ActiveWindow.View.Slide.SlideIndex
                if cmd == "NEXT" and curr_idx < pres.Slides.Count:
                    app.ActiveWindow.View.GotoSlide(curr_idx + 1)
                elif cmd == "PREV" and curr_idx > 1:
                    app.ActiveWindow.View.GotoSlide(curr_idx - 1)
        except Exception as e:
            print(f"[!] Không thể chuyển slide: {e}")
        finally:
            pythoncom.CoUninitialize()

    def serial_reader_loop(self):
        while self.running:
            try:
                if self.ser.in_waiting:
                    line = self.ser.readline().decode("utf-8", errors="ignore").strip()
                    if line == "CMD:NEXT":
                        print("[->] Tay cầm: Slide TIẾP THEO")
                        self.execute_ppt_command("NEXT")
                    elif line == "CMD:PREV":
                        print("[<-] Tay cầm: Slide TRƯỚC ĐÓ")
                        self.execute_ppt_command("PREV")
                    elif line.startswith("DBG:C3"):
                        print("[DIAG] " + line, flush=True)
                else:
                    time.sleep(0.01)
            except Exception:
                time.sleep(0.1)

    def sync_loop(self):
        pythoncom.CoInitialize()
        last_ping = 0
        last_dashboard = 0
        presentation_started = time.time()
        last_presentation_key = None
        slide_started = time.time()
        try:
            while self.running:
                now = time.time()
                if now - last_ping > 1.2:
                    self.send_line("P")
                    last_ping = now

                app = self.get_ppt_app()
                current_slide = None
                pres = None

                if app:
                    try:
                        if app.SlideShowWindows.Count > 0:
                            current_slide = app.SlideShowWindows(1).View.Slide
                            pres = app.SlideShowWindows(1).Presentation
                        elif app.Windows.Count > 0:
                            current_slide = app.ActiveWindow.View.Slide
                            pres = app.ActivePresentation
                        else:
                            self.print_status("[!] PowerPoint da tim thay qua COM, nhung chua co presentation/window active.")
                    except Exception as e:
                        current_slide = None
                        self.print_status(f"[!] COM tim thay PowerPoint nhung khong doc duoc slide: {e}")
                else:
                    err = self.last_com_error or "khong co chi tiet loi"
                    self.print_status("[!] KHONG tim thay PowerPoint qua COM. Hay mo presentation, bat Slide Show, va chay bridge cung quyen (khong Run as administrator). Loi COM: " + err)

                if current_slide is not None and pres is not None:
                    curr_idx = current_slide.SlideIndex
                    total_slides = pres.Slides.Count
                    sig = f"{pres.Name}_{current_slide.SlideID}_{curr_idx}_{total_slides}"
                    if sig != self.last_slide_signature:
                        self.last_slide_signature = sig
                        slide_started = time.time()
                        if last_presentation_key != pres.Name:
                            last_presentation_key = pres.Name
                            presentation_started = time.time()
                        print(f"[*] Dashboard: slide {curr_idx}/{total_slides} (text-only; bỏ truyền ảnh)")

                    # Minimal payload: only current slide index and total.
                    # No image capture, notes extraction, titles, or slide cache.
                    dashboard = f"INDEX={curr_idx}\nTOTAL={total_slides}"
                    if now - last_dashboard >= 0.25:
                        text_b64 = base64.b64encode(dashboard.encode("ascii")).decode("ascii")
                        self.send_line(f"T:{text_b64}")
                        last_dashboard = now

                time.sleep(0.15)
        finally:
            pythoncom.CoUninitialize()

def main():
    os.system("title PowerPoint Wireless Remote Bridge")
    print("====================================================")
    print("   HE THONG DIEU KHIEN POWERPOINT - DASHBOARD       ")
    print("====================================================")

    ser = None
    while ser is None:
        port = find_device_port()
        if not port:
            print("[!] Chưa tìm thấy thiết bị kết nối máy tính. Đang quét lại sau 2 giây...")
            time.sleep(2)
            continue
        try:
            ser = serial.Serial(port, BAUD_RATE, timeout=0.1, write_timeout=8)
            print(f"[+] Đã kết nối Serial: {port} ({BAUD_RATE} baud)")
            print("[*] Đang gửi Ping và chờ PowerPoint đang mở...")
        except serial.SerialException:
            print(f"[!] Cổng {port} của thiết bị kết nối máy tính đang bận. Thử lại sau 2 giây...")
            time.sleep(2)

    time.sleep(0.5)
    bridge = PowerPointBridge(ser)
    rx_thread = threading.Thread(target=bridge.serial_reader_loop, daemon=True)
    rx_thread.start()

    try:
        bridge.sync_loop()
    except KeyboardInterrupt:
        print("\n[*] Đã dừng chương trình.")
        bridge.running = False
        ser.close()

if __name__ == "__main__":
    main()
