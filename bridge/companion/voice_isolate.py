"""KI-Stimmtrennung für Sound-Clips (eigener Prozess, damit PyTorch nicht in der Bridge liegt).

    python -m companion.voice_isolate eingang.npy ausgang.npy

Eingang/Ausgang: float32-Array (Samples × 2) mit 48 kHz. Trennt mit Demucs (htdemucs, läuft auf der CPU)
die Stimme von Musik, Spielgeräuschen usw. und schreibt nur die Stimme. Beim ersten Mal lädt Demucs das
Modell (~80 MB) in den Torch-Cache.
"""
from __future__ import annotations

import sys

SR = 48000
_MODEL = None


def isolate(audio):
    import numpy as np
    import torch
    import torchaudio.functional as AF
    from demucs.apply import apply_model
    from demucs.pretrained import get_model

    global _MODEL
    if _MODEL is None:
        _MODEL = get_model("htdemucs")
        _MODEL.eval()
    model = _MODEL
    wav = torch.from_numpy(np.ascontiguousarray(audio.T, dtype=np.float32))      # (2, T)
    if model.samplerate != SR:
        wav = AF.resample(wav, SR, model.samplerate)
    ref = wav.mean(0)
    mean, std = ref.mean(), ref.std() + 1e-8
    with torch.inference_mode():
        out = apply_model(model, ((wav - mean) / std)[None], device="cpu", shifts=0, split=True,
                          overlap=0.25, progress=False)[0]
    voc = out[model.sources.index("vocals")] * std + mean
    if model.samplerate != SR:
        voc = AF.resample(voc, model.samplerate, SR)
    voc = voc.numpy().T.astype(np.float32)
    n = len(audio)
    if len(voc) < n:
        voc = np.pad(voc, ((0, n - len(voc)), (0, 0)))
    return voc[:n]


def main() -> int:
    import numpy as np
    if len(sys.argv) > 1 and sys.argv[1] == "--serve":
        # Dauerbetrieb für die Bridge: Modell einmal laden, dann je Zeile „eingang.npy|ausgang.npy“ rechnen
        # und „ok“ bzw. „err …“ antworten. Endet, wenn stdin zugeht (Bridge beendet den Prozess bei Leerlauf).
        isolate(np.zeros((SR // 2, 2), dtype=np.float32))     # Modell laden/aufwärmen
        print("ready", flush=True)
        for line in sys.stdin:
            line = line.strip()
            if not line:
                continue
            try:
                src, dst = line.split("|", 1)
                np.save(dst, isolate(np.load(src)))
                print("ok", flush=True)
            except Exception as exc:  # noqa: BLE001
                print("err " + repr(exc)[:200], flush=True)
        return 0
    src, dst = sys.argv[1], sys.argv[2]
    np.save(dst, isolate(np.load(src)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
