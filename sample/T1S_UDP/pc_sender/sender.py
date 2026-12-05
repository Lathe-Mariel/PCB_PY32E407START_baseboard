import ipaddress
import io
import queue
import socket
import struct
import threading
import time
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

from PIL import Image, ImageOps


FRAME_SIZE = (120, 90)
MAX_IMAGE_BYTES = 64 * 1024
CHUNK_DATA_SIZE = 1200
PACKET_HEADER = struct.Struct("!4sIIHH")
MAGIC = b"JPG1"
DEFAULT_TARGET = "192.168.11.10"
DEFAULT_PORT = 5005
DEFAULT_VIDEO_FPS = 10
PACKET_PACING_SECONDS = 0.001
VIDEO_EXTENSIONS = {".avi", ".m4v", ".mkv", ".mov", ".mp4", ".webm"}
IMAGE_FILE_TYPES = ("画像ファイル", "*.jpg *.jpeg *.png *.bmp *.gif *.tif *.tiff")
VIDEO_FILE_TYPES = ("動画ファイル", "*.avi *.m4v *.mkv *.mov *.mp4 *.webm")


def encode_canvas(frame: Image.Image, qualities, optimize: bool) -> bytes:
    for quality in qualities:
        output = io.BytesIO()
        frame.save(output, format="JPEG", quality=quality, optimize=optimize)
        jpeg = output.getvalue()
        if len(jpeg) <= MAX_IMAGE_BYTES:
            return jpeg

    raise ValueError("画像を64 KiB以下に圧縮できませんでした。")


