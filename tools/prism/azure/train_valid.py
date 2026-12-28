"""Trains PRISM with closed-set splits and valid upgraded labels."""
import argparse
from collections import OrderedDict
import json
from pathlib import Path
import shutil
import time

import numpy as np

import factory_dataset as data
import settings


class Shard:
    cache = OrderedDict()
    capacity = 4

    def __init__(self, path, key):
        self.path = path
        self.key = key

    def get(self):
        if self in Shard.cache:
            Shard.cache.move_to_end(self)
            return Shard.cache[self]
        with np.load(self.path) as archive:
            value = archive[self.key]
        Shard.cache[self] = value
        while len(Shard.cache) > Shard.capacity:
            Shard.cache.popitem(last=False)
        return value


class Feature:
    def __init__(self, shard, index):
        self.shard = shard
        self.index = index

    def get(self):
        return self.shard.get()[self.index]


def array_shape(archive, key):
    with archive.zip.open(key + ".npy") as stream:
        version = np.lib.format.read_magic(stream)
        if version == (1, 0):
            return np.lib.format.read_array_header_1_0(stream)[0]
        if version == (2, 0):
            return np.lib.format.read_array_header_2_0(stream)[0]
        return np.lib.format._read_array_header(stream, version)[0]


def rows(dataset, feature_mode="fine", stem_set="other"):
    output = []
    for path in sorted(Path(dataset).glob("[0-9][0-9][0-9][0-9].json")):
        labels = json.loads(path.read_text())
        with np.load(path.with_suffix(".npz")) as archive:
            if feature_mode == "pooled":
                key = "pooled_"+stem_set if "pooled_"+stem_set in archive else (
                    "pooled" if "pooled" in archive else "features")
            else:
                key = "features_"+stem_set if "features_"+stem_set in archive else "features"
            shape = array_shape(archive, key)
        if len(labels) != shape[0]:
            raise ValueError("labels and features differ: " + str(path))
        shard = Shard(path.with_suffix(".npz"), key)
        for index, label in enumerate(labels):
            output.append((label, Feature(shard, index), None))
    if not output:
        raise ValueError("no factory data found")
    return output


def shuffle_indices(indices, examples, rng):
    return [indices[i] for i in rng.permutation(len(indices))]


def time_limit_reached(elapsed, limit_minutes, epoch_seconds, reserve_seconds=60):
    return limit_minutes is not None and epoch_seconds is not None and (
        elapsed + epoch_seconds + reserve_seconds >= limit_minutes * 60)


def asset_key(asset):
    return "%s:%s" % (asset[1], asset[2]) if asset else "keep"


def model_setup(classes, assets, control_count=None, categorical=None, use_notes=False, encoder="baseline"):
    import torch
    from torch import nn
    from export_checkpoint import ExportAdaptiveAvgPool2d
    control_count = len(data.FIELDS) if control_count is None else control_count
    categorical = settings.CATEGORICAL if categorical is None else categorical

    class Model(nn.Module):
        def __init__(self):
            super().__init__()
            if encoder == "deep":
                self.encoder = nn.Sequential(
                    nn.Conv2d(2, 32, 3, padding=1), nn.BatchNorm2d(32), nn.ReLU(), nn.MaxPool2d(2),
                    nn.Conv2d(32, 64, 3, padding=1), nn.BatchNorm2d(64), nn.ReLU(), nn.MaxPool2d(2),
                    nn.Conv2d(64, 128, 3, padding=1), nn.BatchNorm2d(128), nn.ReLU(), nn.MaxPool2d(2),
                    nn.Conv2d(128, 256, 3, padding=1), nn.BatchNorm2d(256), nn.ReLU(),
                    ExportAdaptiveAvgPool2d())
                audio_size = 1024
            elif encoder == "baseline":
                self.encoder = nn.Sequential(nn.Conv2d(2, 16, 3, padding=1), nn.ReLU(),
                                             nn.Conv2d(16, 32, 3, padding=1), nn.ReLU(),
                                             ExportAdaptiveAvgPool2d(10))
                audio_size = 320
            else:
                raise ValueError("unknown encoder: " + encoder)
            self.notes = nn.Linear(128, 32)
            self.class_head = (nn.Sequential(nn.Dropout(.3), nn.Linear(audio_size + 32, classes))
                               if encoder == "deep" else nn.Linear(audio_size + 32, classes))
            self.class_embedding = nn.Embedding(classes, 16)
            context_size = audio_size + 48
            self.slot = nn.Linear(context_size, 7)
            self.asset = nn.Linear(context_size, assets)
            self.edits = nn.Linear(context_size, control_count)
            self.register_buffer("limits", torch.tensor([min(.8, .2 * (settings.bounds(f)[1]-settings.bounds(f)[0]))
                                                         for f in data.FIELDS[:control_count]]))
            self.choices = nn.Linear(context_size, len(categorical) * max([len(v) for v in categorical.values()] or [1]))

        def forward(self, features, grid, proposed):
            audio = self.encoder(features.transpose(1, 2)).flatten(1)
            notes = self.notes(grid).mean(1) if use_notes else (grid.mean((1, 2))[:, None] * 0).expand(-1, 32)
            shared = torch.cat((audio, notes), 1)
            context = torch.cat((shared, self.class_embedding(proposed)), 1)
            choices = self.choices(context).reshape(-1, len(categorical), max([len(v) for v in categorical.values()] or [1]))
            lengths = torch.tensor([len(v) for v in categorical.values()], device=choices.device)
            choices = choices.masked_fill(torch.arange(choices.shape[-1], device=choices.device)[None, None, :] >= lengths[None, :, None], -torch.inf)
            return self.class_head(shared), self.slot(context), self.asset(context), self.edits(context).tanh() * self.limits, choices

    return Model()


