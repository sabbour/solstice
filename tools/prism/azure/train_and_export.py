"""Trains with an exportable pool and verifies checkpoint/ONNX equivalence."""
import argparse

import export_checkpoint
import train


def main():
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--dataset", required=True)
    parser.add_argument("--output", required=True)
    known, _ = parser.parse_known_args()
    setup = train.model_setup

    def exportable_setup(*args, **kwargs):
        return export_checkpoint.make_exportable(setup(*args, **kwargs))

    train.model_setup = exportable_setup
    train.main()
    export_checkpoint.export(
        f"{known.output}/checkpoint.pt", known.dataset, known.output)


if __name__ == "__main__":
    main()
