import io
import unittest

from PIL import Image

from sender import (
    CHUNK_DATA_SIZE,
    MAGIC,
    PACKET_HEADER,
    encode_frame,
    encode_video_frame,
    send_jpeg_on_socket,
)


class FakeSocket:
    def __init__(self) -> None:
        self.datagrams = []

    def sendto(self, data: bytes, address) -> int:
        self.datagrams.append((data, address))
        return len(data)


class SenderTests(unittest.TestCase):
    def test_encode_frame_has_fixed_display_dimensions(self) -> None:
        jpeg = encode_frame(Image.new("RGB", (640, 480), "red"))

        with Image.open(io.BytesIO(jpeg)) as image:
            self.assertEqual(image.size, (120, 90))
            self.assertEqual(image.format, "JPEG")

    def test_video_encoder_resizes_bgr_frames_to_display_size(self) -> None:
        import cv2
        import numpy as np

        frame = np.zeros((480, 640, 3), dtype=np.uint8)
        frame[:, :, 2] = 255
        jpeg = encode_video_frame(frame, cv2)

        with Image.open(io.BytesIO(jpeg)) as image:
            self.assertEqual(image.size, (120, 90))
            self.assertEqual(image.format, "JPEG")
            self.assertGreater(image.getpixel((60, 45))[0], 200)

    def test_frame_is_split_into_receiver_compatible_chunks(self) -> None:
        jpeg = bytes((index % 256 for index in range(CHUNK_DATA_SIZE + 7)))
        sender = FakeSocket()

        count = send_jpeg_on_socket(jpeg, "192.168.11.10", 5005, sender)

        self.assertEqual(count, 2)
        self.assertEqual(len(sender.datagrams), 2)
        decoded = []
        frame_ids = set()
        for index, (datagram, address) in enumerate(sender.datagrams):
            magic, frame_id, image_length, chunk_index, chunk_count = (
                PACKET_HEADER.unpack(datagram[:PACKET_HEADER.size])
            )
            self.assertEqual(magic, MAGIC)
            self.assertEqual(image_length, len(jpeg))
            self.assertEqual(chunk_index, index)
            self.assertEqual(chunk_count, 2)
            self.assertEqual(address, ("192.168.11.10", 5005))
            frame_ids.add(frame_id)
            decoded.append(datagram[PACKET_HEADER.size:])

        self.assertEqual(len(frame_ids), 1)
        self.assertEqual(b"".join(decoded), jpeg)


if __name__ == "__main__":
    unittest.main()
