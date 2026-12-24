import random
import sys
from pathlib import Path

import onnx
import torch
from esp_ppq import QuantizationSettingFactory
from esp_ppq.api import espdl_quantize_onnx
from onnxsim import simplify
from PIL import Image
from torch.utils.data import DataLoader, Dataset
from torchvision import transforms
from ultralytics import YOLO
from ultralytics.nn.modules import Attention, Detect

ROOT = Path(__file__).resolve().parent
IMGSZ = 320
CALIB_COUNT = 256


def esp_detect_forward(self, x):
    return (
        self.cv2[0](x[0]), self.cv3[0](x[0]),
        self.cv2[1](x[1]), self.cv3[1](x[1]),
        self.cv2[2](x[2]), self.cv3[2](x[2]),
    )


def esp_attention_forward(self, x):
    b, c, h, w = x.shape
    n = h * w
    qkv = self.qkv(x)
    q, k, v = qkv.view(-1, self.num_heads, self.key_dim * 2 + self.head_dim, n).split(
        [self.key_dim, self.key_dim, self.head_dim], dim=2
    )
    attn = (q.transpose(-2, -1) @ k) * self.scale
    attn = attn.softmax(dim=-1)
    x = (v @ attn.transpose(-2, -1)).view(-1, c, h, w) + self.pe(v.reshape(-1, c, h, w))
    return self.proj(x)


def export_onnx(weights, onnx_path):
    model = YOLO(str(weights)).model.float().eval().cpu()
    for m in model.modules():
        if isinstance(m, Attention):
            m.forward = esp_attention_forward.__get__(m)
        if isinstance(m, Detect):
            m.forward = esp_detect_forward.__get__(m)
    dummy = torch.zeros(1, 3, IMGSZ, IMGSZ)
    torch.onnx.export(
        model, dummy, str(onnx_path),
        opset_version=13,
        do_constant_folding=False,
        input_names=["images"],
        output_names=["box0", "score0", "box1", "score1", "box2", "score2"],
        dynamo=False,
    )
    graph, ok = simplify(onnx.load(str(onnx_path)))
    if not ok:
        raise RuntimeError("onnxsim check failed")
    onnx.save(onnx.shape_inference.infer_shapes(graph), str(onnx_path))


class CalibDataset(Dataset):
    def __init__(self, files):
        self.files = files
        self.transform = transforms.Compose([transforms.ToTensor(), transforms.Resize((IMGSZ, IMGSZ))])

    def __len__(self):
        return len(self.files)

    def __getitem__(self, idx):
        return self.transform(Image.open(self.files[idx]).convert("RGB"))


def calib_files():
    train = ROOT / "data" / "gestures_own" / "images" / "train"
    own = sorted(p for p in train.glob("own_*.jpg") if "_r" not in p.stem)
    hagrid = sorted(p for p in train.glob("*.jpg") if not p.name.startswith("own_"))
    random.Random(5).shuffle(hagrid)
    return own + hagrid[: CALIB_COUNT - len(own)]


def quantize(onnx_path, espdl_path):
    device = "cuda" if torch.cuda.is_available() else "cpu"
    loader = DataLoader(CalibDataset(calib_files()), batch_size=32, shuffle=False)

    setting = QuantizationSettingFactory.espdl_setting()
    setting.quantize_activation_setting.calib_algorithm = "percentile"
    setting.tqt_optimization = True
    tqt = setting.tqt_optimization_setting
    tqt.lr = 1e-5
    tqt.steps = 800
    tqt.block_size = 4
    tqt.is_scale_trainable = True
    tqt.gamma = 0.0
    tqt.int_lambda = 0.0
    tqt.collecting_device = device

    espdl_quantize_onnx(
        onnx_import_file=str(onnx_path),
        espdl_export_file=str(espdl_path),
        calib_dataloader=loader,
        calib_steps=8,
        input_shape=[1, 3, IMGSZ, IMGSZ],
        target="esp32s3",
        num_of_bits=8,
        collate_fn=lambda batch: batch.to(device),
        setting=setting,
        device=device,
        error_report=True,
        skip_export=False,
        export_test_values=False,
        verbose=0,
        inputs=None,
    )


def main():
    weights = Path(sys.argv[1])
    out = ROOT / "export"
    out.mkdir(exist_ok=True)
    onnx_path = out / "gesture_yolo11n_320.onnx"
    espdl_path = out / "gesture_yolo11n_320_s8.espdl"
    export_onnx(weights, onnx_path)
    quantize(onnx_path, espdl_path)
    print("written", espdl_path, espdl_path.stat().st_size)


if __name__ == "__main__":
    main()
