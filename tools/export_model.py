# SPDX-License-Identifier: GPL-3.0-or-later
"""Developer-only export. Downloading weights is explicit; the scanner never uses this script."""
import argparse
from pathlib import Path
import hashlib
import torch
from transformers import ViTForImageClassification, ViTImageProcessor

p = argparse.ArgumentParser()
p.add_argument('--revision', required=True, help='Exact 40-character Hugging Face commit SHA')
p.add_argument('--output', default='models/nsfw.onnx')
a = p.parse_args()
if len(a.revision) != 40 or any(c not in '0123456789abcdef' for c in a.revision):
    p.error('Use an exact lowercase commit SHA.')
repo = 'Falconsai/nsfw_image_detection'
model = ViTForImageClassification.from_pretrained(repo, revision=a.revision, trust_remote_code=False, use_safetensors=True).eval()
processor = ViTImageProcessor.from_pretrained(repo, revision=a.revision)
assert model.config.id2label == {0: 'normal', 1: 'nsfw'}
assert processor.size == {'height': 224, 'width': 224}
assert processor.image_mean == [0.5]*3 and processor.image_std == [0.5]*3
assert abs(processor.rescale_factor - 1/255) < 1e-8
class Logits(torch.nn.Module):
    def __init__(self, model):
        super().__init__(); self.model = model
    def forward(self, pixel_values):
        return self.model(pixel_values=pixel_values).logits
out = Path(a.output); out.parent.mkdir(parents=True, exist_ok=True)
with torch.no_grad():
    torch.onnx.export(Logits(model).eval(), torch.zeros(1,3,224,224), str(out),
                      input_names=['pixel_values'], output_names=['logits'], opset_version=17)
import onnx
onnx.checker.check_model(str(out))
import onnxruntime as ort
import numpy as np
x = np.random.default_rng(42).uniform(-1,1,(1,3,224,224)).astype(np.float32)
with torch.no_grad(): expected = model(pixel_values=torch.from_numpy(x)).logits.numpy()
actual = ort.InferenceSession(str(out), providers=['CPUExecutionProvider']).run(['logits'], {'pixel_values': x})[0]
np.testing.assert_allclose(actual, expected, rtol=1e-3, atol=1e-3)
h = hashlib.sha256(out.read_bytes()).hexdigest()
out.with_suffix('.provenance.txt').write_text(f'{repo}\nrevision={a.revision}\nlicense_declared=Apache-2.0\nsha256={h}\n', encoding='utf-8')
print('Export and numerical comparison OK:', out, h)
