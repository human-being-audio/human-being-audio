import unittest

from delivery import OUTPUT, loudness, verify_streams


class DeliveryTests(unittest.TestCase):
    def test_bad_transfer(self):
        video, audio = map(dict, OUTPUT)
        verify_streams([video, audio])
        video["color_transfer"] = "iec61966-2-1"
        with self.assertRaisesRegex(ValueError, "color_transfer"):
            verify_streams([video, audio])

    def test_missing_frame(self):
        video, audio = map(dict, OUTPUT)
        video["nb_frames"] = "2183"
        with self.assertRaisesRegex(ValueError, "nb_frames"):
            verify_streams([video, audio])

    def test_stereo(self):
        video, audio = map(dict, OUTPUT)
        audio["channels"] = 1
        with self.assertRaisesRegex(ValueError, "channels"):
            verify_streams([video, audio])

    def test_ffmpeg_statistics_follow_the_loudness_report(self):
        output = '[Parsed_loudnorm_0]\n{"input_tp":"-1.8"}\nframe=2184'
        self.assertEqual(loudness(output)["input_tp"], "-1.8")