def encode_frame(source: Image.Image) -> bytes:
    image = ImageOps.contain(
        ImageOps.exif_transpose(source).convert("RGB"),
        FRAME_SIZE,
        Image.Resampling.LANCZOS,
    )
    frame = Image.new("RGB", FRAME_SIZE, "black")
    frame.paste(image, ((FRAME_SIZE[0] - image.width) // 2,
                        (FRAME_SIZE[1] - image.height) // 2))
    return encode_canvas(frame, range(90, 19, -5), optimize=True)


def encode_video_frame(bgr_frame, cv2) -> bytes:
    source_height, source_width = bgr_frame.shape[:2]
    if source_width == 0 or source_height == 0:
        raise ValueError("動画フレームのサイズが不正です。")

    scale = min(FRAME_SIZE[0] / source_width,
                FRAME_SIZE[1] / source_height)
    fit_width = max(1, round(source_width * scale))
    fit_height = max(1, round(source_height * scale))
    interpolation = cv2.INTER_AREA if scale < 1.0 else cv2.INTER_LINEAR
    resized = cv2.resize(
        bgr_frame, (fit_width, fit_height), interpolation=interpolation
    )
    image = Image.fromarray(cv2.cvtColor(resized, cv2.COLOR_BGR2RGB))
    frame = Image.new("RGB", FRAME_SIZE, "black")
    frame.paste(image, ((FRAME_SIZE[0] - fit_width) // 2,
                        (FRAME_SIZE[1] - fit_height) // 2))
    return encode_canvas(frame, (75, 65, 55, 45, 35, 25), optimize=False)


def encode_image(path: Path) -> bytes:
    with Image.open(path) as source:
        return encode_frame(source)


def send_jpeg_on_socket(jpeg: bytes, target: str, port: int, sender,
                        progress=None, stop_event=None) -> int:
    frame_id = time.monotonic_ns() & 0xFFFFFFFF
    chunk_count = (len(jpeg) + CHUNK_DATA_SIZE - 1) // CHUNK_DATA_SIZE

    for index in range(chunk_count):
        if stop_event is not None and stop_event.is_set():
            return index
        start = index * CHUNK_DATA_SIZE
        chunk = jpeg[start:start + CHUNK_DATA_SIZE]
        header = PACKET_HEADER.pack(
            MAGIC, frame_id, len(jpeg), index, chunk_count
        )
        sender.sendto(header + chunk, (target, port))
        if progress is not None:
            progress(index + 1, chunk_count)
        if stop_event is not None:
            if stop_event.wait(PACKET_PACING_SECONDS):
                return index + 1
        else:
            time.sleep(PACKET_PACING_SECONDS)

    return chunk_count


class SenderApp:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.root.title("T1S UDP JPEG/Video Sender")
        self.root.resizable(False, False)

        self.media_path = tk.StringVar()
        self.target_ip = tk.StringVar(value=DEFAULT_TARGET)
        self.target_port = tk.StringVar(value=str(DEFAULT_PORT))
        self.video_fps = tk.StringVar(value=str(DEFAULT_VIDEO_FPS))
        self.status = tk.StringVar(value="送信する画像または動画を選択してください。")
        self.stop_event = threading.Event()
        self.events = queue.Queue()
        self.worker = None

        frame = ttk.Frame(root, padding=12)
        frame.grid(sticky="nsew")
        ttk.Label(frame, text="メディア").grid(row=0, column=0, sticky="w")
        ttk.Entry(frame, textvariable=self.media_path, width=42).grid(
            row=0, column=1, padx=6
        )
        ttk.Button(frame, text="選択...", command=self.select_media).grid(
            row=0, column=2
        )

        ttk.Label(frame, text="送信先IP").grid(row=1, column=0, sticky="w", pady=(8, 0))
        ttk.Entry(frame, textvariable=self.target_ip, width=18).grid(
            row=1, column=1, sticky="w", padx=6, pady=(8, 0)
        )
        ttk.Label(frame, text="UDPポート").grid(row=1, column=2, sticky="w", pady=(8, 0))
        ttk.Entry(frame, textvariable=self.target_port, width=8).grid(
            row=1, column=3, sticky="e", pady=(8, 0)
        )

        ttk.Label(frame, text="動画送信FPS").grid(
            row=2, column=0, sticky="w", pady=(8, 0)
        )
        ttk.Entry(frame, textvariable=self.video_fps, width=8).grid(
            row=2, column=1, sticky="w", padx=6, pady=(8, 0)
        )
        self.send_button = ttk.Button(frame, text="送信開始", command=self.send)
        self.send_button.grid(row=3, column=0, columnspan=2, pady=(12, 4))
        self.stop_button = ttk.Button(
            frame, text="停止", command=self.stop, state="disabled"
        )
        self.stop_button.grid(row=3, column=2, columnspan=2, pady=(12, 4))
        ttk.Label(frame, textvariable=self.status).grid(
            row=4, column=0, columnspan=4, sticky="w"
        )
        self.root.after(100, self.poll_events)

    def select_media(self) -> None:
        path = filedialog.askopenfilename(
            title="送信する画像または動画を選択",
            filetypes=[
                IMAGE_FILE_TYPES,
                VIDEO_FILE_TYPES,
                ("すべてのファイル", "*.*"),
            ],
        )
        if path:
            self.media_path.set(path)
            self.status.set(Path(path).name)

    def send(self) -> None:
        path = Path(self.media_path.get())
        if not path.is_file():
            messagebox.showerror("送信エラー", "画像または動画を選択してください。")
            return

        try:
            target = str(ipaddress.IPv4Address(self.target_ip.get().strip()))
            port = int(self.target_port.get())
            if not 1 <= port <= 65535:
                raise ValueError("UDPポートは1から65535の範囲で指定してください。")
            fps = int(self.video_fps.get())
            if not 1 <= fps <= 30:
                raise ValueError("動画FPSは1から30の範囲で指定してください。")
        except ValueError as error:
            messagebox.showerror("送信エラー", str(error))
            return

        self.stop_event.clear()
        self.send_button.configure(state="disabled")
        self.stop_button.configure(state="normal")
        self.status.set(f"{path.name} を送信中...")
        self.worker = threading.Thread(
            target=self.send_media,
            args=(path, target, port, fps),
            daemon=True,
        )
        self.worker.start()

    def stop(self) -> None:
        self.stop_event.set()
        self.status.set("停止しています...")

    def send_media(self, path: Path, target: str, port: int, fps: int) -> None:
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
                if path.suffix.lower() in VIDEO_EXTENSIONS:
                    self.send_video(path, target, port, fps, sender)
                else:
                    jpeg = encode_image(path)
                    chunks = send_jpeg_on_socket(
                        jpeg, target, port, sender,
                        progress=self.image_progress,
                        stop_event=self.stop_event,
                    )
                    if self.stop_event.is_set():
                        self.events.put(("status", "送信を停止しました。"))
                    else:
                        self.events.put(
                            ("status", f"送信完了: {chunks} パケット")
                        )
        except (ImportError, OSError, ValueError) as error:
            self.events.put(("error", str(error)))
        finally:
            self.events.put(("done", None))

    def send_video(self, path: Path, target: str, port: int, fps: int,
                   sender: socket.socket) -> None:
        try:
            import cv2
        except ImportError as error:
            raise ImportError(
                "動画送信にはopencv-python-headlessが必要です。"
                "requirements.txtから導入してください。"
            ) from error

        capture = None
        frame_number = 0
        frame_interval = 1.0 / fps
        next_frame_at = time.monotonic()
        try:
            capture = cv2.VideoCapture(str(path))
            if not capture.isOpened():
                raise ValueError(
                    "動画を開けませんでした。対応形式の動画を選択してください。"
                )
            while not self.stop_event.is_set():
                ok, bgr_frame = capture.read()
                if not ok:
                    break
                jpeg = encode_video_frame(bgr_frame, cv2)
                send_jpeg_on_socket(
                    jpeg, target, port, sender, stop_event=self.stop_event
                )
                if self.stop_event.is_set():
                    break

                frame_number += 1
                self.events.put(
                    ("status", f"動画送信中: {frame_number} フレーム")
                )
                next_frame_at += frame_interval
                delay = next_frame_at - time.monotonic()
                if delay > 0.0:
                    self.stop_event.wait(delay)
                else:
                    next_frame_at = time.monotonic()
        except cv2.error as error:
            raise ValueError("動画の読み込みに失敗しました。") from error
        finally:
            if capture is not None:
                capture.release()

        if frame_number == 0 and not self.stop_event.is_set():
            raise ValueError("動画からフレームを読み込めませんでした。")
        if not self.stop_event.is_set():
            self.events.put(("status", f"動画送信完了: {frame_number} フレーム"))
        else:
            self.events.put(("status", f"動画送信を停止: {frame_number} フレーム"))

    def image_progress(self, sent: int, total: int) -> None:
        self.events.put(("status", f"送信中: {sent}/{total} パケット"))

    def poll_events(self) -> None:
        try:
            while True:
                event, value = self.events.get_nowait()
                if event == "status":
                    self.status.set(value)
                elif event == "error":
                    self.status.set("送信に失敗しました。")
                    messagebox.showerror("送信エラー", value)
                elif event == "done":
                    self.send_button.configure(state="normal")
                    self.stop_button.configure(state="disabled")
        except queue.Empty:
            pass
        self.root.after(100, self.poll_events)


def main() -> None:
    root = tk.Tk()
    SenderApp(root)
    root.mainloop()


if __name__ == "__main__":
    main()
