PY32E407 + LAN8670 10BASE-T1S UDP JPEG display
================================================

This sample receives baseline JPEG images and video frames from a PC over
IPv4/UDP and displays them on the full 320 x 240 ILI9341 Pmod LCD. It uses the
on-chip ETH MAC through the LAN8670 and a small raw Ethernet/IPv4 receiver;
lwIP is not required. The upper 150 rows show enlarged speed and engine-RPM
gauges; the 120 x 90 video is centered against the bottom edge.

Network defaults
----------------

  Board IPv4 address: 192.168.11.10
  PC IPv4 address:    192.168.11.3 (set this statically on the T1S interface)
  UDP destination:    5005
  Maximum JPEG size:  64 KiB

Change PING_LOCAL_IP in Inc/main.h if the board address must be different.
The existing ARP responder uses this address to answer the PC's ARP request.
Connect the PC's 10BASE-T1S interface and the board to the same segment.
PLCA settings are in Src/main.c; the board is configured as follower ID 1.
The segment coordinator must advertise at least two node IDs.

PC sender
---------

The GUI is in pc_sender/sender.py. It fits selected images and video frames into
a centered 120 x 90 JPEG frame, encodes baseline JPEG at up to 64 KiB, and sends
ordered UDP datagrams with a 16-byte JPG1 header. The receiver displays the
120 x 90 image at native size, centered at the bottom of the LCD. Install and
run it with Python 3:

  cd sample/T1S_UDP/pc_sender
  python -m pip install -r requirements.txt
  python sender.py

Select an image or video, enter the board IP address and port, then click 送信開始.
Video is sent at the selected rate (1-30 FPS, default 10) and can be stopped with
停止. Pillow handles image encoding; OpenCV reads video files.
The receiver reports its measured display rate every ten successfully decoded
frames; actual FPS depends on the source video and network conditions.

Wire format and receiver behavior
---------------------------------

Each UDP payload is:

  4 bytes  magic "JPG1"
  4 bytes  frame ID (unsigned, big-endian)
  4 bytes  complete JPEG length (unsigned, big-endian)
  2 bytes  chunk index (zero-based, big-endian)
  2 bytes  chunk count (big-endian)
  up to 1200 bytes of JPEG data

The receiver validates the IPv4/UDP lengths and checksums, rejects fragmented
IP packets, reassembles chunks in any order, ignores duplicates, and discards
incomplete transfers after five seconds. A missing UDP datagram therefore
prevents that frame from being displayed; resend the image from the PC.
TJpgDec supports baseline sequential JPEG (including grayscale and common
subsampling modes), not progressive JPEG. The receiver accepts only 120 x 90
images and displays them at native size. Video frames use the same
JPG1 packet format as still images. The image is drawn at native size at logical
LCD coordinates (100, 150), corresponding to physical panel coordinates
X=100..219 and Y=150..239. The upper 150 rows contain enlarged speed and RPM
gauges. They start at zero; this sample currently has no vehicle-speed or
engine-RPM data source, so the displayed values remain zero unless a caller
supplies updates.

LCD wiring
----------

Connect the LCD to the board using the following GPIO assignments:

  LCD CS    -> PD15
  LCD MOSI  -> PA11
  LCD MISO  -> PA10
  LCD D/C   -> PD2
  LCD SCK   -> PF4
  LCD RESET -> PB2

TJpgDec writes RGB565 output and the receiver batches MCU rows into LCD transfers
to reduce per-block command and DMA overhead. The LCD uses SPI2 with DMA for
pixel transfers. The full 320 x 240 panel is used: the gauges occupy the upper
150 rows, and the video occupies X=100..219 at Y=150..239, flush with the bottom
edge. Power the module from the PMOD 3.3 V/GND pins.

Build and diagnostics
---------------------

Open sample/T1S_UDP/EIDE/Project.code-workspace and build the EIDE project, or
run make from sample/T1S_UDP/EIDE with the GNU Arm Embedded toolchain available.
The receiver uses TJpgDec R0.03 (source and license header in
Middlewares/TJpgDec). The small ping module is retained only for ARP and
incoming ICMP echo replies; periodic ping traffic is disabled.

USART1 diagnostics use PB6 (TX) and PB7 (RX) at 115200 baud, 8-N-1.
The startup log prints the UDP endpoint. A successful image transfer prints
"JPEG: displayed frame ..."; incomplete chunks and JPEG decode errors are
reported on the same console.
