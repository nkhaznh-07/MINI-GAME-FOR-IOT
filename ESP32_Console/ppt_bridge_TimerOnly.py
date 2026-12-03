# CẦU NỐI POWERPOINT (Windows) — USB Serial và PowerPoint COM.
# Tkinter chạy luồng chính; Serial/COM chạy luồng nền.
# C3 phải chạy firmware tương ứng, tốc độ Serial 460800.

import os
import sys
import time
import base64
import threading
import subprocess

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

# Tốc độ Serial phải khớp C3; ESP_VIDS là tập mã nhà sản xuất USB tham chiếu.
BAUD_RATE = 460800
ESP_VIDS = {0x303A, 0x1A86, 0x10C4}

# Quét cổng COM và xác thực C3 bằng handshake HELLO?, không chỉ dựa vào tên cổng.
def find_device_port():
    # Nhận diện C3: tránh đổi DTR/RTS có thể reset bo mạch,
    # chờ khởi động và thử handshake nhiều lần.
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
            # Đặt đường điều khiển trước khi mở cổng nếu driver hỗ trợ.
            probe.dtr = False
            probe.rts = False
            probe.open()
            try:
                probe.dtr = False
                probe.rts = False
            except Exception:
                pass
            # Một số driver USB-UART có thể làm C3 khởi động lại khi mở COM.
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
    print("    Kiểm tra đã nạp firmware C3 tương ứng chưa.")
    print("    Không mở Serial Monitor đồng thời. Nếu C3 reset khi mở COM, thử cáp/driver USB khác.")
    return None

class PowerPointBridge:
    """Cầu nối USB và PowerPoint COM: một luồng nhận lệnh, một luồng đồng bộ."""
    # Khởi tạo cổng Serial, khóa ghi và cache trạng thái của phiên.
    def __init__(self, ser):
        # Cổng USB đang mở và cờ vòng lặp; lock bảo vệ ghi giữa các luồng.
        self.ser = ser
        self.running = True
        self.lock = threading.Lock()
        # Cache dashboard và trạng thái in log, tránh gửi/in lặp.
        self.last_slide_signature = None
        self.last_com_error = ""
        self.last_status_print = 0
        self.last_status = ""

    # Gửi dòng ASCII có newline qua USB; khóa để tránh các luồng ghi xen kẽ.
    def send_line(self, line_str):
        """Gửi một dòng ASCII qua Serial; khóa tránh ghi xen kẽ."""
        with self.lock:
            try:
                self.ser.write((line_str + "\n").encode("ascii"))
            except Exception as e:
                print(f"[!] Lỗi gửi dữ liệu: {e}")

    # Lấy đối tượng PowerPoint đang chạy qua Windows COM; trả None khi chưa sẵn sàng.
    def get_ppt_app(self):
        try:
            return win32com.client.GetActiveObject("PowerPoint.Application")
        except Exception as e:
            self.last_com_error = str(e)
            return None

    # In trạng thái khi có thay đổi hoặc đến chu kỳ nhắc lại.
    def print_status(self, status):
        now = time.time()
        if status != self.last_status or now - self.last_status_print >= 3:
            print(status, flush=True)
            self.last_status = status
            self.last_status_print = now

    # Thực thi NEXT/PREV bằng COM; hỗ trợ trình chiếu và cửa sổ chỉnh sửa.
    def execute_ppt_command(self, cmd):
        """Thực thi NEXT/PREV trong COM apartment của luồng nhận."""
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

    # Nhận lệnh chuyển slide và thông báo chẩn đoán từ C3.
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

    # Gửi heartbeat và chỉ số/tổng slide định kỳ, không chụp ảnh slide.
    def sync_loop(self):
        """Gửi heartbeat định kỳ và INDEX/TOTAL; không chụp ảnh slide."""
        pythoncom.CoInitialize()
        last_ping = 0
        last_dashboard = 0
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

