"""Offline Demucs worker. Input, destination, start and end fractions."""
from pathlib import Path
import sys
import numpy as np
import soundfile as sf
import onnxruntime as ort

def separate(src, folder, left, right):
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    opt = ort.SessionOptions()
    opt.intra_op_num_threads = 3
    opt.inter_op_num_threads = 1
    opt.enable_cpu_mem_arena = False
    model = Path(__file__).with_name("htdemucs.onnx")
    session = ort.InferenceSession(str(model), opt, providers=["CPUExecutionProvider"])
    size = 343980
    overlap = 44100
    names = ["Melodia sin voz", "Melodia con voz","Voz"]
    from contextlib import ExitStack
    with ExitStack() as stack:
        audio = stack.enter_context(sf.SoundFile(src))
        start, end = int(left*len(audio)), int(right*len(audio))
        if end <= start:
            raise ValueError("Empty region")
        outputs = [stack.enter_context(sf.SoundFile(folder/(name+".wav"),"w",44100,2,subtype="PCM_24")) for name in names]
        total = round((end-start)*44100/audio.samplerate)
        tail = None
        peak, best = -1, 0
        for offset in range(0,total,size-overlap):
            pos = np.arange(offset, min(offset+size,total))*audio.samplerate/44100
            first = int(pos[0])
            audio.seek(start+first)
            raw = audio.read(min(end-start-first,int(pos[-1])-first+2),dtype="float32",always_2d=True)
            data = np.zeros((1,2,size),np.float32)
            for c in range(2):
                data[0,c,:len(pos)] = np.interp(pos-first,np.arange(len(raw)),raw[:,c%raw.shape[1]])
            y = session.run(None,{session.get_inputs()[0].name:data})[0][0]
            assert y.shape == (4,2,size) and np.isfinite(y).all()
            # Demucs order: drums, bass, other, vocals. Never mix in the residual.
            y = np.stack((y[2], y[2]+y[3], y[3]))
            if tail is not None:
                ramp = np.linspace(0,1,overlap,dtype=np.float32)
                y[:,:,:overlap] = tail*(1-ramp)+y[:,:,:overlap]*ramp
            last = offset+size>=total
            count = len(pos) if last else size-overlap
            y = np.clip(y,-1,1)
            energy = np.mean(np.abs(y[0,:,:count]))
            if energy>peak:
                peak, best = energy, offset
            for stream, samples in zip(outputs,y):
                stream.write(samples[:,:count].T)
            tail = y[:,:,-overlap:].copy()
            (folder/"progress.txt").write_text(str(round(100*(offset+count)/total)))
            if last:
                break
        preview = max(0,min(best-4*44100,total-15*44100))
        (folder/"preview.txt").write_text(str(preview))

if __name__=="__main__":
    separate(sys.argv[1],sys.argv[2],float(sys.argv[3]),float(sys.argv[4]))