def targets(row, asset_ids):
    label = row[0]
    asset = label.get("asset")
    controls = label.get("controls", [True] * len(data.FIELDS))
    changes = np.zeros(len(controls), dtype=np.float32)
    for i, field in enumerate(data.FIELDS[:len(controls)]):
        changes[i] = label.get("changes", {}).get(field, 0)
    choices, choice_masks = [], []
    for field, options in settings.CATEGORICAL.items():
        choice = label.get("choices", {}).get(field, 0)
        choices.append(options.index(choice) if choice in options else 0)
        choice_masks.append(label.get("categorical", {}).get(field, False))
    return (label.get("class_id", label["preset"]), asset[0] if asset else 0, asset_ids[asset_key(asset)],
            changes, np.asarray(controls, dtype=np.float32), np.asarray(choices), np.asarray(choice_masks),
            bool(label.get("secondary_valid", True)))


def augment_feature(feature, other, rng, synthetic=True):
    feature = feature + np.log(10 ** (rng.uniform(-15, 15) / 20))
    if not synthetic or other is None:
        return feature.astype(np.float32)
    start = int(rng.integers(64))
    width = int(rng.integers(1, 9))
    slope = rng.uniform(-.5, .5)
    centers = start + slope * np.arange(40)
    mask = np.abs(np.arange(64)[None, :] - centers[:, None]) < width / 2
    feature = np.where(mask[:, None, :], np.log(1e-5), feature)
    return np.logaddexp(feature, other + np.log(rng.uniform(.01, .1))).astype(np.float32)


def batch(examples, indices, asset_ids, augment=False, rng=None, bleed_indices=None):
    features, grids, classes, slots, assets, edits, masks, slot_masks, choices, choice_masks, secondary = (
        [], [], [], [], [], [], [], [], [], [], [])
    for index in indices:
        label, feature, grid = examples[index]
        if isinstance(feature, Feature):
            feature = feature.get()
        feature = feature.astype(np.float32)
        if augment:
            feature = augment_feature(feature, None, rng, synthetic=False)
        features.append(feature)
        grids.append(np.zeros((1, 128), dtype=np.float32))
        cls, slot, asset, delta, mask, choice, choice_mask, valid = targets(
            (label, feature, grid), asset_ids)
        classes.append(cls)
        slots.append(slot)
        assets.append(asset)
        edits.append(delta)
        masks.append(mask)
        choices.append(choice)
        choice_masks.append(choice_mask)
        secondary.append(valid)
        slot_mask = np.zeros(7, dtype=bool)
        slot_mask[0] = True
        slot_mask[label.get("slots", list(range(1, 7)))] = True
        slot_masks.append(slot_mask)
    return (np.asarray(features, dtype=np.float32), np.asarray(grids), np.asarray(classes), np.asarray(slots),
            np.asarray(assets), np.asarray(edits), np.asarray(masks), np.asarray(slot_masks),
            np.asarray(choices), np.asarray(choice_masks), np.asarray(secondary))


