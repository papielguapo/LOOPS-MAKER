"""Regression tests for routing, boundaries and overlap. Run with the AI venv."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import numpy as np
import soundfile as sf
import melodies

class Model:
    def get_inputs(self):
        return [type("Input", (), {"name": "mix"})]
    def run(self, outputs, inputs):
        x = inputs["mix"]
        return [np.stack((np.full_like(x, 0.63), np.full_like(x, 0.42), x*.4, x*.2), axis=1)]

class Routing(unittest.TestCase):
    @patch.object(melodies.ort, "InferenceSession", return_value=Model())
    def test_channels(self, session):
        for rate, channels, duration in [(44100,1,.4),(48000,2,24),(44100,2,10)]:
            with self.subTest(rate=rate,channels=channels), tempfile.TemporaryDirectory() as td:
                folder = Path(td)
                signal = np.sin(np.arange(int(rate*duration)) * 2*np.pi*220/rate)*.5
                if channels == 2:
                    signal = np.column_stack((signal,-signal))
                sf.write(folder/"input.wav", signal, rate, subtype="FLOAT")
                sub = folder/"melodías y voz"
                melodies.separate(folder/"input.wav",sub,.1,.9)
                self.assertEqual(len(list(sub.glob("*.wav"))),3)
                for name, gain in [("sin",.4),("con",.6),("solo",.2)]:
                    a, sr = sf.read(sub/("Voz.wav" if name=="solo" else "Melodia "+name+" voz.wav"))
                    self.assertEqual(sr,44100)
                    self.assertEqual(a.shape,(round(duration*.8*44100),2))
                    ref = gain*.5*np.sin((np.arange(len(a))/44100+duration*.1)*2*np.pi*220)
                    np.testing.assert_allclose(a[:,0],ref,atol=.0001)
                    np.testing.assert_allclose(a[:,1],ref*(1 if channels==1 else -1),atol=.0001)
                self.assertEqual((sub/"progress.txt").read_text(),"100")

if __name__=="__main__":
    unittest.main()