# Khởi tạo Tkinter, luồng kết nối lại USB và điều khiển PowerPoint.
def main():
    # Tkinter chỉ cập nhật widget ở luồng chính; Serial/COM chạy nền.
    import tkinter as tk
    from tkinter import ttk
    import queue
    # Hàng đợi thông báo GUI; stop/active quản lý vòng đời kết nối.
    messages = queue.Queue()
    stop = threading.Event()
    active = [None]
    # enabled cho phép lệnh chuyển slide; reverse đảo hướng nút.
    enabled = threading.Event()
    enabled.set()
    reverse = threading.Event()
    root = tk.Tk()
    root.title("PowerPoint Wireless Presenter")
    root.geometry("620x360")
    root.minsize(480, 300)
    status = tk.StringVar(value="Đang tìm ESP32-C3...")
    ttk.Label(root,text="POWERPOINT WIRELESS PRESENTER",font=("Segoe UI",16,"bold")).pack(pady=16)
    ttk.Label(root,textvariable=status,wraplength=550).pack(pady=12)
    log=tk.Text(root,height=6,wrap="word")
    log.pack(fill="both",expand=True,padx=18)
    class GuiBridge(PowerPointBridge):
        # In trạng thái khi có thay đổi hoặc đến chu kỳ nhắc lại.
        def print_status(self, text):
            if text != self.last_status:
                messages.put(text)
                self.last_status=text
        # Thực thi NEXT/PREV bằng COM; hỗ trợ trình chiếu và cửa sổ chỉnh sửa.
        def execute_ppt_command(self, cmd):
            if not enabled.is_set(): return
            if reverse.is_set(): cmd="PREV" if cmd=="NEXT" else "NEXT"
            super().execute_ppt_command(cmd)
            messages.put("Lệnh slide: "+cmd)
    # Tìm C3, kết nối Serial và tự thử lại khi mất kết nối.
    def worker():
        while not stop.is_set():
            port=find_device_port()
            if not port: stop.wait(2);continue
            try:
                with serial.Serial(port,BAUD_RATE,timeout=.1,write_timeout=2.5) as ser:
                    bridge=GuiBridge(ser)
                    active[0]=bridge
                    if stop.is_set(): return
                    messages.put("Đã kết nối "+port)
                    rx=threading.Thread(target=bridge.serial_reader_loop,daemon=True)
                    rx.start()
                    try: bridge.sync_loop()
                    finally: bridge.running=False;rx.join(timeout=1);active[0]=None
            except Exception as e: messages.put(str(e));stop.wait(2)
    # Chuyển thông báo từ luồng nền sang GUI; giới hạn số dòng log.
    def poll():
        while not messages.empty():
            msg=messages.get_nowait()
            status.set(msg)
            log.insert("end",msg+"\n")
            log.see("end")
            if int(log.index("end-1c").split(".")[0])>100:log.delete("1.0","2.0")
        root.after(150,poll)
    # Bật/tắt xử lý lệnh chuyển slide trên PC.
    def toggle():
        if enabled.is_set():enabled.clear();toggle_btn.config(text="Enable")
        else:enabled.set();toggle_btn.config(text="Disable")
    # Đảo chức năng nút NEXT và PREV.
    def flip():
        if reverse.is_set():reverse.clear();rev.config(text="Reverse buttons")
        else:reverse.set();rev.config(text="Normal buttons")
    # Yêu cầu luồng nền dừng và đóng cửa sổ.
    def close():
        stop.set()
        if active[0]:active[0].running=False
        root.destroy()
    bar=ttk.Frame(root)
    bar.pack(fill="x",padx=18,pady=12)
    toggle_btn=ttk.Button(bar,text="Disable",command=toggle)
    toggle_btn.pack(side="left")
    rev=ttk.Button(bar,text="Reverse buttons",command=flip)
    rev.pack(side="left")
    ttk.Button(bar,text="Minimize",command=root.iconify).pack(side="left")
    ttk.Button(bar,text="Exit",command=close).pack(side="right")
    root.protocol("WM_DELETE_WINDOW",close)
    threading.Thread(target=worker,daemon=True).start()
    poll()
    root.mainloop()

if __name__ == "__main__":
    main()