def loss(outputs, values):
    import torch
    from torch import nn
    logits, slot_logits, asset_logits, delta, choices = outputs
    _, _, cls, slot, asset, edits, mask, slot_mask, choice, choice_mask, secondary = values
    cls, slot, asset, choice = cls.long(), slot.long(), asset.long(), choice.long()
    secondary = secondary.bool()
    slot_logits = slot_logits.masked_fill(~slot_mask.bool(), -torch.inf)
    valid_mask = mask * secondary[:, None]
    scales = torch.ones_like(valid_mask, dtype=edits.dtype)
    for i, field in enumerate(data.FIELDS[:mask.shape[1]]):
        low, high = settings.bounds(field)
        scales[:, i] = 1 / (high-low)
    edit_loss = ((delta - edits).abs() * valid_mask * scales).sum() / valid_mask.sum().clamp_min(1)
    category_loss = torch.tensor(0., device=delta.device)
    if choice_mask.any() and choices.shape[1]:
        for i in range(choices.shape[1]):
            active = choice_mask[:, i].bool() & secondary
            if active.any():
                category_loss = category_loss + nn.functional.cross_entropy(choices[active, i], choice[active, i])
    class_loss = nn.functional.cross_entropy(logits, cls)
    if not secondary.any():
        return class_loss + edit_loss
    slot_loss = nn.functional.cross_entropy(
        slot_logits, slot, reduction="none")[secondary].mean()
    asset_loss = nn.functional.cross_entropy(
        asset_logits, asset, reduction="none")[secondary].mean()
    return class_loss + slot_loss + asset_loss + edit_loss + category_loss


