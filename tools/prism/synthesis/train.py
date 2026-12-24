"""Train PRISM's factory matcher in Linux/PyTorch and export it to ONNX."""
import argparse
import json
from pathlib import Path

import numpy as np

import factory_dataset as data


def rows(dataset):
    output = []
    for path in sorted(Path(dataset).glob("[0-9][0-9][0-9][0-9].json")):
        labels = json.loads(path.read_text())
        with np.load(path.with_suffix(".npz")) as archive:
            features = archive["features"]
            grids = archive["grids"]
        if len(labels) != len(features) or len(labels) != len(grids):
            raise ValueError("labels and features differ: " + str(path))
        for label, feature, grid in zip(labels, features, grids):
            output.append((label, feature, grid))
    if not output:
        raise ValueError("no factory data found")
    return output


def asset_key(asset):
    return "%s:%s" % (asset[1], asset[2]) if asset else "keep"


def model_setup(classes, assets):
    import torch
    from torch import nn

    class Model(nn.Module):
        def __init__(self):
            super().__init__()
            self.encoder = nn.Sequential(nn.Conv2d(2, 16, 3, padding=1), nn.ReLU(),
                                         nn.Conv2d(16, 32, 3, padding=1), nn.ReLU(),
                                         nn.AdaptiveAvgPool2d((10, 1)))
            self.notes = nn.Linear(128, 32)
            self.class_head = nn.Linear(352, classes)
            self.class_embedding = nn.Embedding(classes, 16)
            self.slot = nn.Linear(368, 7)
            self.asset = nn.Linear(368, assets)
            self.edits = nn.Linear(368, 6)

        def forward(self, features, grid, proposed):
            audio = self.encoder(features.transpose(1, 2)).flatten(1)
            notes = self.notes(grid).mean(1)
            shared = torch.cat((audio, notes), 1)
            context = torch.cat((shared, self.class_embedding(proposed)), 1)
            return self.class_head(shared), self.slot(context), self.asset(context), self.edits(context).tanh() * .2

    return Model()


def targets(row, asset_ids):
    label = row[0]
    asset = label.get("asset")
    changes = np.zeros(6, dtype=np.float32)
    for i, field in enumerate(data.FIELDS):
        changes[i] = label.get("changes", {}).get(field, 0)
    return (label.get("class_id", label["preset"]), asset[0] if asset else 0, asset_ids[asset_key(asset)],
            changes, np.asarray(label.get("controls", [True] * 6), dtype=np.float32))


def augment_feature(feature, other, rng):
    feature = feature + np.log(rng.uniform(.6, 1.4))
    start = int(rng.integers(64))
    width = int(rng.integers(1, 9))
    slope = rng.uniform(-.5, .5)
    centers = start + slope * np.arange(40)
    mask = np.abs(np.arange(64)[None, :] - centers[:, None]) < width / 2
    feature = np.where(mask[:, None, :], np.log(1e-5), feature)
    return np.logaddexp(feature, other + np.log(rng.uniform(.01, .1))).astype(np.float32)


def batch(examples, indices, asset_ids, augment=False, rng=None, bleed_indices=None):
    features, grids, classes, slots, assets, edits, masks, slot_masks = [], [], [], [], [], [], [], []
    for index in indices:
        label, feature, grid = examples[index]
        feature = feature.astype(np.float32)
        if augment and rng.random() < .5:
            other = examples[bleed_indices[int(rng.integers(len(bleed_indices)))]][1].astype(np.float32)
            feature = augment_feature(feature, other, rng)
        features.append(feature)
        grids.append(np.unpackbits(grid, axis=1).astype(np.float32))
        cls, slot, asset, delta, mask = targets((label, feature, grid), asset_ids)
        classes.append(cls)
        slots.append(slot)
        assets.append(asset)
        edits.append(delta)
        masks.append(mask)
        slot_mask = np.zeros(7, dtype=bool)
        slot_mask[0] = True
        slot_mask[label.get("slots", list(range(1, 7)))] = True
        slot_masks.append(slot_mask)
    return (np.asarray(features, dtype=np.float32), np.asarray(grids), np.asarray(classes), np.asarray(slots),
            np.asarray(assets), np.asarray(edits), np.asarray(masks), np.asarray(slot_masks))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--epochs", type=int, default=40)
    parser.add_argument("--batch-size", type=int, default=64)
    parser.add_argument("--learning-rate", type=float, default=.001)
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--device", default="auto")
    args = parser.parse_args()
    if args.epochs <= 0 or args.batch_size <= 0 or args.learning_rate <= 0:
        parser.error("epochs, batch size and learning rate must be positive")
    import torch
    from torch import nn

    torch.manual_seed(args.seed)
    rng = np.random.default_rng(args.seed)
    device = "cuda" if args.device == "auto" and torch.cuda.is_available() else args.device
    if device == "auto":
        device = "cpu"
    examples = rows(args.dataset)
    manifest = args.dataset / "manifest.json"
    count = json.loads(manifest.read_text()).get("count", 0) if manifest.exists() else 0
    classes = max(count, max(row[0]["preset"] for row in examples) + 1)
    asset_ids = {"keep": 0}
    presets = {}
    for label, _, _ in examples:
        class_id = label.get("class_id", label["preset"])
        presets.setdefault(class_id, dict(name=label.get("preset_name"), sha256=label.get("original_sha256")))
        if label.get("asset"):
            asset_ids.setdefault(asset_key(label["asset"]), len(asset_ids))
    model = model_setup(classes, len(asset_ids)).to(device)
    optimizer = torch.optim.Adam(model.parameters(), lr=args.learning_rate)
    args.output.mkdir(parents=True, exist_ok=True)
    train = [i for i, row in enumerate(examples) if not row[0]["validation"]]
    valid = [i for i, row in enumerate(examples) if row[0]["validation"]]
    if not train or not valid:
        raise ValueError("both training and validation clips are required")
    for epoch in range(args.epochs):
        model.train()
        rng.shuffle(train)
        totals = np.zeros(4)
        for start in range(0, len(train), args.batch_size):
            values = batch(examples, train[start:start+args.batch_size], asset_ids, True, rng, train)
            features, grid, cls, slot, asset, edits, mask, slot_mask = [torch.as_tensor(v, device=device) for v in values]
            cls, slot, asset = cls.long(), slot.long(), asset.long()
            logits, slot_logits, asset_logits, delta = model(features, grid, cls)
            slot_logits = slot_logits.masked_fill(~slot_mask, -torch.inf)
            loss = (nn.functional.cross_entropy(logits, cls) + nn.functional.cross_entropy(slot_logits, slot)
                    + nn.functional.cross_entropy(asset_logits, asset)
                    + ((delta - edits).abs() * mask).sum() / mask.sum().clamp_min(1))
            optimizer.zero_grad()
            loss.backward()
            optimizer.step()
            totals += len(cls) * np.asarray([float(loss.detach()), float((logits.argmax(1) == cls).float().mean()),
                       float((slot_logits.argmax(1) == slot).float().mean()),
                       float((asset_logits.argmax(1) == asset).float().mean())])
        totals /= len(train)
        model.eval()
        with torch.no_grad():
            metrics = np.zeros(4)
            for start in range(0, len(valid), args.batch_size):
                values = batch(examples, valid[start:start+args.batch_size], asset_ids)
                features, grid, cls, slot, asset, edits, mask, slot_mask = [torch.as_tensor(v, device=device) for v in values]
                cls, slot, asset = cls.long(), slot.long(), asset.long()
                logits, slot_logits, asset_logits, delta = model(features, grid, cls)
                slot_logits = slot_logits.masked_fill(~slot_mask, -torch.inf)
                metrics += len(cls) * np.asarray([float(nn.functional.cross_entropy(logits, cls)),
                            float((logits.argmax(1) == cls).float().mean()),
                            float((slot_logits.argmax(1) == slot).float().mean()),
                            float(((delta - edits).abs() * mask).sum() / mask.sum().clamp_min(1))])
            metrics /= len(valid)
        record = dict(epoch=epoch+1, train=totals.tolist(), validation=metrics.tolist())
        with (args.output / "metrics.jsonl").open("a") as f:
            f.write(json.dumps(record) + "\n")
        print(json.dumps(record), flush=True)
        torch.save(dict(model=model.state_dict(), epoch=epoch+1, classes=classes, assets=asset_ids,
                        presets=presets, controls=data.FIELDS), args.output / "checkpoint.pt")
    model.cpu().eval()
    torch.onnx.export(model, (torch.zeros(1, 40, 2, 64), torch.zeros(1, 40, 128), torch.zeros(1, dtype=torch.long)),
                      str(args.output / "model.onnx"), input_names=["features", "notes", "proposed_class"],
                      output_names=["class_logits", "slot_logits", "asset_logits", "edits"],
                      dynamic_axes={name: {0: "batch"} for name in
                                    ("features", "notes", "proposed_class", "class_logits", "slot_logits", "asset_logits", "edits")},
                      opset_version=17, dynamo=False)
    (args.output / "labels.json").write_text(json.dumps(dict(classes=classes, assets=asset_ids,
                                                              presets=presets, controls=data.FIELDS)))


if __name__ == "__main__":
    main()