def evaluate(model, examples, indices, asset_ids, device, batch_size):
    import torch
    sums = np.zeros(len(data.FIELDS))
    counts = np.zeros(len(data.FIELDS))
    categorical = {field: [0, 0] for field in settings.CATEGORICAL}
    totals = np.zeros(4)
    secondary_count = 0
    top4 = 0
    for start in range(0, len(indices), batch_size):
        values = batch(examples, indices[start:start+batch_size], asset_ids)
        tensors = [torch.as_tensor(v, device=device) for v in values]
        features, grid, cls, slot, asset, edits, mask, slot_mask, choice, choice_mask, secondary = tensors
        cls, slot, asset = cls.long(), slot.long(), asset.long()
        logits, slot_logits, asset_logits, delta, choices = model(features, grid, cls)
        slot_logits = slot_logits.masked_fill(~slot_mask.bool(), -torch.inf)
        secondary = secondary.bool()
        totals[0] += len(cls) * float(
            loss((logits, slot_logits, asset_logits, delta, choices),
                 tensors).detach())
        totals[1] += int((logits.argmax(1) == cls).sum())
        if secondary.any():
            totals[2] += int(
                (slot_logits.argmax(1)[secondary] == slot[secondary]).sum())
            totals[3] += int(
                (asset_logits.argmax(1)[secondary] == asset[secondary]).sum())
            secondary_count += int(secondary.sum())
        top4 += int((logits.topk(min(4, logits.shape[1]), dim=1).indices == cls[:, None]).any(1).sum())
        error = ((delta - edits).abs() * mask * secondary[:, None]).detach().cpu().numpy()
        active = (mask * secondary[:, None]).detach().cpu().numpy()
        sums[:error.shape[1]] += error.sum(axis=0)
        counts[:error.shape[1]] += active.sum(axis=0)
        for i, field in enumerate(settings.CATEGORICAL):
            if not choice_mask[:, i].any():
                continue
            active = choice_mask[:, i].bool() & secondary
            categorical[field][0] += int((choices[:, i].argmax(1)[active] == choice[active, i]).sum())
            categorical[field][1] += int(active.sum())
    totals[0:2] /= max(len(indices), 1)
    totals[2:4] /= max(secondary_count, 1)
    return dict(loss=float(totals[0]), class_accuracy=float(totals[1]), class_top4=top4/max(len(indices), 1), slot_accuracy=float(totals[2]),
                asset_accuracy=float(totals[3]), settings={field: dict(mae=float(sums[i]/counts[i]) if counts[i] else None,
                count=int(counts[i])) for i, field in enumerate(data.FIELDS)},
                categorical={field: dict(accuracy=correct/total if total else None, count=total)
                             for field, (correct, total) in categorical.items()})


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--epochs", type=int, default=40)
    parser.add_argument("--batch-size", type=int, default=64)
    parser.add_argument("--learning-rate", type=float, default=.001)
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--device", default="auto")
    parser.add_argument("--augmentation", type=Path)
    parser.add_argument("--feature-mode", choices=("fine", "pooled"), default="fine")
    parser.add_argument("--stem-set", choices=("other", "combined"), default="other")
    parser.add_argument("--encoder", choices=("baseline", "deep"), default="baseline")
    parser.add_argument("--shard-cache", type=int, default=384)
    parser.add_argument("--time-limit", type=float, help="maximum minutes including ONNX export")
    args = parser.parse_args()
    if args.epochs <= 0 or args.batch_size <= 0 or args.learning_rate <= 0:
        parser.error("epochs, batch size and learning rate must be positive")
    if args.shard_cache <= 0:
        parser.error("shard cache must be positive")
    if args.time_limit is not None and args.time_limit <= 0:
        parser.error("time limit must be positive")
    Shard.capacity = args.shard_cache
    run_started = time.monotonic()
    import torch
    from torch import nn

    torch.manual_seed(args.seed)
    rng = np.random.default_rng(args.seed)
    device = "cuda" if args.device == "auto" and torch.cuda.is_available() else args.device
    if device == "auto":
        device = "cpu"
    examples = rows(args.dataset, args.feature_mode, args.stem_set)
    if args.augmentation:
        augmented = rows(args.augmentation, args.feature_mode, args.stem_set)
        clean = {(row[0]["preset"], row[0]["variant"]): i for i, row in enumerate(examples)}
        examples.extend(augmented)
        for row, _, _ in augmented:
            if (row["preset"], row["variant"]) not in clean:
                raise ValueError("augmentation has no clean training clip")
    else:
        clean = {}
    manifest = args.dataset / "manifest.json"
    metadata = json.loads(manifest.read_text()) if manifest.exists() else {}
    data.configure(metadata.get("bands"), metadata.get("feature_hop"), metadata.get("feature_window"))
    count = metadata.get("count", 0)
    classes = max(count, max(row[0]["preset"] for row in examples) + 1)
    control_count = len(metadata.get("controls", data.FIELDS))
    asset_ids = {"keep": 0}
    presets = {}
    for label, _, _ in examples:
        class_id = label.get("class_id", label["preset"])
        presets.setdefault(class_id, dict(name=label.get("preset_name"), sha256=label.get("original_sha256")))
        if label.get("asset"):
            asset_ids.setdefault(asset_key(label["asset"]), len(asset_ids))
    model = model_setup(classes, len(asset_ids), control_count, encoder=args.encoder).to(device)
    optimizer = torch.optim.Adam(model.parameters(), lr=args.learning_rate)
    args.output.mkdir(parents=True, exist_ok=True)
    separated_keys = {(r[0]["preset"], r[0]["variant"]) for r in examples if r[0].get("separated")}
    train = [i for i, row in enumerate(examples) if not row[0]["validation"] and
             (row[0].get("separated") or (row[0]["preset"], row[0]["variant"]) not in separated_keys)]
    valid = [i for i, row in enumerate(examples) if row[0]["validation"]]
    if not train or not valid:
        raise ValueError("both training and validation clips are required")
    present = {
        row[0].get("class_id", row[0]["preset"]) for row in examples
    }
    train_classes = {
        examples[index][0].get(
            "class_id", examples[index][0]["preset"]) for index in train
    }
    valid_classes = {
        examples[index][0].get(
            "class_id", examples[index][0]["preset"]) for index in valid
    }
    if present - train_classes or present - valid_classes:
        raise ValueError(
            "every represented class needs training and validation clips")
    epoch_seconds = None
    best_top4 = -1.0
    for epoch in range(args.epochs):
        started = time.monotonic()
        model.train()
        train = shuffle_indices(train, examples, rng)
        totals = np.zeros(4)
        for start in range(0, len(train), args.batch_size):
            values = batch(examples, train[start:start+args.batch_size], asset_ids, True, rng, train)
            features, grid, cls, slot, asset, edits, mask, slot_mask, choice, choice_mask, secondary = [
                torch.as_tensor(v, device=device) for v in values]
            cls, slot, asset = cls.long(), slot.long(), asset.long()
            logits, slot_logits, asset_logits, delta, choices = model(features, grid, cls)
            slot_logits = slot_logits.masked_fill(~slot_mask, -torch.inf)
            loss_value = loss((logits, slot_logits, asset_logits, delta, choices),
                              (features, grid, cls, slot, asset, edits, mask,
                               slot_mask, choice, choice_mask, secondary))
            optimizer.zero_grad()
            loss_value.backward()
            optimizer.step()
            totals += len(cls) * np.asarray([float(loss_value.detach()), float((logits.argmax(1) == cls).float().mean()),
                       float((slot_logits.argmax(1) == slot).float().mean()),
                       float((asset_logits.argmax(1) == asset).float().mean())])
        totals /= len(train)
        trained = time.monotonic()
        model.eval()
        with torch.no_grad():
            metrics = evaluate(model, examples, valid, asset_ids, device, args.batch_size)
            held = {split: evaluate(model, examples, [i for i in valid if examples[i][0].get("split") == split],
                                    asset_ids, device, args.batch_size) for split in ("preset", "phrase")}
            separated = evaluate(model, examples, [i for i in valid if examples[i][0].get("separated")],
                                 asset_ids, device, args.batch_size)
        main = separated if any(row[0].get("separated") for row in examples) else metrics
        ended = time.monotonic()
        record = dict(epoch=epoch+1, train=totals.tolist(), validation=metrics, held=held, separated=separated,
                      main_metric=main["class_accuracy"], main_top4=main["class_top4"],
                      main_split="separated" if main is separated else "validation",
                      train_seconds=trained-started, validation_seconds=ended-trained,
                      clips_per_second=len(train)/max(trained-started, 1e-9))
        with (args.output / "metrics.jsonl").open("a") as f:
            f.write(json.dumps(record) + "\n")
        print(json.dumps(record), flush=True)
        state = dict(
            model=model.state_dict(), epoch=epoch+1, classes=classes,
            assets=asset_ids, presets=presets,
            controls=data.FIELDS[:control_count],
            categorical=settings.CATEGORICAL,
            feature_mode=args.feature_mode, notes="off",
            stem_set=args.stem_set, encoder=args.encoder,
            pool="exact-bin")
        torch.save(state, args.output / "checkpoint.pt")
        if record["main_top4"] >= best_top4:
            best_top4 = record["main_top4"]
            torch.save(state, args.output / "best_checkpoint.pt")
            (args.output / "best_metrics.json").write_text(
                json.dumps(record))
        duration = time.monotonic() - started
        epoch_seconds = duration if epoch_seconds is None else max(epoch_seconds, duration)
        if time_limit_reached(time.monotonic()-run_started, args.time_limit, epoch_seconds):
            print(json.dumps(dict(time_limit_reached=True, epoch=epoch+1, elapsed_seconds=time.monotonic()-run_started)),
                  flush=True)
            break
    if (args.output / "best_checkpoint.pt").exists():
        shutil.copyfile(
            args.output / "best_checkpoint.pt",
            args.output / "checkpoint.pt")
    model.cpu().eval()
    bands = data.BANDS if args.feature_mode == "fine" else data.POOLED_BANDS
    hop = data.HOP if args.feature_mode == "fine" else data.POOLED_HOP
    torch.onnx.export(model, (torch.zeros(1, data.feature_frames(hop), 2, bands),
                              torch.zeros(1, 1, 128), torch.zeros(1, dtype=torch.long)),
                      str(args.output / "model.onnx"), input_names=["features", "notes", "proposed_class"],
                      output_names=["class_logits", "slot_logits", "asset_logits", "edits", "choices"],
                      dynamic_axes={name: ({0: "batch", 1: "frames"} if name == "notes" else {0: "batch"})
                                    for name in ("features", "notes", "proposed_class", "class_logits", "slot_logits",
                                                 "asset_logits", "edits", "choices")},
                      opset_version=17, dynamo=False)
    (args.output / "labels.json").write_text(json.dumps(dict(classes=classes, assets=asset_ids,
                                                              presets=presets, controls=data.FIELDS[:control_count],
                                                              categorical=settings.CATEGORICAL, feature_bands=bands,
                                                              feature_hop=hop, feature_window=data.WINDOW if args.feature_mode == "fine" else data.POOLED_WINDOW,
                                                              feature_mode=args.feature_mode, notes="off", stem_set=args.stem_set,
                                                              encoder=args.encoder)))
    from export_checkpoint import export
    export(args.output / "checkpoint.pt", args.dataset, args.output)


if __name__ == "__main__":
    main()
